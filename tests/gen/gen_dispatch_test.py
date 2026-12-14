#!/usr/bin/env python3
"""scripts/gen-dispatch: routes `run` by spec.json's `worker`, merges every worker's `caps`."""

import json
import os
import subprocess
import sys
import tempfile
import textwrap
import time
import unittest
import unittest.mock
from datetime import datetime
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

    def dispatch(self, *args, remote_commands="1"):
        env = dict(os.environ, GEN_DISPATCH_CONFIG=str(self.config), GEN_DISPATCH_STATE=str(self.root / "state"))
        env.pop("GIBSON_REMOTE_COMMANDS", None)
        if remote_commands is not None:
            env["GIBSON_REMOTE_COMMANDS"] = remote_commands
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
        self.assertEqual(caps["workers"]["run"]["kinds"], ["run"])

    def test_workers_lists_each_worker_on_a_line_with_run_last(self):
        self.write_config("beta", extra=f"broken = {self.root}/broken.sh")
        done = self.dispatch("workers")
        self.assertEqual(done.returncode, 0, done.stderr)
        self.assertEqual(
            [line.split("\t") for line in done.stdout.splitlines()],
            [
                ["alpha", "1", "", "alpha-kind"],
                ["beta", "1", "", "beta-kind"],
                ["broken", "0", "model missing", ""],
                ["run", "1", "", "run"],
            ],
        )

    def test_run_says_which_worker_has_the_job(self):
        done = self.dispatch("run", str(self.job({"worker": "beta"})))
        self.assertTrue(done.stderr.startswith("WORKER beta\n"), done.stderr)
        done = self.dispatch("run", str(self.job({})))
        self.assertTrue(done.stderr.startswith("WORKER alpha\n"), done.stderr)

    def test_usage_and_no_config(self):
        self.assertEqual(self.dispatch().returncode, 64)
        # No gen-workers.ini: the built-in run worker alone, and the default.
        self.config.unlink()
        caps = json.loads(self.dispatch("caps").stdout)
        self.assertEqual(caps["default"], "run")
        self.assertEqual(list(caps["workers"]), ["run"])
        folder = self.job({"run": {"argv": ["sh", "-c", "echo hi > out/hi.txt"]}})
        self.assertEqual(self.dispatch("run", str(folder)).returncode, 0)
        self.assertEqual((folder / "out" / "hi.txt").read_text(), "hi\n")

    # --- the built-in run worker ---

    def run_job(self, spec, inputs=None):
        folder = self.job({"worker": "run", **spec})
        (folder / "inputs").mkdir(exist_ok=True)
        for name, text in (inputs or {}).items():
            (folder / "inputs" / name).write_text(text)
        done = self.dispatch("run", str(folder))
        result = json.loads((folder / "out" / "result.json").read_text())
        return done, result, folder

    def test_run_argv_in_the_job_folder_with_its_environment(self):
        done, result, folder = self.run_job(
            {
                "run": {"argv": ["sh", "-c", 'cat inputs/a.txt > out/copy.txt; echo "$SEED $GIBSON_OUT" > out/env.txt; exit 4']},
                "env": {"SEED": "3"},
            },
            {"a.txt": "data"},
        )
        self.assertEqual(done.returncode, 4)
        self.assertEqual((folder / "out" / "copy.txt").read_text(), "data")
        self.assertEqual((folder / "out" / "env.txt").read_text(), f"3 {folder / 'out'}\n")
        self.assertEqual(result["exitCode"], 4)
        self.assertEqual([f["name"] for f in result["files"]], ["copy.txt", "env.txt"])

    def test_run_script_and_state_kept_between_jobs(self):
        spec = {"run": {"script": 'n=$(cat "$GIBSON_STATE/n" 2>/dev/null || echo 0); echo $((n+1)) > "$GIBSON_STATE/n"; cp "$GIBSON_STATE/n" out/n'}, "state": "count"}
        self.run_job(spec)
        _, _, folder = self.run_job(spec)
        self.assertEqual((folder / "out" / "n").read_text(), "2\n")
        self.assertTrue((self.root / "state" / "count" / "n").exists())

    def test_run_says_what_it_runs_in_one_line(self):
        done, _, _ = self.run_job({"run": {"script": "true\ntrue\ntrue"}})
        self.assertIn("gen-dispatch: run a bash script (3 lines)\n", done.stderr)
        self.assertNotIn("true\ntrue", done.stderr)
        done, _, _ = self.run_job({"run": {"argv": ["sh", "-c", "exit 0"]}})
        self.assertIn("gen-dispatch: run sh -c exit 0\n", done.stderr)

    def test_run_sends_stdout_back_on_stderr(self):
        done, _, _ = self.run_job({"run": {"argv": ["sh", "-c", "echo to-stdout; echo to-stderr >&2"]}})
        self.assertIn("to-stdout", done.stderr)
        self.assertIn("to-stderr", done.stderr)
        self.assertEqual(done.stdout, "")

    def test_run_lists_files_in_subfolders(self):
        _, result, _ = self.run_job({"run": {"script": "mkdir -p out/fits/a && echo 1 > out/fits/a/fit.json && echo 2 > out/top.txt && ln -s /etc out/etc"}})
        self.assertEqual([f["name"] for f in result["files"]], ["fits/a/fit.json", "top.txt"])

    def test_run_keeps_a_result_the_job_wrote(self):
        _, result, _ = self.run_job({"run": {"script": 'echo \'{"mine": true}\' > out/result.json'}})
        self.assertEqual(result.pop("timings")["exit"], 0)
        self.assertEqual(result, {"mine": True})

    # --- timings ---

    def test_run_times_the_job_and_each_progress_stage(self):
        script = (
            "echo 'PROGRESS 0.1 start' >&2; sleep 0.4; "
            "echo 'PROGRESS 0.2 fit 1/10' >&2; echo 'not progress' >&2; echo 'PROGRESS 0.3 fit 5/10'; sleep 0.6; "
            "echo 'PROGRESS 0.8 S: reseed 3/9' >&2; echo 'PROGRESS 0.85' >&2; sleep 0.2; "
            "echo 'PROGRESS 0.9 polish' >&2; exit 3"
        )
        done, result, _ = self.run_job({"run": {"script": script}})
        self.assertEqual(done.returncode, 3)
        timings = result["timings"]
        self.assertEqual(timings["exit"], 3)
        self.assertEqual([s["name"] for s in timings["stages"]], ["start", "fit", "S: reseed", "polish"])
        seconds = [s["seconds"] for s in timings["stages"]]
        self.assertGreaterEqual(seconds[0], 0.35)
        self.assertGreaterEqual(seconds[1], 0.55)
        self.assertGreaterEqual(seconds[2], 0.15)
        self.assertLess(sum(seconds), timings["seconds"] + 1e-3)
        self.assertGreaterEqual(timings["seconds"], 1.2)
        started = datetime.fromisoformat(timings["started"])
        ended = datetime.fromisoformat(timings["ended"])
        self.assertAlmostEqual((ended - started).total_seconds(), timings["seconds"], delta=0.01)
        for stage in timings["stages"]:
            self.assertTrue(started <= datetime.fromisoformat(stage["started"]) <= ended, stage)
        # The generated result keeps what it always had.
        self.assertEqual(result["exitCode"], 3)
        self.assertEqual(result["files"], [])

    @unittest.skipUnless(Path("/proc/self/stat").exists(), "the sampler reads /proc")
    def test_run_samples_the_jobs_resources_per_stage_at_a_small_cost(self):
        # an idle stage, then a grandchild burning one core: the sampler must find it through the process tree
        burn = "import time\nend = time.time() + 2.2\nwhile time.time() < end: pass\n"
        script = (
            "echo 'PROGRESS 0.1 idle' >&2; sleep 1.6; "
            "echo 'PROGRESS 0.5 burn' >&2; python3 inputs/burn.py; exit 0"
        )
        with unittest.mock.patch.dict(os.environ, {"GEN_DISPATCH_SAMPLE_S": "1"}):
            done, result, _ = self.run_job({"run": {"script": script}}, inputs={"burn.py": burn})
        self.assertEqual(done.returncode, 0, done.stderr)
        res = result["timings"]["resources"]
        self.assertEqual(res["interval"], 1.0)
        self.assertGreaterEqual(res["samples"], 3)
        self.assertGreaterEqual(res["cpuSeconds"], 1.8)  # exact: the grandchild's 2.2 s, reaped through bash
        self.assertGreater(res["rssMiB"]["peak"], 1)
        stages = {s["name"]: s for s in res["stages"]}
        self.assertLess(stages["idle"]["cpu"]["mean"], 30)
        self.assertGreater(stages["burn"]["cpu"]["mean"], 60)
        self.assertLess(res["overhead"]["share"], 0.01)  # under 1% of one core over the run
        self.assertIn("machineCpu", res)

    def test_sampling_is_off_at_zero(self):
        with unittest.mock.patch.dict(os.environ, {"GEN_DISPATCH_SAMPLE_S": "0"}):
            done, result, _ = self.run_job({"run": {"script": "echo 'PROGRESS 0.5 fit' >&2; sleep 0.2"}})
        self.assertEqual(done.returncode, 0, done.stderr)
        self.assertNotIn("resources", result["timings"])

    def test_output_passes_through_byte_for_byte(self):
        sent = "a\nPROGRESS 0.5 fit 1/2\r\nb\rc\n\u00e9t\u00e9\nno newline at the end"
        folder = self.job({"worker": "run", "run": {"argv": [sys.executable, "-c", f"import sys; sys.stderr.write({sent!r})"]}})
        env = dict(os.environ, GEN_DISPATCH_CONFIG=str(self.config), GEN_DISPATCH_STATE=str(self.root / "state"), GIBSON_REMOTE_COMMANDS="1")
        done = subprocess.run([sys.executable, str(SCRIPT), "run", str(folder)], capture_output=True, env=env)
        self.assertEqual(done.returncode, 0, done.stderr)
        self.assertTrue(done.stderr.endswith(b"\n" + sent.encode()), done.stderr)
        result = json.loads((folder / "out" / "result.json").read_text())
        self.assertEqual([s["name"] for s in result["timings"]["stages"]], ["fit"])

    def test_a_result_with_timings_of_its_own_or_no_json_is_left_alone(self):
        _, result, _ = self.run_job({"run": {"script": 'echo \'{"timings": "mine"}\' > out/result.json'}})
        self.assertEqual(result, {"timings": "mine"})
        folder = self.job({"worker": "run", "run": {"script": "printf 'not json' > out/result.json"}})
        self.dispatch("run", str(folder))
        self.assertEqual((folder / "out" / "result.json").read_text(), "not json")

    def test_a_refused_job_is_timed_too(self):
        done, result, _ = self.run_job({"run": {"argv": []}})
        self.assertEqual(done.returncode, 2)
        self.assertEqual(result["timings"]["exit"], 2)
        self.assertEqual(result["timings"]["stages"], [])

    @unittest.skipIf(os.name == "nt", "the tee is a thread there")
    def test_a_server_left_running_keeps_its_stderr(self):
        # A job that starts a server and ends: the server's later lines still come through, and the job ends at once.
        folder = self.job({"worker": "run", "run": {"argv": ["sh", "-c", "(sleep 3; echo late >&2) & echo 'PROGRESS 0.5 serve' >&2"]}})
        env = dict(os.environ, GEN_DISPATCH_CONFIG=str(self.config), GEN_DISPATCH_STATE=str(self.root / "state"), GIBSON_REMOTE_COMMANDS="1")
        log = self.root / "log"
        began = time.monotonic()
        with open(log, "wb") as err:
            done = subprocess.run([sys.executable, str(SCRIPT), "run", str(folder)], stdout=subprocess.DEVNULL, stderr=err, env=env)
        self.assertEqual(done.returncode, 0)
        self.assertLess(time.monotonic() - began, 2.9)
        self.assertNotIn(b"\nlate\n", log.read_bytes())
        result = json.loads((folder / "out" / "result.json").read_text())
        self.assertEqual([s["name"] for s in result["timings"]["stages"]], ["serve"])
        for _ in range(100):
            if b"\nlate\n" in log.read_bytes():
                break
            time.sleep(0.1)
        self.assertIn(b"\nlate\n", log.read_bytes())

    def test_run_refuses_bad_specs(self):
        for spec, why in (
            ({}, "needs"),
            ({"run": {"argv": ["a"], "script": "b"}}, "exactly one"),
            ({"run": {"argv": []}}, "non-empty list"),
            ({"run": {"argv": ["true"]}, "state": "../up"}, "state"),
            ({"run": {"argv": ["true"]}, "env": {"A B": "x"}}, "bad variable"),
        ):
            done, result, _ = self.run_job(spec)
            self.assertEqual(done.returncode, 2, spec)
            self.assertIn(why, result["error"])

    def test_run_passes_gibsons_slots_on_and_needs_is_not_its_business(self):
        folder = self.job({"worker": "run", "needs": ["gpu"], "run": {"argv": ["sh", "-c", 'echo "$GIBSON_NEEDS $GIBSON_SLOTS" > out/slots']}})
        env = dict(os.environ, GEN_DISPATCH_CONFIG=str(self.config), GEN_DISPATCH_STATE=str(self.root / "state"))
        env.update({"GIBSON_NEEDS": "cpu,gpu", "GIBSON_SLOTS": "cpu:1/2,gpu:0/1", "GIBSON_REMOTE_COMMANDS": "1"})
        done = subprocess.run([sys.executable, str(SCRIPT), "run", str(folder)], capture_output=True, text=True, env=env)
        self.assertEqual(done.returncode, 0, done.stderr)
        self.assertEqual((folder / "out" / "slots").read_text(), "cpu,gpu cpu:1/2,gpu:0/1\n")

    def test_run_can_be_turned_off(self):
        self.write_config("alpha", extra="")
        self.config.write_text(self.config.read_text() + "run = off\n")
        folder = self.job({"worker": "run", "run": {"argv": ["true"]}})
        done = self.dispatch("run", str(folder))
        self.assertEqual(done.returncode, 2)
        self.assertIn('no worker "run"', done.stderr)
        self.assertNotIn("run", json.loads(self.dispatch("caps").stdout)["workers"])

    def test_run_needs_remote_commands_on(self):
        # generate=true alone lets paired computers use the listed workers, never run their own code.
        self.write_config("alpha", extra="")
        folder = self.job({"worker": "run", "run": {"argv": ["sh", "-c", "touch out/ran"]}})
        for setting in ("0", None):
            done = self.dispatch("run", str(folder), remote_commands=setting)
            self.assertEqual(done.returncode, 2, done.stderr)
            self.assertIn('no worker "run"', done.stderr)
            self.assertFalse((folder / "out" / "ran").exists())
            self.assertNotIn("run", json.loads(self.dispatch("caps", remote_commands=setting).stdout)["workers"])
        # With no other worker there is nothing to run at all, and it says why.
        self.config.unlink()
        done = self.dispatch("caps", remote_commands="0")
        self.assertNotEqual(done.returncode, 0)
        self.assertIn("remote commands are off", done.stderr)


def load_dispatch():
    """The script as a module. It has no .py suffix, so its loader is named outright."""
    from importlib.machinery import SourceFileLoader
    from importlib.util import module_from_spec, spec_from_loader

    # Loading the script as a module would leave scripts/__pycache__ behind.
    sys.dont_write_bytecode = True
    loader = SourceFileLoader("gen_dispatch", str(SCRIPT))
    module = module_from_spec(spec_from_loader("gen_dispatch", loader))
    loader.exec_module(module)
    return module


class ProgressStageTest(unittest.TestCase):
    def test_a_stage_is_the_message_up_to_its_first_word_with_a_digit(self):
        stage = load_dispatch().progress_stage
        self.assertEqual(stage("PROGRESS 0.42 reseed 171/400"), "reseed")
        self.assertEqual(stage("PROGRESS 0.42 step 25000/60000 loss 0.31"), "step")
        self.assertEqual(stage("PROGRESS 1 starting poses\r\n"), "starting poses")
        self.assertEqual(stage("PROGRESS 0.5 S: fit 300/1500"), "S: fit")
        self.assertEqual(stage("PROGRESS 0.5 25000/60000 steps"), "steps")
        # No stage named: it stays in the one it was in.
        self.assertIsNone(stage("PROGRESS 0.5"))
        self.assertIsNone(stage("PROGRESS 0.5 3/9"))
        # Not a PROGRESS line as Gibson reads one.
        for line in ("progress 0.5 fit", " PROGRESS 0.5 fit", "PROGRESS x fit", "PROGRESS nan fit", "PROGRESS  fit", "PROGRESS"):
            self.assertIsNone(stage(line), line)


class GpuProbeTest(unittest.TestCase):
    def test_amd_cards_from_sysfs(self):
        dispatch = load_dispatch()
        with tempfile.TemporaryDirectory() as tmp:
            drm = Path(tmp)
            for card, vendor in (("card0", "0x8086"), ("card1", "0x1002")):
                device = drm / card / "device"
                device.mkdir(parents=True)
                (device / "vendor").write_text(vendor + "\n")
                (device / "mem_info_vram_total").write_text(str(32 << 30))
                (device / "mem_info_vram_used").write_text(str(1 << 30))
                (device / "product_name").write_text("Radeon PRO W7900\n")
                (device / "mem_info_vram_vendor").write_text("samsung\n")
            # The processor's graphics: no memory vendor.
            igpu = drm / "card2" / "device"
            igpu.mkdir(parents=True)
            (igpu / "vendor").write_text("0x1002\n")
            (igpu / "mem_info_vram_total").write_text(str(2 << 30))
            (igpu / "mem_info_vram_used").write_text("1000")
            (igpu / "product_name").write_text("Radeon Graphics\n")
            (drm / "card1-DP-1").mkdir()
            amd = [g for g in dispatch.gpus(drm) if g["vendor"] == "amd"]
        self.assertEqual(
            amd,
            [
                {"name": "Radeon PRO W7900", "vendor": "amd", "backend": "rocm", "memoryMiB": 32768, "usedMiB": 1024, "integrated": False},
                {"name": "Radeon Graphics", "vendor": "amd", "backend": "rocm", "memoryMiB": 2048, "usedMiB": 0, "integrated": True},
            ],
        )


class GpuSlotTest(unittest.TestCase):
    """Two GPU jobs side by side (gpu = 2 in gibson.conf) each get a GPU of their own."""

    @classmethod
    def setUpClass(cls):
        cls.dispatch = load_dispatch()

    def pinned(self, slots, found, **already):
        env = {"GIBSON_SLOTS": slots, **already}
        self.dispatch.pin_gpu(env, found)
        return {k: v for k, v in env.items() if k in self.dispatch.DEVICE_VARIABLES}

    def test_each_gpu_slot_sees_its_own_gpu(self):
        two = [{"vendor": "nvidia"}, {"vendor": "nvidia"}]
        self.assertEqual(self.pinned("cpu:0/2,gpu:0/2", two), {"CUDA_VISIBLE_DEVICES": "0"})
        self.assertEqual(self.pinned("gpu:1/2", two), {"CUDA_VISIBLE_DEVICES": "1"})
        # More slots than GPUs: round.
        self.assertEqual(self.pinned("gpu:3/4", two), {"CUDA_VISIBLE_DEVICES": "1"})
        self.assertEqual(self.pinned("gpu:1/2", [{"vendor": "amd"}, {"vendor": "amd"}]), {"HIP_VISIBLE_DEVICES": "1"})

    def test_an_integrated_gpu_beside_a_real_one_is_no_device_to_give(self):
        # Hunyuan: a 32 GB Radeon AI PRO and the processor's graphics (no memory vendor in sysfs). Two GPU jobs share the card, unpinned.
        card_and_igpu = [{"vendor": "amd", "memoryMiB": 30576}, {"vendor": "amd", "memoryMiB": 2048, "integrated": True}]
        self.assertEqual(self.pinned("gpu:0/2", card_and_igpu), {})
        self.assertEqual(self.pinned("gpu:1/2", card_and_igpu), {})
        # Two cards of one size still get one each; a computer with only a small GPU keeps it.
        self.assertEqual(self.pinned("gpu:1/2", [{"vendor": "amd", "memoryMiB": 16000}, {"vendor": "amd", "memoryMiB": 16000}]), {"HIP_VISIBLE_DEVICES": "1"})
        self.assertEqual(self.pinned("gpu:1/2", [{"vendor": "amd", "memoryMiB": 2048, "integrated": True}]), {})

    def test_left_alone_unless_there_is_a_choice_to_make(self):
        two = [{"vendor": "nvidia"}, {"vendor": "nvidia"}]
        # gpu = 1 (one GPU job at a time may use them all), one GPU, no gpu slot, or a choice made already.
        self.assertEqual(self.pinned("gpu:0/1", two), {})
        self.assertEqual(self.pinned("gpu:1/2", [{"vendor": "nvidia"}]), {})
        self.assertEqual(self.pinned("cpu:0/2", two), {})
        self.assertEqual(self.pinned("gpu:0", two), {})
        self.assertEqual(self.pinned("", two), {})
        self.assertEqual(self.pinned("gpu:1/2", two, CUDA_VISIBLE_DEVICES="0"), {"CUDA_VISIBLE_DEVICES": "0"})

    def test_a_job_that_chose_in_its_spec_keeps_its_choice(self):
        with tempfile.TemporaryDirectory() as tmp:
            folder = Path(tmp)
            spec = {"run": {"argv": ["true"]}, "env": {"CUDA_VISIBLE_DEVICES": "0"}}
            old = os.environ.get("GIBSON_SLOTS")
            os.environ["GIBSON_SLOTS"] = "gpu:1/2"
            try:
                _, env = self.dispatch.run_command(spec, folder)
            finally:
                if old is None:
                    del os.environ["GIBSON_SLOTS"]
                else:
                    os.environ["GIBSON_SLOTS"] = old
        self.assertEqual(env["CUDA_VISIBLE_DEVICES"], "0")


if __name__ == "__main__":
    unittest.main()
