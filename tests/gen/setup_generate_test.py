#!/usr/bin/env python3
"""scripts/setup-generate (make install) and scripts/gibson-run."""

import json
import os
import re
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
                 "--timings", "-c", 'cat inputs/data.txt > out/got.txt; echo "$N" >> out/got.txt; echo "PROGRESS 0.5 fit 1/2" >&2; exit 3'],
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
            result = json.loads((root / "back" / "result.json").read_text())
            self.assertEqual(result["exitCode"], 3)
            # The run there and its stages (gen-dispatch's), with this end's view of it.
            timings = result["timings"]
            self.assertEqual(([s["name"] for s in timings["stages"]], timings["exit"]), (["fit"], 3))
            caller = timings["caller"]
            self.assertEqual((caller["mode"], caller["queue"], caller["run"]), ("attached", 0.0, timings["seconds"]))
            self.assertIsInstance(caller["upload"], float)
            self.assertIsInstance(caller["fetch"], float)
            self.assertIn("PROGRESS 0.5 fit 1/2\n", done.stderr)
            self.assertRegex(done.stderr, r"\ngibson-run: timings: upload \S+ · run \S+ \(fit \S+\)(?: · (?:cpu|gpu) \S+)*(?: · mem \S+ \S+)? · fetch \S+ · total \S+\n$")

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
            # Seconds ago or long, on that computer's clock: sent 100 s ago, ran 30 s, ended 5 s ago (65 s in line).
            """jobs) echo '{"attached":false,"jobs":[{"id":"zz","sent":1},{"id":"k3x9a0b2c4d1","sent":100,"ran":30,"ended":5}]}'; exit 0;;\n"""
            'fetch) mkdir -p "$out"; echo made > "$out/got.txt"\n'
            """  echo '{"exitCode":3,"timings":{"seconds":29.5,"exit":3,"stages":[{"name":"start","seconds":4},"""
            """{"name":"S: fit","seconds":100},{"name":"polish","seconds":6},{"name":"S: fit","seconds":20}]}}' > "$out/result.json"; exit 3;;\n"""
            "esac\nexit 64\n"
        )
        fake.chmod(0o755)
        return dict(os.environ, GIBSON_GEN=str(fake), XDG_CACHE_HOME=str(root / "cache"))

    def flaky_gen(self, root: Path, lost: int, reachable_after: int, state: str = "running", own_exit: int = 3) -> dict:
        """A gibson-gen whose attach loses the connection `lost` times (exit 70) before the job ends with `own_exit`, and
        whose jobs listing cannot reach that computer for its first `reachable_after` asks, then lists the job as `state`."""
        fake = root / "gibson-gen"
        fake.write_text(
            "#!/bin/sh\n"
            f'printf "%s\\n" "$*" >> {root / "calls"}\n'
            'verb=$1; out=\n'
            'while [ $# -gt 0 ]; do case "$1" in --out) out=$2;; esac; shift; done\n'
            f'count() {{ n=$(cat {root}/$1 2>/dev/null || echo 0); n=$((n + 1)); echo $n > {root}/$1; echo $n; }}\n'
            'case "$verb" in\n'
            f'attach) if [ "$(count attaches)" -le {lost} ]; then echo "gibson-gen: The connection was lost." >&2; exit 70; fi; exit {own_exit};;\n'
            f'jobs) if [ "$(count lists)" -le {reachable_after} ]; then echo "gibson-gen: x is offline." >&2; exit 70; fi\n'
            f"""  echo '{{"attached":false,"jobs":[{{"id":"k3x9a0b2c4d1","sent":10,"ran":5,"state":"{state}"}}]}}'; exit 0;;\n"""
            f'fetch) mkdir -p "$out"; echo made > "$out/got.txt"; exit {own_exit};;\n'
            "esac\nexit 64\n"
        )
        fake.chmod(0o755)
        return dict(os.environ, GIBSON_GEN=str(fake), GIBSON_RUN_RETRY_SECONDS="0.01", XDG_CACHE_HOME=str(root / "cache"))

    def test_a_lost_connection_is_followed_again_until_the_job_ends(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            env = self.flaky_gen(root, lost=2, reachable_after=1)
            done = subprocess.run([sys.executable, str(SCRIPTS / "gibson-run"), "--peer", "x", "--attach", "k3x9a0b2c4d1",
                                   "--out", str(root / "back")], capture_output=True, text=True, env=env)
            self.assertEqual(done.returncode, 3, done.stderr)
            self.assertEqual((root / "back" / "got.txt").read_text(), "made\n")
            self.assertEqual(done.stderr.count("trying again"), 2, done.stderr)
            self.assertEqual([c.split()[0] for c in self.calls(root)], ["attach", "jobs", "attach", "jobs", "attach", "jobs", "fetch"])

    def test_a_job_that_itself_exits_70_is_fetched_not_followed_again(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            env = self.flaky_gen(root, lost=0, reachable_after=0, state="done", own_exit=70)
            done = subprocess.run([sys.executable, str(SCRIPTS / "gibson-run"), "--peer", "x", "--attach", "k3x9a0b2c4d1",
                                   "--out", str(root / "back")], capture_output=True, text=True, env=env)
            self.assertEqual(done.returncode, 70, done.stderr)
            self.assertNotIn("trying again", done.stderr)
            self.assertEqual([c.split()[0] for c in self.calls(root)], ["attach", "jobs", "jobs", "fetch"])

    def test_a_computer_out_of_reach_too_long_is_given_up_on(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            env = self.flaky_gen(root, lost=100, reachable_after=100)
            done = subprocess.run([sys.executable, str(SCRIPTS / "gibson-run"), "--peer", "x", "--attach", "k3x9a0b2c4d1",
                                   "--reattach-for", "0.05", "--out", str(root / "back")], capture_output=True, text=True, env=env)
            self.assertEqual(done.returncode, 70, done.stderr)
            self.assertIn("out of reach", done.stderr)
            self.assertIn("--attach k3x9a0b2c4d1", done.stderr)
            self.assertNotIn("fetch", " ".join(self.calls(root)))
            # 0: no second try.
            (root / "calls").unlink()
            (root / "attaches").unlink()
            done = subprocess.run([sys.executable, str(SCRIPTS / "gibson-run"), "--peer", "x", "--attach", "k3x9a0b2c4d1",
                                   "--reattach-for", "0", "--out", str(root / "back")], capture_output=True, text=True, env=env)
            self.assertEqual(done.returncode, 70, done.stderr)
            self.assertEqual([c.split()[0] for c in self.calls(root)], ["attach", "jobs"])

    def two_computers(self, root: Path) -> dict:
        """A gibson-gen with two computers: --peer auto picks A, or B when A is avoided; A never answers (until a file
        `a-back` holds the state its job is in there), B runs the job to exit 3."""
        fake = root / "gibson-gen"
        fake.write_text(
            "#!/bin/sh\n"
            f'printf "%s\\n" "$*" >> {root / "calls"}\n'
            'verb=$1; out=; peer=; avoid=\n'
            'while [ $# -gt 0 ]; do case "$1" in --out) out=$2;; --peer) peer=$2;; --avoid) avoid=$2;; esac; shift; done\n'
            'case "$verb" in\n'
            'start) if [ "$avoid" = A ]; then echo "gibson-gen: auto: B (cpu 1 of 2)" >&2; echo bbbbbbbb2; '
            'else echo "gibson-gen: auto: A (cpu 1 of 2)" >&2; echo aaaaaaaa1; fi; exit 0;;\n'
            'attach) [ "$peer" = A ] && { echo "gibson-gen: The connection was lost." >&2; exit 70; }; exit 3;;\n'
            f'jobs) if [ "$peer" = A ]; then [ -f {root}/a-back ] || exit 70; state=$(cat {root}/a-back); '
            """echo "{\\"jobs\\":[{\\"id\\":\\"aaaaaaaa1\\",\\"sent\\":9,\\"state\\":\\"$state\\"}]}"; exit 0; fi\n"""
            """  echo '{"jobs":[{"id":"bbbbbbbb2","sent":9,"ran":4,"state":"done"}]}'; exit 0;;\n"""
            'cancel|remove) exit 0;;\n'
            'fetch) mkdir -p "$out"; echo made > "$out/got.txt"; exit 3;;\n'
            "esac\nexit 64\n"
        )
        fake.chmod(0o755)
        return dict(os.environ, GIBSON_GEN=str(fake), GIBSON_RUN_RETRY_SECONDS="0.01", XDG_CACHE_HOME=str(root / "cache"))

    def test_a_job_whose_computer_is_lost_runs_again_elsewhere_and_the_one_left_is_cleaned_up(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            env = self.two_computers(root)
            run = lambda *a: subprocess.run([sys.executable, str(SCRIPTS / "gibson-run"), *a], capture_output=True, text=True, env=env)  # noqa: E731
            done = run("--peer", "auto", "--wait", "--reattach-for", "0.05", "--out", str(root / "back"), "--", "true")
            self.assertEqual(done.returncode, 3, done.stderr)
            self.assertEqual((root / "back" / "got.txt").read_text(), "made\n")
            self.assertIn("again on another computer (not A)", done.stderr)
            starts = [c for c in self.calls(root) if c.startswith("start ")]
            self.assertEqual(len(starts), 2, starts)
            self.assertNotIn("--avoid", starts[0])
            self.assertTrue(starts[1].startswith("start --peer auto ") and starts[1].endswith("--avoid A"), starts[1])
            self.assertIn("fetch --peer B bbbbbbbb2", " ".join(self.calls(root)))
            orphans = root / "cache" / "gibson" / "run" / "orphans"
            self.assertEqual(json.loads((orphans / "aaaaaaaa1.json").read_text())["peer"], "A")

            # A answers again with the job still running there: the next gibson-run cancels it, and keeps the note.
            (root / "calls").unlink()
            (root / "a-back").write_text("running")
            done = run("--peer", "B", "--fetch", "bbbbbbbb2", "--out", str(root / "again"))
            self.assertIn("cancelled job aaaaaaaa1 left behind on A", done.stderr)
            self.assertIn("cancel --peer A aaaaaaaa1", self.calls(root))
            self.assertTrue(json.loads((orphans / "aaaaaaaa1.json").read_text())["cancelled"])
            # Once it has ended there it is removed, and forgotten; a cancel is not sent twice.
            (root / "calls").unlink()
            (root / "a-back").write_text("cancelled")
            run("--peer", "B", "--fetch", "bbbbbbbb2", "--out", str(root / "again"))
            self.assertIn("remove --peer A aaaaaaaa1", self.calls(root))
            self.assertNotIn("cancel --peer A aaaaaaaa1", self.calls(root))
            self.assertFalse((orphans / "aaaaaaaa1.json").exists())

    def test_a_named_computer_or_no_failover_keeps_the_job_where_it_is(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            env = self.two_computers(root)
            run = lambda *a: subprocess.run([sys.executable, str(SCRIPTS / "gibson-run"), *a], capture_output=True, text=True, env=env)  # noqa: E731
            for args in (("--peer", "A"), ("--peer", "auto", "--no-failover")):
                (root / "calls").unlink(missing_ok=True)
                done = run(*args, "--wait", "--reattach-for", "0.05", "--out", str(root / "back"), "--", "true")
                self.assertEqual(done.returncode, 70, done.stderr)
                self.assertIn("out of reach", done.stderr)
                self.assertEqual(len([c for c in self.calls(root) if c.startswith("start ")]), 1, args)
            self.assertFalse((root / "cache" / "gibson" / "run" / "orphans").exists())
            # --failover moves a job sent to a named computer too, leaving that one out.
            (root / "calls").unlink()
            done = run("--peer", "A", "--wait", "--failover", "--reattach-for", "0.05", "--out", str(root / "back"), "--", "true")
            self.assertEqual(done.returncode, 3, done.stderr)
            self.assertTrue([c for c in self.calls(root) if c.startswith("start ")][1].endswith("--avoid A"))
            self.assertEqual(run("--peer", "A", "--failover", "--", "true").returncode, 64)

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
            # Its times there are read before fetching removes it.
            self.assertEqual(
                self.calls(root),
                ["attach --peer x k3x9a0b2c4d1", "jobs --peer x --json", f"fetch --peer x k3x9a0b2c4d1 --out {root / 'back'}"],
            )
            (root / "calls").unlink()
            done = run("--peer", "x", "--fetch", "k3x9a0b2c4d1", "--out", str(root / "again"))
            self.assertEqual(done.returncode, 3, done.stderr)
            self.assertEqual(self.calls(root), ["jobs --peer x --json", f"fetch --peer x k3x9a0b2c4d1 --out {root / 'again'}"])
            caller = json.loads((root / "again" / "result.json").read_text())["timings"]["caller"]
            self.assertEqual((caller["mode"], caller["queue"], caller["run"], caller["follow"]), ("fetch", 65, 30, None))

    def test_wait_times_the_upload_the_line_the_run_and_the_fetch(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            env = self.fake_gen(root)
            done = subprocess.run(
                [sys.executable, str(SCRIPTS / "gibson-run"), "--peer", "x", "--wait", "--timings", "--out", str(root / "back"),
                 "-c", "python3 inputs/fit.py"],
                capture_output=True, text=True, env=env,
            )
            self.assertEqual(done.returncode, 3, done.stderr)
            result = json.loads((root / "back" / "result.json").read_text())
            # The job's own keys and the dispatcher's timings stay; this end's go under "caller".
            self.assertEqual(result["exitCode"], 3)
            self.assertEqual(result["timings"]["seconds"], 29.5)
            caller = result["timings"]["caller"]
            self.assertEqual((caller["mode"], caller["peer"], caller["job"]), ("wait", "x", "k3x9a0b2c4d1"))
            self.assertEqual((caller["queue"], caller["run"]), (65, 30))
            for step in ("upload", "follow", "fetch", "seconds"):
                self.assertIsInstance(caller[step], float, step)
            self.assertLessEqual(caller["upload"] + caller["follow"] + caller["fetch"], caller["seconds"])
            self.assertIn("T", caller["started"])
            [line] = [line for line in done.stderr.splitlines() if line.startswith("gibson-run: timings: ")]
            # A stage met again counts once, its times summed, where it first came.
            self.assertRegex(
                line,
                r"^gibson-run: timings: queue 1m05s · upload \d+\.\ds · run 30s \(start 4\.0s, S: fit 2m00s, polish 6\.0s\)"
                r" · fetch \d+\.\ds · total \d+\.\ds$",
            )
            # Without --timings, nothing more is said; result.json gets them all the same.
            quiet = subprocess.run(
                [sys.executable, str(SCRIPTS / "gibson-run"), "--peer", "x", "--wait", "--out", str(root / "quiet"), "--", "true"],
                capture_output=True, text=True, env=env,
            )
            self.assertNotIn("timings", quiet.stderr)
            self.assertIn("caller", json.loads((root / "quiet" / "result.json").read_text())["timings"])

    def test_timings_say_what_the_job_used(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            env = self.fake_gen(root)
            fake = root / "gibson-gen"
            sampled = '"resources":{"cpu":{"mean":181.6,"peak":390},"rssMiB":{"mean":2900,"peak":3174},"gpus":[{"index":"0","busy":{"mean":63.2,"peak":99}}]},'
            fake.write_text(fake.read_text().replace('"timings":{', '"timings":{' + sampled))
            done = subprocess.run([sys.executable, str(SCRIPTS / "gibson-run"), "--peer", "x", "--fetch", "k3x9a0b2c4d1",
                                   "--out", str(root / "back"), "--timings"], capture_output=True, text=True, env=env)
            self.assertIn("· cpu 182% · gpu 63% · mem 3.1 GiB · fetch", done.stderr)

    def test_a_result_with_a_caller_or_no_json_is_left_alone(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            env = self.fake_gen(root)
            fake = root / "gibson-gen"
            fake.write_text(fake.read_text().replace('"timings":{', '"timings":{"caller":"mine",'))
            run = lambda out: subprocess.run([sys.executable, str(SCRIPTS / "gibson-run"), "--peer", "x", "--fetch", "k3x9a0b2c4d1",  # noqa: E731
                                              "--out", str(root / out), "--timings"], capture_output=True, text=True, env=env)
            done = run("back")
            self.assertEqual(json.loads((root / "back" / "result.json").read_text())["timings"]["caller"], "mine")
            self.assertIn("gibson-run: timings: queue 1m05s · run 30s", done.stderr)
            fake.write_text(re.sub(r"(?ms)^fetch\).*?;;$", """fetch) mkdir -p "$out"; echo 'not json' > "$out/result.json"; exit 3;;""", fake.read_text()))
            run("again")
            self.assertEqual((root / "again" / "result.json").read_text(), "not json\n")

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
