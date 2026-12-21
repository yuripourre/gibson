#pragma once

// The desktop's end of the desk link (DeskWire.h): the ShareApi of the Gibson service
// running beside it. What the getters answer is what the service last told. What the
// desktop sets (its window watching, its web terminals, its prism, its shared commands)
// is kept and told again each time the link comes back, so the service may restart
// under it. A request made while the link is down fails at once; one the link drops
// fails then.

#include "ChannelTracker.h"
#include "DeskLink.h"
#include "ShareApi.h"
#include "ShareService.h"

#include <glib.h>

#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace Gibson::Desk
{
    class Client : public ShareApi
    {
    public:
        Client(std::string path, ShareCallbacks callbacks);
        ~Client() override;
        Client(const Client&) = delete;
        Client& operator=(const Client&) = delete;

        // Connects now, and again whenever the link drops (soon at first, then every few seconds).
        void Start();
        // The service answered: the getters say what it told.
        bool Connected() const { return m_ready; }

        const std::string& Fingerprint() const override { return m_fingerprint; }
        const std::string& ShareFolder() const override { return m_shareFolder; }
        std::vector<PeerView> Peers() const override { return m_peers; }
        bool IsPaired(const std::string& fingerprint) const override;
        bool RemoteCommands() const override { return m_remoteCommands; }
        bool BeingWatched() const override { return m_beingWatched; }

        void ProbeHostsNow() override;
        void SetWatching(bool watching) override;
        // The service samples this computer itself: what the desktop measures stays its own.
        void SetLocalStats(const PeerStats&) override {}
        void SetLocalPortNames(const std::vector<PeerPortName>&) override {}
        void SetLocalCpuTemp(int) override {}
        void SetLocalNetLinks(std::vector<PeerLink>) override {}
        void SetLocalWebPort(uint16_t port) override;
        void SetLocalPrismModel(const std::string& key) override;
        void SetPrismMeshReader(PrismMeshes::Reader reader) override { m_reader = std::move(reader); }
        void SetLocalUpdate(const std::string& label, const std::string& key = "update-install") override;
        void SetRemoteCommands(bool on) override;
        void SetSharedCommands(std::vector<PeerCommand> commands) override;

        void Pair(const std::string& fingerprint, std::function<void(const PairProgress&)> progress) override;
        void Forget(const std::string& fingerprint) override;
        void Block(const std::string& fingerprint) override;
        void SetIslandPlace(const std::string& fingerprint, float x, float z) override;
        void SetIslandLocked(const std::string& fingerprint, bool locked) override;

        void List(const std::string& fingerprint, const std::string& relative, std::function<void(RemoteListing)> done) override;
        void Fetch(const std::string& fingerprint, const std::string& relative, std::function<void(bool ok, const std::string& pathOrError)> done) override;
        void Send(const std::string& fingerprint, std::vector<std::string> paths, std::function<void(const SendProgress&)> progress) override;
        void SendUpdate(const std::string& fingerprint, const std::string& archive, std::function<void(bool ok, const std::string& error)> done) override;

        void FetchPrismMesh(const std::string& fingerprint, const std::string& key,
            std::function<void(bool ok, std::vector<uint8_t> mesh, const std::string& error)> done) override;
        void SetPeerPrism(const std::string& fingerprint, const std::string& key, std::vector<uint8_t> mesh,
            std::function<void(bool ok, const std::string& error)> done) override;

        // Asked of the service; true when this computer's own jobs, as last told, have one that would stop.
        bool StopLocalJob(const std::string& worker = {}) override;
        bool StopLocalJobByKey(const std::string& key) override;
        void CancelJob(const std::string& fingerprint, const std::string& id, std::function<void(bool ok, const std::string& error)> done) override;

        // Over a connection of its own, relayed by the service.
        void OpenExec(const std::string& fingerprint, ExecRequest request,
            std::function<void(std::shared_ptr<ExecStream> stream, const std::string& error)> done) override;
        void Show(const std::string& fingerprint, std::vector<std::string> paths, std::function<void(bool ok, const std::string& error)> done) override;
        void StopShow(const std::string& fingerprint, std::function<void(bool ok, const std::string& error)> done) override;
        void ControlShow(const std::string& fingerprint, const std::string& command, std::function<void(bool ok, const std::string& error)> done) override;

    private:
        struct Pending
        {
            // Each PROG and the RES of the request.
            std::function<void(const Message&)> answer;
            // The link went first.
            std::function<void(const std::string& why)> lost;
        };

        void Connect();
        void Retry();
        static gboolean OnRetry(gpointer data);
        void OnMessage(Message message);
        void OnEvent(const Message& message);
        void OnClosed();
        void Replay();
        // Told with no answer (lost while the link is down: kept state is told again on connect).
        void Tell(const std::string& verb, Fields args, std::string body = {});
        // Asked, with an answer; fails at once while the link is down.
        void Ask(const std::string& verb, Fields args, std::string body, Pending pending);
        void AskDone(const std::string& verb, Fields args, std::string body, std::function<void(bool ok, const std::string& error)> done);
        void SendPrism();

        std::string m_path;
        ShareCallbacks m_callbacks;
        std::unique_ptr<Link> m_link;
        bool m_ready{};
        guint m_retry{};
        unsigned m_retryMs{};

        std::string m_fingerprint;
        std::string m_shareFolder;
        bool m_remoteCommands{};
        bool m_beingWatched{};
        std::vector<PeerView> m_peers;
        std::vector<PeerView> m_incoming;
        size_t m_expected{};

        std::map<uint64_t, Pending> m_pending;
        uint64_t m_nextId{1};

        // What the desktop set, told again on each connect.
        bool m_watching{};
        uint16_t m_webPort{};
        std::optional<bool> m_remoteSet;
        std::optional<std::vector<PeerCommand>> m_commands;
        std::string m_prismKey;
        PrismMeshes::Reader m_reader;
        std::map<std::string, std::string> m_updates;

        ChannelTracker m_tracker;
        WorkerPool m_pool;
        std::shared_ptr<int> m_alive{std::make_shared<int>(0)};
    };
}
