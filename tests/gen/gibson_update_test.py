#!/usr/bin/env python3
"""scripts/gibson-update, end to end on this computer: a stand-in gibson-gen runs each job through gen-dispatch the way
Gibson's GEN handler does, a stand-in systemd-run starts the installer detached, and a stand-in apply-update.sh writes
the log the way the real one does."""

import os
import subprocess
import sys
import tarfile
import tempfile
import textwrap
import time
import unittest
from pathlib import Path

SCRIPTS = Path(__file__).resolve().parents[2] / "scripts"

FAKE_GEN = textwrap.dedent(
    f"""\
    #!/bin/sh
    set -e
    shift
    spec=; out=; inputs=
    while [ $# -gt 0 ]; do case "$1" in --spec) spec=$2;; --out) out=$2;; --input) inputs="$inputs $2";; esac; shift 2; done
    job=$(mktemp -d); mkdir -p "$job/inputs" "$job/out"; cp "$spec" "$job/spec.json"
    for f in $inputs; do cp "$f" "$job/inputs/"; done
    # Gibson restarting there cuts the launch job off before the update ends: it then stops following at once.
    if [ -n "$FAKE_CUT" ]; then sed -i 's/"GU_FOLLOW": "1"/"GU_FOLLOW": "0"/' "$job/spec.json"; fi
    set +e; (cd "$job" && {sys.executable} {SCRIPTS / "gen-dispatch"} run "$job"); code=$?
    mkdir -p "$out"; cp "$job/out/"* "$out/" 2>/dev/null; rm -rf "$job"; exit $code
    """
)

FAKE_SYSTEMD_RUN = textwrap.dedent(
    """\
    #!/bin/sh
    while [ $# -gt 0 ] && [ "$1" != -- ]; do shift; done
    shift
    setsid "$@" </dev/null >/dev/null 2>&1 &
    """
)

FAKE_INSTALLER = textwrap.dedent(
    """\
    #!/bin/bash
    log=$XDG_DATA_HOME/gibson/update/update.log
    exec >>"$log" 2>&1
    echo "== $(date) update from $3"
    mv -f "$1" "$XDG_DATA_HOME/got.tar.gz"
    echo "$2" > "$XDG_DATA_HOME/got-source"
    sleep 0.5
    echo "[1/2] Building CXX object a.o"
    echo "[2/2] Linking CXX executable gibson"
    if [ "$FAKE_RESULT" = fail ]; then echo "FAILED: The new version did not build."; exit 1; fi
    sleep 0.5
    echo "extension changed: log out and back in once to finish"
    echo done
    """
)


class GibsonUpdateTest(unittest.TestCase):
    def setUp(self):
        self.dir = tempfile.TemporaryDirectory()
        root = Path(self.dir.name)
        self.root = root
        bin_dir = root / "bin"
        bin_dir.mkdir()
        for name, text in (("gibson-gen", FAKE_GEN), ("systemd-run", FAKE_SYSTEMD_RUN)):
            (bin_dir / name).write_text(text)
            (bin_dir / name).chmod(0o755)
        self.data = root / "data"
        update = self.data / "gibson" / "update"
        update.mkdir(parents=True)
        (update / "apply-update.sh").write_text(FAKE_INSTALLER)
        self.config = root / "config"
        (self.config / "gibson").mkdir(parents=True)
        self.source = root / "src"
        (self.source / "build").mkdir(parents=True)
        (self.source / "CMakeLists.txt").write_text("project(gibson)\n")
        (self.source / "Makefile").write_text("all:\n")
        (self.source / "build" / "a.o").write_text("object")
        self.env = dict(
            os.environ,
            PATH=f"{bin_dir}:{os.environ['PATH']}",
            HOME=str(root),
            XDG_DATA_HOME=str(self.data),
            XDG_CONFIG_HOME=str(self.config),
            GEN_DISPATCH_CONFIG=str(root / "none.ini"),
            GEN_DISPATCH_STATE=str(root / "state"),
            GIBSON_UPDATE_POLL_SECONDS="0.2",
        )

    def tearDown(self):
        self.dir.cleanup()

    def update(self, *args, **env):
        return subprocess.run(
            [sys.executable, str(SCRIPTS / "gibson-update"), "--peer", "x", "--source", str(self.source), *args],
            capture_output=True, text=True, env=dict(self.env, **env), timeout=60,
        )

    def test_follows_the_build_and_sends_the_tree_without_build(self):
        done = self.update()
        self.assertEqual(done.returncode, 0, done.stderr)
        self.assertIn("[2/2] Linking CXX executable gibson", done.stdout)
        self.assertIn("running the new Gibson", done.stderr)
        self.assertIn("log out and back in once on x", done.stderr)
        with tarfile.open(self.data / "got.tar.gz") as tar:
            names = tar.getnames()
        self.assertIn("./CMakeLists.txt", names)
        self.assertFalse(any("build" in n for n in names), names)
        self.assertEqual((self.data / "got-source").read_text().strip(), str(self.data / "gibson" / "update" / "src"))
        # The archive does not stay behind there.
        self.assertEqual(list((self.data / "gibson" / "update").glob("worker-*")), [])

    def test_a_failed_build(self):
        done = self.update(FAKE_RESULT="fail")
        self.assertEqual(done.returncode, 1, done.stderr)
        self.assertIn("x was not updated: The new version did not build.", done.stderr)

    def test_waits_through_a_restart_without_repeating_lines(self):
        done = self.update(FAKE_CUT="1")
        self.assertEqual(done.returncode, 0, done.stderr)
        self.assertIn("restarting on x", done.stderr)
        self.assertEqual(done.stdout.count("[1/2] Building CXX object a.o"), 1, done.stdout)
        self.assertIn("  done", done.stdout)

    def test_no_wait_returns_once_started(self):
        done = self.update("--no-wait")
        self.assertEqual(done.returncode, 0, done.stderr)
        self.assertIn("in the background", done.stderr)
        self.assertNotIn("set -euo pipefail", done.stderr)
        # The update goes on there without this: wait for it, so the next test does not find it running.
        log = self.data / "gibson" / "update" / "update.log"
        for _ in range(100):
            if log.exists() and log.read_text().endswith("done\n"):
                break
            time.sleep(0.1)
        self.assertTrue(log.read_text().endswith("done\n"))

    def test_updates_off_there_refuses(self):
        (self.config / "gibson" / "gibson.conf").write_text("[gibson]\nupdates=off   # nobody updates this one\n")
        done = self.update()
        self.assertEqual(done.returncode, 70, done.stderr)
        self.assertIn("updates=off", done.stderr)
        self.assertFalse((self.data / "got.tar.gz").exists())

    def test_bad_arguments(self):
        run = lambda *a: subprocess.run([sys.executable, str(SCRIPTS / "gibson-update"), *a],  # noqa: E731
                                        capture_output=True, text=True, env=self.env)
        self.assertEqual(run().returncode, 64)
        self.assertEqual(run("--peer", "x", "--timeout", "soon").returncode, 64)
        self.assertEqual(run("--peer", "x", "--source", str(self.root)).returncode, 64)


if __name__ == "__main__":
    unittest.main()
