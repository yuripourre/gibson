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
    data=${XDG_DATA_HOME:-$LOCALAPPDATA}
    log=$data/gibson/update/update.log
    # As the real one does on Windows, where there is no pgrep to find it.
    echo "$$" > "$data/gibson/update/apply-update.pid"
    trap 'rm -f "$data/gibson/update/apply-update.pid"' EXIT
    exec >>"$log" 2>&1
    echo "== $(date) update from $3"
    mv -f "$1" "$data/got.tar.gz"
    echo "$2" > "$data/got-source"
    sleep 0.5
    echo "[1/2] Building CXX object a.o"
    echo "[2/2] Linking CXX executable gibson"
    if [ "$FAKE_RESULT" = fail ]; then echo "FAILED: The new version did not build."; exit 1; fi
    sleep 0.5
    echo "extension changed: log out and back in once to finish"
    echo done
    """
)

# A Windows computer, as MSYS2's bash sees it: what the scripts ask of uname, cygpath and gibson-supervisor.
FAKE_UNAME = "#!/bin/sh\necho MINGW64_NT-10.0-22631\n"
FAKE_CYGPATH = "#!/bin/sh\nshift\necho \"$1\"\n"
FAKE_SUPERVISOR = textwrap.dedent(
    """\
    #!/bin/sh
    [ "$1" = --detach ] || exit 2
    shift
    echo "$@" >> "$LOCALAPPDATA/detached"
    setsid "$@" </dev/null >/dev/null 2>&1 &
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
            # What Gibson there tells gen-dispatch: remote commands are on (a server).
            GIBSON_REMOTE_COMMANDS="1",
        )

    def tearDown(self):
        self.dir.cleanup()

    def update(self, *args, **env):
        return subprocess.run(
            [sys.executable, str(SCRIPTS / "gibson-update"), "--peer", "x", "--source", str(self.source), *args],
            capture_output=True, text=True, env=dict(self.env, **env), timeout=60,
        )

    def test_a_computer_with_remote_commands_off_is_not_updated(self):
        done = self.update("--no-wait", GIBSON_REMOTE_COMMANDS="0")
        self.assertEqual(done.returncode, 70, done.stderr)
        self.assertIn("remote commands are off", done.stderr)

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
        # Ended, not last: a fake bash started in the job's folder after it was removed may add a getcwd line.
        for _ in range(100):
            if log.exists() and "\ndone\n" in log.read_text():
                break
            time.sleep(0.1)
        self.assertIn("\ndone\n", log.read_text())

    def test_updates_off_there_refuses(self):
        (self.config / "gibson" / "gibson.conf").write_text("[gibson]\nupdates=off   # nobody updates this one\n")
        done = self.update()
        self.assertEqual(done.returncode, 70, done.stderr)
        self.assertIn("updates=off", done.stderr)
        self.assertFalse((self.data / "got.tar.gz").exists())

    def windows_target(self):
        """This computer as a Windows one: no XDG folders (GLib keeps both in %LOCALAPPDATA%), no systemd-run."""
        windows = self.root / "windows-bin"
        windows.mkdir()
        for name, text in (("uname", FAKE_UNAME), ("cygpath", FAKE_CYGPATH), ("gibson-supervisor", FAKE_SUPERVISOR)):
            (windows / name).write_text(text)
            (windows / name).chmod(0o755)
        (self.root / "bin" / "systemd-run").unlink()
        self.env = {k: v for k, v in self.env.items() if k not in ("XDG_DATA_HOME", "XDG_CONFIG_HOME")}
        self.env.update(PATH=f"{windows}:{self.env['PATH']}", LOCALAPPDATA=str(self.data))

    def test_a_windows_computer_runs_the_same_bash_through_gibson_desktop(self):
        self.windows_target()
        done = self.update()
        self.assertEqual(done.returncode, 0, done.stderr)
        self.assertIn("[2/2] Linking CXX executable gibson", done.stdout)
        self.assertIn("running the new Gibson", done.stderr)
        # Detached by gibson-supervisor, with bash named by its full path.
        detached = (self.data / "detached").read_text()
        self.assertRegex(detached, r"^/\S*bash \S*apply-update\.sh ")
        self.assertEqual((self.data / "got-source").read_text().strip(), str(self.data / "gibson" / "update" / "src"))
        self.assertFalse((self.data / "gibson" / "update" / "apply-update.pid").exists())

    def test_a_windows_computer_reads_updates_off_from_local_app_data(self):
        self.windows_target()
        (self.data / "gibson" / "gibson.conf").write_text("[gibson]\nupdates=off\n")
        done = self.update()
        self.assertEqual(done.returncode, 70, done.stderr)
        self.assertIn("updates=off", done.stderr)

    def test_a_windows_computer_refuses_a_second_update_while_one_runs(self):
        self.windows_target()
        busy = subprocess.Popen(["sleep", "30"])
        try:
            (self.data / "gibson" / "update" / "apply-update.pid").write_text(f"{busy.pid}\n")
            done = self.update()
            self.assertEqual(done.returncode, 70, done.stderr)
            self.assertIn("already running", done.stderr)
        finally:
            busy.kill()
            busy.wait()

    def test_the_job_is_bash_whatever_sends_it(self):
        import importlib.machinery
        import importlib.util
        # Loaded without leaving a __pycache__ in scripts/.
        sys.dont_write_bytecode = True
        loader = importlib.machinery.SourceFileLoader("gibson_update", str(SCRIPTS / "gibson-update"))
        spec = importlib.util.spec_from_loader("gibson_update", loader)
        module = importlib.util.module_from_spec(spec)
        loader.exec_module(module)
        job, body = module.write_job(self.root, "launch", module.LAUNCH_SCRIPT, {})
        self.assertIn('"script": "bash inputs/launch.sh"', job.read_text())
        self.assertEqual(body.suffix, ".sh")
        self.assertIn("gibson-supervisor --detach", module.LAUNCH_SCRIPT)
        self.assertIn("installer_running", module.POLL_SCRIPT)

    def test_bad_arguments(self):
        run = lambda *a: subprocess.run([sys.executable, str(SCRIPTS / "gibson-update"), *a],  # noqa: E731
                                        capture_output=True, text=True, env=self.env)
        self.assertEqual(run().returncode, 64)
        self.assertEqual(run("--peer", "x", "--timeout", "soon").returncode, 64)
        self.assertEqual(run("--peer", "x", "--source", str(self.root)).returncode, 64)


if __name__ == "__main__":
    unittest.main()
