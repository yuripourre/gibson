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

    def run_setup(self, *extra):
        done = subprocess.run(
            [sys.executable, str(SCRIPTS / "setup-generate"), "/bin/gen-dispatch", "--conf", str(self.conf), *extra],
            capture_output=True,
            text=True,
        )
        self.assertEqual(done.returncode, 0, done.stderr)
        return done.stdout

    def test_a_server_runs_commands_takes_updates_and_a_job_per_gpu(self):
        self.conf.write_text("[gibson]\nupdates=off\n")
        self.run_setup("--server", "--gpus", "2")
        text = self.conf.read_text()
        self.assertIn("remote-commands=true", text)
        # What the owner set stays.
        self.assertIn("updates=off", text)
        self.assertNotIn("updates=auto", text)
        self.assertIn("gen-jobs=3", text)
        self.assertIn("[gen-resources]\ngpu=2\ncpu=1\n", text)
        # Again: nothing more.
        self.assertIn("already set up", self.run_setup("--server", "--gpus", "2"))

    def test_a_server_without_gpus_keeps_one_job_at_a_time(self):
        self.run_setup("--server", "--gpus", "0")
        text = self.conf.read_text()
        self.assertIn("updates=auto", text)
        self.assertNotIn("gen-jobs", text)
        self.assertNotIn("gen-resources", text)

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
                # As Gibson there says when remote commands are on, which the run worker needs.
                GIBSON_REMOTE_COMMANDS="1",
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

    def fake_gen(self, root: Path) -> dict:
        """A gibson-gen that logs its arguments; start prints an id, attach and fetch say the job exited 3."""
        fake = root / "gibson-gen"
        fake.write_text(
            "#!/bin/sh\n"
            f'printf "%s\\n" "$*" >> {root / "calls"}\n'
            'verb=$1; out=; spec=\n'
            'while [ $# -gt 0 ]; do case "$1" in --out) out=$2;; --spec) spec=$2;; esac; shift; done\n'
            'case "$verb" in\n'
            f'start) cp "$spec" {root / "sent-spec.json"}; echo k3x9a0b2c4d1; echo "gibson-gen: queued, 2nd in line" >&2; exit 0;;\n'
            'attach) echo "a log line" >&2; exit 3;;\n'
            'fetch) mkdir -p "$out"; echo made > "$out/got.txt"; exit 3;;\n'
            "esac\nexit 64\n"
        )
        fake.chmod(0o755)
        return dict(os.environ, GIBSON_GEN=str(fake))

    def calls(self, root: Path) -> list[str]:
        return (root / "calls").read_text().splitlines()

    def test_detach_starts_a_job_and_prints_its_id(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            env = self.fake_gen(root)
            (root / "data.txt").write_text("payload")
            done = subprocess.run(
                [sys.executable, str(SCRIPTS / "gibson-run"), "--peer", "x", "--detach", "--input", str(root / "data.txt"),
                 "--state", "s1", "--label", "night run", "-c", "python3 inputs/train.py"],
                capture_output=True, text=True, env=env,
            )
            self.assertEqual(done.returncode, 0, done.stderr)
            self.assertEqual(done.stdout, "k3x9a0b2c4d1\n")
            self.assertIn("--attach k3x9a0b2c4d1", done.stderr)
            [call] = self.calls(root)
            self.assertTrue(call.startswith("start --peer x --spec "), call)
            self.assertIn("--label night run --input " + str(root / "data.txt"), call)
            spec = json.loads((root / "sent-spec.json").read_text())
            self.assertEqual(spec["run"], {"script": "python3 inputs/train.py"})
            self.assertEqual(spec["state"], "s1")
            self.assertNotIn("needs", spec)

    def test_needs_go_into_the_spec(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            env = self.fake_gen(root)
            done = subprocess.run(
                [sys.executable, str(SCRIPTS / "gibson-run"), "--peer", "x", "--detach", "--needs", "GPU", "--needs", "cpu,gpu",
                 "--", "nvidia-smi"],
                capture_output=True, text=True, env=env,
            )
            self.assertEqual(done.returncode, 0, done.stderr)
            self.assertEqual(json.loads((root / "sent-spec.json").read_text())["needs"], ["cpu", "gpu"])
            bad = subprocess.run([sys.executable, str(SCRIPTS / "gibson-run"), "--peer", "x", "--needs", "../gpu", "--", "true"],
                                 capture_output=True, text=True, env=env)
            self.assertEqual(bad.returncode, 64)
            self.assertIn("resource names", bad.stderr)

    def test_requirements_go_into_the_spec_apart_from_needs(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            env = self.fake_gen(root)
            done = subprocess.run(
                [sys.executable, str(SCRIPTS / "gibson-run"), "--peer", "auto", "--detach", "--requires", "Blender",
                 "--requires", "comfyui-qwen-image,blender", "--needs", "gpu", "--", "blender", "-b"],
                capture_output=True, text=True, env=env,
            )
            self.assertEqual(done.returncode, 0, done.stderr)
            spec = json.loads((root / "sent-spec.json").read_text())
            self.assertEqual(spec["requires"], ["blender", "comfyui-qwen-image"])
            self.assertEqual(spec["needs"], ["gpu"])
            bad = subprocess.run([sys.executable, str(SCRIPTS / "gibson-run"), "--peer", "x", "--requires", "a b/c", "--", "true"],
                                 capture_output=True, text=True, env=env)
            self.assertEqual(bad.returncode, 64)
            self.assertIn("capability names", bad.stderr)
            many = [arg for i in range(9) for arg in ("--requires", f"c{i}")]
            self.assertEqual(subprocess.run([sys.executable, str(SCRIPTS / "gibson-run"), "--peer", "x", *many, "--", "true"],
                                            capture_output=True, text=True, env=env).returncode, 64)
            self.assertEqual(subprocess.run([sys.executable, str(SCRIPTS / "gibson-run"), "--peer", "x", "--fetch", "k3x9a0b2c4d1",
                                             "--requires", "blender"], capture_output=True, text=True, env=env).returncode, 64)

    def test_attach_follows_then_fetches_and_fetch_only_fetches(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            env = self.fake_gen(root)
            run = lambda *a: subprocess.run([sys.executable, str(SCRIPTS / "gibson-run"), *a], capture_output=True, text=True, env=env)  # noqa: E731
            done = run("--peer", "x", "--attach", "k3x9a0b2c4d1", "--out", str(root / "back"))
            self.assertEqual(done.returncode, 3, done.stderr)
            self.assertIn("a log line", done.stderr)
            self.assertEqual((root / "back" / "got.txt").read_text(), "made\n")
            self.assertEqual(
                self.calls(root),
                ["attach --peer x k3x9a0b2c4d1", f"fetch --peer x k3x9a0b2c4d1 --out {root / 'back'}"],
            )
            (root / "calls").unlink()
            done = run("--peer", "x", "--fetch", "k3x9a0b2c4d1", "--out", str(root / "again"))
            self.assertEqual(done.returncode, 3, done.stderr)
            self.assertEqual(self.calls(root), [f"fetch --peer x k3x9a0b2c4d1 --out {root / 'again'}"])

    def test_detached_options_that_do_not_go_together(self):
        run = lambda *a: subprocess.run([sys.executable, str(SCRIPTS / "gibson-run"), *a], capture_output=True, text=True)  # noqa: E731
        self.assertEqual(run("--peer", "x", "--attach", "../etc").returncode, 64)
        self.assertEqual(run("--peer", "x", "--attach", "k3x9a0b2c4d1", "--fetch", "k3x9a0b2c4d1").returncode, 64)
        self.assertEqual(run("--peer", "x", "--fetch", "k3x9a0b2c4d1", "--", "true").returncode, 64)
        self.assertEqual(run("--peer", "x", "--detach", "--out", "o", "--", "true").returncode, 64)
        self.assertEqual(run("--peer", "x", "--detach").returncode, 64)

    def test_needs_a_peer_and_one_command(self):
        run = lambda *a: subprocess.run([sys.executable, str(SCRIPTS / "gibson-run"), *a], capture_output=True, text=True)  # noqa: E731
        self.assertEqual(run("--", "true").returncode, 64)
        self.assertEqual(run("--peer", "x").returncode, 64)
        self.assertEqual(run("--peer", "x", "-c", "a", "--", "b").returncode, 64)


if __name__ == "__main__":
    unittest.main()
