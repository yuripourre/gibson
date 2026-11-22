#include "RemoteRuns.h"

#include "Names.h"
#include "ShareUri.h"
#include "WorldEntries.h"

#include <algorithm>

namespace Gibson
{
    namespace
    {
        constexpr const char* RunOnPrefix = "run-on-";
        constexpr const char* ShellKey = "shell";
    }

    RemoteRuns::RemoteRuns(AppContext& app, ShareHost& host, const PeerDirectory& peers, ShareNotifier& notifier)
        : m_app{app}
        , m_host{host}
        , m_peers{peers}
        , m_notifier{notifier}
        , m_sessions{app, host, peers}
    {
    }

    std::vector<RemoteRuns::Target> RemoteRuns::Targets() const
    {
        std::vector<Target> targets;
        for (const PeerView& peer : m_peers.All())
        {
            if (!peer.self && peer.paired && Reachable(peer))
            {
                targets.push_back({peer.fingerprint, peer.name});
            }
        }
        std::sort(targets.begin(), targets.end(), [](const Target& a, const Target& b) {
            return a.name == b.name ? a.fingerprint < b.fingerprint : a.name < b.name;
        });
        if (targets.size() > MaxRunTargets)
        {
            targets.resize(MaxRunTargets);
        }
        return targets;
    }

    void RemoteRuns::Run(const std::string& fingerprint, const std::string& key, ExecRequest request)
    {
        const std::string computer = SanitizeText(m_peers.NameOf(fingerprint), MaxPeerNameBytes);
        const std::string what = request.command.empty() ? "a terminal" : request.name;
        const std::string id = "remote-" + ShortFingerprint(fingerprint) + "-" + key;
        m_sessions.Run(fingerprint, id, std::move(request), [this, computer, what](const std::string& reason) {
            m_notifier.Note("Could not run " + SanitizeText(what, MaxNameBytes) + " on " + computer, SanitizeText(reason, MaxNameBytes), {}, nullptr);
        });
    }

    void RemoteRuns::RunCommand(const std::string& fingerprint, const std::string& objectId)
    {
        const WorldObject* object = m_app.world.Find(objectId);
        if (object == nullptr || object->kind != ObjectKinds::Command)
        {
            return;
        }
        ExecRequest request;
        request.name = object->name;
        request.command = object->command;
        // Left as written: "~" is the other computer's home there.
        request.cwd = object->cwd;
        Run(fingerprint, objectId, std::move(request));
    }

    void RemoteRuns::RunShared(const std::string& fingerprint, const std::string& commandId, const std::string& name,
        const std::string& command, const std::string& cwd)
    {
        ExecRequest request;
        request.name = name;
        request.command = command;
        request.cwd = cwd;
        Run(fingerprint, "shared-" + commandId, std::move(request));
    }

    const PeerCommand* RemoteRuns::FindShared(const std::string& uri, std::string& fingerprint) const
    {
        const auto ref = ParseRunUri(uri);
        const PeerView* peer = ref ? m_peers.Find(ref->fingerprint) : nullptr;
        if (peer == nullptr || !peer->paired)
        {
            return nullptr;
        }
        for (const PeerCommand& command : peer->commands)
        {
            if (command.id == ref->id)
            {
                fingerprint = peer->fingerprint;
                return &command;
            }
        }
        return nullptr;
    }

    bool RemoteRuns::RunSharedUri(const std::string& uri)
    {
        std::string fingerprint;
        const PeerCommand* command = FindShared(uri, fingerprint);
        if (command == nullptr)
        {
            return false;
        }
        RunShared(fingerprint, command->id, command->name, command->command, command->cwd);
        return true;
    }

    std::string RemoteRuns::SharedCommandText(const std::string& uri) const
    {
        std::string fingerprint;
        const PeerCommand* command = FindShared(uri, fingerprint);
        return command ? command->command : std::string();
    }

    void RemoteRuns::OpenTerminal(const std::string& fingerprint)
    {
        ExecRequest request;
        request.name = "terminal";
        Run(fingerprint, ShellKey, std::move(request));
    }

    void RemoteRuns::Register(ActionRegistry& actions)
    {
        for (size_t slot = 0; slot < MaxRunTargets; ++slot)
        {
            actions.Add(RunOnPrefix + std::to_string(slot), [this, slot](const std::string& uri) {
                const std::vector<Target> targets = Targets();
                const int index = m_app.scene.IndexOf(uri);
                if (slot >= targets.size() || index < 0)
                {
                    return;
                }
                RunCommand(targets[slot].fingerprint, m_app.scene.Entries()[static_cast<size_t>(index)].id);
            });
        }
        // The door's, a figure's on its pad, or a command it shares on its island.
        actions.Add("peer-terminal", [this](const std::string& uri) {
            if (const auto ref = ParseShareUri(uri))
            {
                OpenTerminal(ref->fingerprint);
            }
            else if (const auto worker = ParseWorkerUri(uri))
            {
                OpenTerminal(worker->fingerprint);
            }
            else if (const auto run = ParseRunUri(uri))
            {
                OpenTerminal(run->fingerprint);
            }
        });
    }
}
