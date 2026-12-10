#pragma once

// Language models served to paired computers. A computer with `llm-serve=true`
// relays requests (verb LLM) to a local OpenAI-compatible server (Ollama,
// llama-server, vLLM) and streams its raw HTTP answer back; it tells the
// others which models that server has (control frame LLMMODELS).
//
// This header must not include LocalApi.h or ShareService.h: their JsonValue
// alias clashes with util/Json.h's class.

#include "ChannelTracker.h"
#include "Wire.h"

#include <atomic>
#include <cstdint>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

typedef struct _GCancellable GCancellable;
typedef struct _GSocketConnection GSocketConnection;

namespace Gibson
{
    constexpr size_t MaxLlmBodyBytes = 32u << 20;
    constexpr size_t MaxLlmModels = 128;
    constexpr size_t MaxLlmModelBytes = 200;
    // How many bytes of the backend's answer travel in one frame.
    constexpr size_t LlmChunkBytes = 16 * 1024;

    struct LlmBackendAddress
    {
        std::string host;
        uint16_t port{};
    };

    // "http://host[:port][/]"; nullopt for anything else (https, a path, a bad port).
    std::optional<LlmBackendAddress> ParseLlmBackend(std::string_view url);

    // POST to the chat, completions and embeddings paths, GET of the model list.
    bool LlmRequestAllowed(std::string_view method, std::string_view path);

    // The request line and headers sent to the backend.
    std::string BackendRequestHead(const std::string& method, const std::string& path, const LlmBackendAddress& backend, size_t bodyBytes);

    // The ids of {"data":[{"id":...}]}, as every OpenAI-style server lists them; empty for anything else.
    std::vector<std::string> ModelsFromBackendJson(std::string_view body);

    // The body of an HTTP response (after the blank line), decoding chunked bodies; nullopt when it is not a 200.
    std::optional<std::string> HttpBodyOf(std::string_view response);

    // LLMMODELS <id>...: nothing listed means not serving.
    Fields EncodeLlmModels(const std::vector<std::string>& models);
    // Ids that are printable ASCII and short enough; the rest are dropped, as is whatever is past the limit.
    std::optional<std::vector<std::string>> ParseLlmModels(const Fields& fields);

    // What this computer serves, shared by the threads that answer and the service that polls.
    class LlmServe
    {
    public:
        LlmServe(bool enabled, std::optional<LlmBackendAddress> backend, int streams);

        bool Enabled() const { return m_enabled; }
        const std::optional<LlmBackendAddress>& Backend() const { return m_backend; }

        // One of at most `streams` requests at once.
        bool TakeStream();
        void ReleaseStream();

        std::vector<std::string> Models() const;
        // True when the list changed.
        bool SetModels(std::vector<std::string> models);

    private:
        const bool m_enabled;
        const std::optional<LlmBackendAddress> m_backend;
        const int m_streams;
        std::atomic<int> m_taken{0};
        mutable std::mutex m_lock;
        std::vector<std::string> m_models;
    };

    // One request in flight: the raw HTTP response of the backend, in pieces.
    class LlmCall
    {
    public:
        virtual ~LlmCall() = default;
        // The next piece; false at the end (or when it broke: see Outcome).
        virtual bool Read(std::string& bytes) = 0;
        // After Read returned false: 0 the answer ended, 1 it broke partway, 2 nothing came at all.
        virtual int Outcome() const = 0;
        // From any thread: wakes a blocked Read and stops the backend's work.
        virtual void Cancel() = 0;
    };

    // A connection to the backend on this computer.
    class LlmBackendLink : public LlmCall
    {
    public:
        // Connects; null and `error` when it cannot. `served`, when given, has a stream released with the link. A read waits at most
        // `readTimeoutSeconds` (0: as long as it takes).
        static std::unique_ptr<LlmBackendLink> Connect(const LlmBackendAddress& backend, LlmServe* served, std::string& error, int readTimeoutSeconds = 0);
        ~LlmBackendLink() override;

        bool Send(const std::string& method, const std::string& path, const std::string& body);
        bool Read(std::string& bytes) override;
        int Outcome() const override;
        void Cancel() override;

    private:
        LlmBackendLink() = default;

        LlmBackendAddress m_backend;
        GSocketConnection* m_connection{};
        GCancellable* m_cancel{};
        LlmServe* m_served{};
        bool m_any{};
        bool m_broke{};
        std::atomic<bool> m_cancelled{false};
    };

    // A request to this computer's own backend: takes a stream of `served` and holds it until the call is gone.
    std::unique_ptr<LlmCall> CallBackend(LlmServe& served, const std::string& method, const std::string& path, const std::string& body, std::string& error);

    // A request sent over a paired computer's channel (verb LLM): its answer comes back as OUT chunks, then EXIT.
    std::unique_ptr<LlmCall> CallOverChannel(TrackedChannel channel, const std::string& method, const std::string& path, const std::string& body,
        std::string& error);

    // GET /v1/models on the backend, within five seconds; nullopt when it does not answer.
    std::optional<std::vector<std::string>> FetchBackendModels(const LlmBackendAddress& backend);
}
