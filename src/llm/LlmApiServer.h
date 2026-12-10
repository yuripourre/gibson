#pragma once

// The OpenAI-compatible endpoint: plain HTTP on 127.0.0.1 for programs on this computer.
//   GET  /v1/models                  every model the paired computers serve
//   POST /v1/chat/completions, /v1/completions, /v1/embeddings
//                                    sent to a computer serving the body's "model"; its answer
//                                    (streamed or not) goes back byte for byte
// It knows nothing of ShareService: it is handed what it needs. Its calls come from its own threads.

#include "LlmServe.h"
#include "Peer.h"

#include <atomic>
#include <condition_variable>
#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>
#include <thread>
#include <vector>

typedef struct _GSocket GSocket;
typedef struct _GCancellable GCancellable;

namespace Gibson
{
    constexpr int LlmPerNodeCap = 4;
    constexpr int LlmQueueWaitSeconds = 30;
    constexpr int LlmMaxConnections = 32;

    struct LlmApiSources
    {
        // The doors now; nullopt when they cannot be had.
        std::function<std::optional<std::vector<PeerView>>()> peers;
        // A request for a computer's language model server; null and `error` when that fails.
        std::function<std::unique_ptr<LlmCall>(const PeerView& node, const std::string& method, const std::string& path, const std::string& body,
            std::string& error)>
            open;
    };

    class LlmApiServer
    {
    public:
        // `port` 0 takes any free one (Port() says which), as tests do.
        LlmApiServer(LlmApiSources sources, uint16_t port);
        ~LlmApiServer();
        LlmApiServer(const LlmApiServer&) = delete;
        LlmApiServer& operator=(const LlmApiServer&) = delete;

        // Binds 127.0.0.1; false (and a line on stderr) when the port is taken.
        bool Start();
        // Cancels what is in flight and waits for it to end.
        void Stop();
        uint16_t Port() const { return m_port; }

    private:
        struct Active
        {
            GSocket* client{};
            LlmCall* call{};
        };

        void AcceptLoop();
        void Serve(GSocket* client);
        // Picks a computer and relays; false when nothing was written yet and the caller should answer an error.
        void Relay(GSocket* client, const std::string& model, std::string_view pin, const std::string& method, const std::string& path,
            const std::string& body);
        void Send(GSocket* client, const std::string& data);

        LlmApiSources m_sources;
        uint16_t m_port;
        GSocket* m_listener{};
        GCancellable* m_cancel{};
        std::thread m_acceptor;
        std::atomic<bool> m_stopping{false};
        std::atomic<unsigned> m_rotation{0};

        std::mutex m_mutex;
        std::condition_variable m_changed;
        int m_connections{};
        std::map<std::string, int> m_inFlight;
        std::vector<Active*> m_active;
    };
}
