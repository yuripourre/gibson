#!/usr/bin/env python3
"""scripts/gen-dispatch: routes `run` by spec.json's `worker`, merges every worker's `caps`."""

import json
import os
import subprocess
import sys
import tempfile
import textwrap
import unittest
from pathlib import Path

SCRIPT = Path(__file__).resolve().parents[2] / "scripts" / "gen-dispatch"


class GenDispatchTest(unittest.TestCase):
    def setUp(self):
        self.dir = tempfile.TemporaryDirectory()
        self.root = Path(self.dir.name)
        # Two fake workers: each prints its caps, or writes which worker ran (and its arguments) into the job.
        for name in ("alpha", "beta"):
            worker = self.root / f"{name}.sh"
            worker.write_text(
                textwrap.dedent(
                    f"""\
                    #!/bin/sh
                    if [ "$1" = caps ]; then echo '{{"worker": "{name}", "kinds": ["{name}-kind"]}}'; exit 0; fi
                    printf '%s %s %s' {name} "$1" "$2" > "$2/out/ran"
                    echo "PROGRESS 1 done" >&2
                    exit 3
                    """
                )
            )
            worker.chmod(0o755)
        (self.root / "broken.sh").write_text("#!/bin/sh\necho 'model missing' >&2\nexit 1\n")
        (self.root / "broken.sh").chmod(0o755)
        self.config = self.root / "gen-workers.ini"
        self.write_config("alpha", extra="")

    def tearDown(self):
        self.dir.cleanup()

    def write_config(self, default, extra):
        self.config.write_text(
            f"[workers]\nalpha = {self.root}/alpha.sh\nbeta = {self.root}/beta.sh\n{extra}\n"
            f"[dispatch]\ndefault = {default}\n"
        )

    def dispatch(self, *args):
        env = dict(os.environ, GEN_DISPATCH_CONFIG=str(self.config))
        return subprocess.run([sys.executable, str(SCRIPT), *args], capture_output=True, text=True, env=env)

    def job(self, spec):
        folder = self.root / "job with space"
        (folder / "out").mkdir(parents=True, exist_ok=True)
        (folder / "spec.json").write_text(json.dumps(spec))
        return folder

    def test_run_goes_to_the_named_worker_with_its_exit_code(self):
        folder = self.job({"worker": "beta", "kind": "x"})
        done = self.dispatch("run", str(folder))
        self.assertEqual(done.returncode, 3)
        self.assertEqual((folder / "out" / "ran").read_text(), f"beta run {folder}")
        self.assertIn("PROGRESS 1 done", done.stderr)

    def test_run_without_a_worker_field_goes_to_the_default(self):
        folder = self.job({"kind": "image"})
        self.dispatch("run", str(folder))
        self.assertTrue((folder / "out" / "ran").read_text().startswith("alpha "))

    def test_unknown_worker_is_refused(self):
        folder = self.job({"worker": "gamma"})
        done = self.dispatch("run", str(folder))
        self.assertEqual(done.returncode, 2)
        self.assertIn('no worker "gamma"', done.stderr)
        self.assertFalse((folder / "out" / "ran").exists())

    def test_caps_keeps_the_default_at_the_top_and_lists_every_worker(self):
        self.write_config("beta", extra=f"broken = {self.root}/broken.sh")
        done = self.dispatch("caps")
        self.assertEqual(done.returncode, 0, done.stderr)
        caps = json.loads(done.stdout)
        self.assertEqual(caps["worker"], "beta")
        self.assertEqual(caps["kinds"], ["beta-kind"])
        self.assertEqual(caps["default"], "beta")
        self.assertEqual(caps["workers"]["alpha"]["kinds"], ["alpha-kind"])
        self.assertEqual(caps["workers"]["broken"], {"ready": False, "reason": "model missing"})

    def test_usage_and_missing_config(self):
        self.assertEqual(self.dispatch().returncode, 64)
        self.config.unlink()
        done = self.dispatch("caps")
        self.assertNotEqual(done.returncode, 0)
        self.assertIn("is missing", done.stderr)


if __name__ == "__main__":
    unittest.main()
