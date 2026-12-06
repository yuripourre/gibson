#pragma once

// What the Service tests share: two (or more) ShareService machines in one process, each with its own
// folders and callbacks, talking through a fake ssh (tests/support/fake-ssh.sh).

#include "ShareService.h"

#include "Listener.h"
#include "RemoteExec.h"

#include "FakeSsh.h"
#include "MainLoop.h"
#include "TempDir.h"

#include <gtest/gtest.h>

#include <glib/gstdio.h>
#include <unistd.h>

#include <algorithm>
#include <atomic>
#include <thread>


namespace Gibson
{
    namespace
    {
        constexpr int WaitMs = TestSupport::EventuallyMs;

        // This run's discovery port: a free one, the same for every machine in
        // it, so runs side by side (ctest -j) and a running Gibson stay apart.
        uint16_t BeaconPortForThisRun()
        {
            static const uint16_t port = [] {
                g_autoptr(GSocket) probe = g_socket_new(G_SOCKET_FAMILY_IPV4, G_SOCKET_TYPE_DATAGRAM, G_SOCKET_PROTOCOL_DEFAULT, nullptr);
                g_autoptr(GInetAddress) any = g_inet_address_new_any(G_SOCKET_FAMILY_IPV4);
                g_autoptr(GSocketAddress) address = g_inet_socket_address_new(any, 0);
                if (probe == nullptr || !g_socket_bind(probe, address, FALSE, nullptr))
                {
                    return BeaconPort;
                }
                g_autoptr(GSocketAddress) bound = g_socket_get_local_address(probe, nullptr);
                return bound ? g_inet_socket_address_get_port(G_INET_SOCKET_ADDRESS(bound)) : BeaconPort;
            }();
            return port;
        }

        // One machine: its own folders and callbacks, two of them in one process.
        struct Machine
        {
            TestSupport::TempDir home;
            std::vector<PeerView> peers;
            std::vector<std::string> receivedFrom;
            std::vector<bool> watched;
            std::vector<std::string> remoteRuns;
            std::vector<std::string> updates;
            std::vector<std::string> generating;
            // The key each of those jobs had while it ran.
            std::vector<std::string> generatingJobs;
            std::vector<std::string> genProgress;
            std::vector<std::string> genEnded;
            // The other computer's job, each time its view changed while one ran.
            std::vector<PeerGenJob> genSeen;
            // This computer's own job, each time its view changed while one ran.
            std::vector<PeerGenJob> ownJobSeen;
            std::atomic<bool> sawGenProgress{false};
            // Each prism set here by another computer: sender, key, how many bytes.
            std::vector<std::string> prismSets;
            ShareSettings settings;
            ShareCallbacks callbacks;
            std::unique_ptr<ShareService> service;

            explicit Machine(bool remoteCommands = true, UpdatePolicy updatePolicy = UpdatePolicy::Ask,
                const std::function<void(ShareSettings&, TestSupport::TempDir&)>& tweak = {})
            {
                home.MakeFolder("share");
                settings.dataFolder = home / "data";
                settings.peersFile = home / "peers.ini";
                settings.shareFolder = home / "share";
                settings.cacheFolder = home / "cache";
                settings.testMode = true;
                settings.beaconPort = BeaconPortForThisRun();
                TestSupport::InstallFakeSsh();
                settings.sshPort = TestSupport::NextSshPort();
                settings.shareSocket = TestSupport::SocketFor(settings.sshPort);
                settings.remoteCommands = remoteCommands;
                settings.commandScopes = false;
                settings.updatePolicy = updatePolicy;
                settings.updateFolder = home / "update";
                settings.genFolder = home / "gen";
                settings.genJobsFolder = home / "jobs";
                if (tweak)
                {
                    tweak(settings, home);
                }
                callbacks.generating = [this](const std::string& job, const std::string& sender, const std::string& label) {
                    generating.push_back(sender + ":" + label);
                    generatingJobs.push_back(job);
                };
                callbacks.updateReceived = [this](const std::string& sender, const std::string& archive, bool needsApproval) {
                    updates.push_back(sender + ":" + archive + ":" + (needsApproval ? "ask" : "auto"));
                };
                callbacks.remoteRun = [this](const std::string& sender, const std::string& name) { remoteRuns.push_back(sender + ":" + name); };
                callbacks.genProgress = [this](const std::string&, const std::string& sender, const std::string& label, float progress, const std::string& message) {
                    genProgress.push_back(sender + ":" + label + ":" + std::to_string(static_cast<int>(progress * 100)) + ":" + message);
                };
                callbacks.genEnded = [this](const std::string&, const std::string& sender, const std::string& label, const std::string& outcome) {
                    genEnded.push_back(sender + ":" + label + ":" + outcome);
                };
                callbacks.peersChanged = [this](std::vector<PeerView> views) {
                    peers = std::move(views);
                    for (const PeerView& view : peers)
                    {
                        if (view.self && view.gen.running)
                        {
                            ownJobSeen.push_back(view.gen);
                        }
                        if (!view.self && view.gen.running)
                        {
                            genSeen.push_back(view.gen);
                            sawGenProgress = sawGenProgress || view.gen.progress >= 0;
                        }
                    }
                };
                callbacks.received = [this](const std::string& sender, int count, const std::string&) {
                    receivedFrom.push_back(sender + ":" + std::to_string(count));
                };
                callbacks.watchedChanged = [this](bool watching) { watched.push_back(watching); };
                callbacks.prismSet = [this](const std::string& sender, const std::string& key, const std::vector<uint8_t>& mesh) {
                    prismSets.push_back(sender + ":" + key + ":" + std::to_string(mesh.size()));
                };
                service = std::make_unique<ShareService>(settings, callbacks);
            }

            // Gibson quits and starts again (an update, a crash) over the same folders.
            bool Restart()
            {
                service.reset();
                peers.clear();
                service = std::make_unique<ShareService>(settings, callbacks);
                return service->Start();
            }

            const PeerView* Other() const
            {
                for (const PeerView& view : peers)
                {
                    if (!view.self)
                    {
                        return &view;
                    }
                }
                return nullptr;
            }
        };

        bool Sees(const Machine& machine, PeerState state)
        {
            const PeerView* other = machine.Other();
            return other && other->state == state;
        }

        // Two machines that have found each other and paired.
        struct PairedPair
        {
            Machine a, b;
            explicit PairedPair(UpdatePolicy policyOfB = UpdatePolicy::Ask)
                : b{true, policyOfB}
            {
                EXPECT_TRUE(a.service->Start());
                EXPECT_TRUE(b.service->Start());
            }
            // b (and a) set up by a tweak of their settings.
            explicit PairedPair(const std::function<void(ShareSettings&, TestSupport::TempDir&)>& tweakB,
                const std::function<void(ShareSettings&, TestSupport::TempDir&)>& tweakA = {})
                : a{true, UpdatePolicy::Ask, tweakA}
                , b{true, UpdatePolicy::Ask, tweakB}
            {
                EXPECT_TRUE(a.service->Start());
                EXPECT_TRUE(b.service->Start());
            }
            bool Pair()
            {
                if (!TestSupport::RunUntil([&] { return a.Other() && b.Other(); }, WaitMs))
                {
                    return false;
                }
                bool finished = false, accepted = false;
                a.service->Pair(b.service->Fingerprint(), [&](const PairProgress& progress) {
                    finished = progress.finished;
                    accepted = progress.accepted;
                });
                // b never asked: a logged in, which is what paired it there too.
                return TestSupport::RunUntil([&] { return finished; }, WaitMs) && accepted &&
                       TestSupport::RunUntil([&] { return Sees(a, PeerState::Online) && Sees(b, PeerState::Online); }, WaitMs);
            }
        };
    }
}
