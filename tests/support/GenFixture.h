#pragma once

// What the generation-job tests share: a stand-in worker, a connection to a machine, job helpers.

#include "ServiceFixture.h"

namespace Gibson
{
    namespace
    {
        // A stand-in for `tm worker`: caps prints what it makes; run copies
        // inputs/key.png to out/copy.png, writes out/result.json and says how
        // it goes on stderr. A spec with "fail" exits 3; with "wait" it keeps
        // touching <home>/alive until stopped; with "hold":"<name>" it adds the
        // name to <home>/order, writes the slots Gibson gave it to
        // <home>/slots-<name> and waits for <home>/release-<name> first; with
        // "nested" it also writes out/fits/run1/fit.json; with "service":"<rest>" it
        // prints the line SERVICE <rest>, as a job that left a server running would.
        constexpr const char* FakeWorker = R"(#!/bin/sh
case "$1" in
caps) printf '{"worker":"fake","kinds":["image"]}\n'; exit 0 ;;
workers) printf 'fake\t1\t\timage\nslow\t0\tno model\t\n'; exit 0 ;;
run) ;;
*) exit 2 ;;
esac
job="$2"
printf '%s' "$job" > HOME/last-job
echo "WORKER fake" >&2
echo "PROGRESS 0.5 halfway" >&2
service=$(grep -o '"service":"[^"]*' "$job/spec.json" | cut -d'"' -f4)
if [ -n "$service" ]; then echo "SERVICE $service" >&2; fi
hold=$(grep -o '"hold":"[a-z0-9]*' "$job/spec.json" | cut -d'"' -f4)
if [ -n "$hold" ]; then
  echo "$hold" >> HOME/order
  printf '%s %s\n' "$GIBSON_NEEDS" "$GIBSON_SLOTS" > HOME/slots-$hold
  echo "holding $hold" >&2
  while [ ! -e HOME/release-$hold ]; do sleep 0.1; done
fi
if grep -q '"wait"' "$job/spec.json"; then
  while true; do touch HOME/alive; sleep 0.1; done
fi
cat "$job/inputs/key.png" > "$job/out/copy.png" 2>/dev/null
printf '{"version":1,"files":[{"name":"copy.png","role":"main"}]}' > "$job/out/result.json"
if grep -q '"nested"' "$job/spec.json"; then
  mkdir -p "$job/out/fits/run1" && printf 'fit' > "$job/out/fits/run1/fit.json"
fi
echo "done" >&2
if grep -q '"fail"' "$job/spec.json"; then exit 3; fi
exit 0
)";

        // b runs jobs with the fake worker (unless `on` is false or there is no command).
        std::function<void(ShareSettings&, TestSupport::TempDir&)> Generator(bool on = true, bool withCommand = true, int timeout = 60)
        {
            return [=](ShareSettings& settings, TestSupport::TempDir& home) {
                std::string script = FakeWorker;
                for (size_t at = script.find("HOME"); at != std::string::npos; at = script.find("HOME", at))
                {
                    script.replace(at, 4, home.Path());
                }
                home.MakeFile("worker.sh", script);
                g_chmod((home / "worker.sh").c_str(), 0700);
                settings.generate = on;
                settings.genCommand = withCommand ? home / "worker.sh" : "";
                settings.genTimeoutSeconds = timeout;
            };
        }

        // b runs the fake worker, so many jobs at once.
        std::function<void(ShareSettings&, TestSupport::TempDir&)> Generator(int jobs, std::map<std::string, int> resources)
        {
            const auto base = Generator();
            return [=](ShareSettings& settings, TestSupport::TempDir& home) {
                base(settings, home);
                settings.genLimits.jobs = jobs;
                settings.genLimits.resources = resources;
            };
        }

        // Runs `work` on a fresh connection from `from` to `to`, off the main thread so its loop keeps running.
        bool OnConnection(Machine& from, Machine& to, const std::function<void(Channel&)>& work, int waitMs = WaitMs)
        {
            std::atomic<bool> finished{false};
            bool connected = false;
            std::thread worker([&] {
                Identity identity;
                if (identity.LoadOrCreate(from.home / "data/identity"))
                {
                    std::string error;
                    std::unique_ptr<Channel> channel(Channel::Connect("127.0.0.1", to.settings.sshPort, "", identity, to.service->Fingerprint(), error));
                    if (channel)
                    {
                        connected = true;
                        work(*channel);
                    }
                }
                finished = true;
            });
            const bool done = TestSupport::RunUntil([&] { return finished.load(); }, waitMs);
            worker.join();
            return done && connected;
        }

        struct JobResult
        {
            GenOutcome outcome;
            std::vector<std::string> log;
        };

        JobResult RunJob(PairedPair& pair, const std::string& spec, std::vector<std::string> inputs = {}, int waitMs = WaitMs)
        {
            JobResult result;
            pair.a.home.MakeFolder("out");
            EXPECT_TRUE(OnConnection(pair.a, pair.b, [&](Channel& channel) {
                GenJob job(channel);
                result.outcome = job.Run({"fire wall", spec, 0}, inputs, pair.a.home / "out", [&](const std::string& line) { result.log.push_back(line); });
            }, waitMs));
            return result;
        }

        std::string Contents(const std::string& path)
        {
            g_autofree char* contents = nullptr;
            gsize length = 0;
            return g_file_get_contents(path.c_str(), &contents, &length, nullptr) ? std::string(contents, length) : std::string("<missing>");
        }

        // Whether the worker still runs: it touches the marker every 0.1 s.
        bool StillTouching(const std::string& marker)
        {
            unlink(marker.c_str());
            TestSupport::RunUntil([] { return false; }, 1000);
            return g_file_test(marker.c_str(), G_FILE_TEST_EXISTS);
        }
    }

    namespace
    {
        GenStartOutcome StartJob(Machine& from, Machine& to, const std::string& label, const std::string& spec, const std::vector<std::string>& inputs = {},
            const std::vector<std::string>& needs = {})
        {
            GenStartOutcome outcome;
            EXPECT_TRUE(OnConnection(from, to, [&](Channel& channel) { outcome = GenJob(channel).Start({label, spec, 0, needs}, inputs); }));
            return outcome;
        }

        GenStatusReply Status(Machine& from, Machine& to)
        {
            Fields reply;
            EXPECT_TRUE(OnConnection(from, to, [&](Channel& channel) { channel.WriteFrame({"GENSTATUS"}) && channel.ReadFrame(reply); }));
            return ParseGenStatusReply(reply).value_or(GenStatusReply{});
        }

        GenStatusReply ListJobs(Machine& from, Machine& to)
        {
            GenStatusReply reply;
            std::string error;
            EXPECT_TRUE(OnConnection(from, to, [&](Channel& channel) { EXPECT_TRUE(AskGenJobs(channel, reply, error)) << error; }));
            return reply;
        }

        // A job's state in GENJOBS's JSON ("" when it is not listed).
        std::string StateIn(const std::string& json, const std::string& id)
        {
            const size_t at = json.find("{\"id\":\"" + id + "\"");
            const std::string key = "\"state\":\"";
            const size_t state = at == std::string::npos ? std::string::npos : json.find(key, at);
            return state == std::string::npos ? std::string() : json.substr(state + key.size(), json.find('"', state + key.size()) - state - key.size());
        }

        bool WaitForState(Machine& from, Machine& to, const std::string& id, const std::string& state, int waitMs = WaitMs)
        {
            const gint64 end = g_get_monotonic_time() + static_cast<gint64>(waitMs) * 1000;
            while (g_get_monotonic_time() < end)
            {
                if (StateIn(ListJobs(from, to).json, id) == state)
                {
                    return true;
                }
                TestSupport::RunUntil([] { return false; }, 100);
            }
            return false;
        }

        GenOutcome FetchJob(Machine& from, Machine& to, const std::string& id, bool remove, const std::string& out)
        {
            GenOutcome outcome;
            from.home.MakeFolder(out);
            EXPECT_TRUE(OnConnection(from, to, [&](Channel& channel) { outcome = GenJob(channel).Fetch(id, remove, from.home / out); }));
            return outcome;
        }

        std::optional<GenJobPhase> CancelJob(Machine& from, Machine& to, const std::string& id, std::string& error)
        {
            std::optional<GenJobPhase> phase;
            EXPECT_TRUE(OnConnection(from, to, [&](Channel& channel) { phase = CancelGenJob(channel, id, error); }));
            return phase;
        }

        // GENATTACH from line `from` until the job ends; `onLine` sees each line as it comes.
        GenOutcome AttachJob(Machine& from, Machine& to, const std::string& id, uint64_t line, std::vector<std::string>& log,
            const std::function<void(const std::string&)>& onLine = {}, GenAttachReply* opened = nullptr)
        {
            GenOutcome outcome;
            EXPECT_TRUE(OnConnection(from, to, [&](Channel& channel) {
                outcome = GenJob(channel).Attach(
                    id, line,
                    [&](const GenAttachReply& reply) {
                        if (opened)
                        {
                            *opened = reply;
                        }
                    },
                    [&](const std::string& text) {
                        log.push_back(text);
                        if (onLine)
                        {
                            onLine(text);
                        }
                    });
            }, WaitMs * 2));
            return outcome;
        }

        // Waits until the fake worker has started on the job held by `name`.
        // The fake worker holds `name`: it wrote its order line and then its slots (the
        // line after), so a test may read slots-<name> as soon as this is true.
        bool Holding(Machine& machine, const std::string& name)
        {
            return TestSupport::RunUntil([&] {
                return Contents(machine.home / "order").find(name + "\n") != std::string::npos &&
                       Contents(machine.home / ("slots-" + name)).ends_with("\n");
            }, WaitMs);
        }

        void Release(Machine& machine, const std::string& name)
        {
            machine.home.MakeFile("release-" + name);
        }
    }

}
