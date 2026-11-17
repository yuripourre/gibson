#!/usr/bin/env python3
"""scripts/setup-generate (make install) and scripts/gibson-run."""

import json
import os
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path

SCRIPTS = Path(__file__).resolve().parents[2] / "scripts"


class SetupGenerateTest(unittest.TestCase):
    def setUp(self):
        self.dir = tempfile.TemporaryDirectory()
        self.conf = Path(self.dir.name) / "gibson.conf"

    def tearDown(self):
        self.dir.cleanup()

    def setup(self):
        done = subprocess.run(
            [sys.executable, str(SCRIPTS / "setup-generate"), "/bin/gen-dispatch", "--conf", str(self.conf)],
            capture_output=True,
            text=True,
        )
        self.assertEqual(done.returncode, 0, done.stderr)
        return done.stdout

    def test_adds_what_is_missing_and_keeps_the_rest(self):
        self.conf.write_text("# mine\n[gibson]\nsharing=true\ngen-command=\n\n[other]\nx=1\n")
        out = self.setup()
        self.assertIn("generate=true", out)
        text = self.conf.read_text()
        self.assertEqual(
            text,
            "# mine\n[gibson]\nsharing=true\ngen-command=/bin/gen-dispatch\ngenerate=true\ngen-timeout=21600\n\n[other]\nx=1\n",
        )
        self.assertTrue(self.conf.with_suffix(".conf.bak").exists())
        # Run again: nothing to do.
        self.assertIn("already set up", self.setup())
        self.assertEqual(self.conf.read_text(), text)

    def test_leaves_explicit_values_alone(self):
        self.conf.write_text("[gibson]\ngenerate=false\ngen-command=tm worker\ngen-timeout=60\n")
        self.assertIn("already set up", self.setup())
        self.assertEqual(self.conf.read_text(), "[gibson]\ngenerate=false\ngen-command=tm worker\ngen-timeout=60\n")

    def test_no_file_yet(self):
        self.setup()
        self.assertEqual(
            self.conf.read_text(), "[gibson]\ngenerate=true\ngen-command=/bin/gen-dispatch\ngen-timeout=21600\n"
        )


class GibsonRunTest(unittest.TestCase):
    """gibson-run's spec, through a stand-in gibson-gen that runs gen-dispatch here the way Gibson's GEN handler does."""

    def test_round_trip(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            fake = root / "gibson-gen"
            fake.write_text(
                "#!/bin/sh\nset -e\nshift\nspec=; out=; inputs=\n"
                'while [ $# -gt 0 ]; do case "$1" in --spec) spec=$2;; --out) out=$2;; --input) inputs="$inputs $2";; esac; shift 2; done\n'
                'job=$(mktemp -d); mkdir -p "$job/inputs" "$job/out"; cp "$spec" "$job/spec.json"\n'
                'for f in $inputs; do cp "$f" "$job/inputs/"; done\n'
                f'set +e; (cd "$job" && {sys.executable} {SCRIPTS / "gen-dispatch"} run "$job"); code=$?\n'
                'mkdir -p "$out"; cp "$job/out/"* "$out/"; cp "$job/spec.json" "$out/sent-spec.json"; exit $code\n'
            )
            fake.chmod(0o755)
            (root / "data.txt").write_text("payload")
            env = dict(
                os.environ,
                GIBSON_GEN=str(fake),
                GEN_DISPATCH_CONFIG=str(root / "none.ini"),
                GEN_DISPATCH_STATE=str(root / "state"),
            )
            done = subprocess.run(
                [sys.executable, str(SCRIPTS / "gibson-run"), "--peer", "x", "--input", str(root / "data.txt"),
                 "--env", "N=5", "--state", "s1", "--out", str(root / "back"),
                 "-c", 'cat inputs/data.txt > out/got.txt; echo "$N" >> out/got.txt; exit 3'],
                capture_output=True,
                text=True,
                env=env,
            )
            self.assertEqual(done.returncode, 3, done.stderr)
            self.assertEqual((root / "back" / "got.txt").read_text(), "payload5\n")
            spec = json.loads((root / "back" / "sent-spec.json").read_text())
            self.assertEqual(spec["worker"], "run")
            self.assertEqual(spec["env"], {"N": "5"})
            self.assertEqual(spec["state"], "s1")
            self.assertEqual(json.loads((root / "back" / "result.json").read_text())["exitCode"], 3)

    def test_needs_a_peer_and_one_command(self):
        run = lambda *a: subprocess.run([sys.executable, str(SCRIPTS / "gibson-run"), *a], capture_output=True, text=True)  # noqa: E731
        self.assertEqual(run("--", "true").returncode, 64)
        self.assertEqual(run("--peer", "x").returncode, 64)
        self.assertEqual(run("--peer", "x", "-c", "a", "--", "b").returncode, 64)


if __name__ == "__main__":
    unittest.main()
