#pragma once

// The service's end of the desk link (DeskWire.h): serves a ShareApi to the desktops
// of this user, passes on what it tells, and relays their terminals.

#include "DeskLink.h"
#include "ShareApi.h"
#include "ShareService.h"

#include <atomic>
#include <cstdint>
#include <map>
#include <memory>
#include <mutex>
#include <set>
#include <string>
#include <thread>
#include <vector>

namespace Gibson::Desk
{
    class Server
    {
    public:
        Server() = default;
        ~Server() { Stop(); }
        Server(const Server&) = delete;
        Server& operator=(const Server&) = delete;

        // `inner` with each callback also told to the desktops attached (before Start: nobody).
        ShareCallbacks Forwarding(ShareCallbacks inner);
        // Serves `service` on `path` (a private socket), once; false when it cannot listen.
        bool Start(const std::string& path, ShareApi& service);
        // Drops every desktop and terminal, and the socket.
        void Stop();
        // A desktop attached, on this display (WAYLAND_DISPLAY, DISPLAY; either may be empty). Main thread.
        void OnDisplay(std::function<void(const std::string& wayland, const std::string& x11)> handler) { m_onDisplay = std::move(handler); }
        // A desktop is attached now.
        bool Attached() const { return !m_clients.empty(); }
        // The mesh a desktop set on this computer's prism, by its key (empty: another key, or none). Any thread.
        std::vector<uint8_t> PrismMesh(const std::string& key) const;

    private:
        struct Client
        {
            std::unique_ptr<Link> link;
            bool hello{};
            bool watching{};
            // It set the port browser terminals are served on (gone with it).
            bool servesWeb{};
            // The local updates it shows, by key.
            std::set<std::string> updates;
        };
        struct Relay;

        void Accept();
        void Greet(std::unique_ptr<Channel> channel);
        void Attach(std::unique_ptr<Channel> channel, const Fields& hello);
        void Detach(int id);
        void OnMessage(int id, Message message);
        void Answer(int id, const Message& request);
        void OpenRelay(std::unique_ptr<Channel> channel, const Message& request);
        void SendTo(int id, Message message);
        void Tell(const std::string& verb, Fields args, std::string body = {});
        void TellPeers(const std::vector<PeerView>& peers);
        void SendPeers(Client& client, const std::vector<PeerView>& peers);
        Message Hello() const;
        void SetWatching();

        ShareApi* m_service{};
        std::function<void(const std::string&, const std::string&)> m_onDisplay;
        std::string m_path;
        int m_listener{-1};
        std::atomic<bool> m_stop{false};
        std::thread m_acceptor;
        WorkerPool m_pool;
        std::map<int, std::shared_ptr<Client>> m_clients;
        int m_nextClient{1};
        std::shared_ptr<int> m_alive{std::make_shared<int>(0)};

        mutable std::mutex m_prismMutex;
        std::string m_prismKey;
        std::vector<uint8_t> m_prismMesh;

        std::mutex m_relayMutex;
        std::vector<std::weak_ptr<Relay>> m_relays;
    };
}
