#include "LlmServe.h"

#include "Channel.h"
#include "Json.h"
#include "RemoteExec.h"

#include <gio/gio.h>

#include <algorithm>

namespace Gibson
{
    namespace
    {
        constexpr int ConnectSeconds = 5;
        constexpr int ModelsSeconds = 5;
        constexpr size_t MaxModelsAnswerBytes = 1u << 20;
        constexpr const char* ModelsPath = "/v1/models";

        bool PrintableId(const std::string& id)
        {
            return !id.empty() && id.size() <= MaxLlmModelBytes &&
                std::all_of(id.begin(), id.end(), [](unsigned char c) { return c >= 0x21 && c <= 0x7e; });
        }

        std::optional<size_t> WholeNumber(const std::string& text)
        {
            if (text.empty() || text.size() > 12)
            {
                return std::nullopt;
            }
            size_t value = 0;
            for (const char c : text)
            {
                if (c < '0' || c > '9')
                {
                    return std::nullopt;
                }
                value = value * 10 + static_cast<size_t>(c - '0');
            }
            return value;
        }

        // Decodes a chunked body; nullopt when it is not complete.
        std::optional<std::string> Unchunk(std::string_view data)
        {
            std::string out;
            while (true)
            {
                const size_t eol = data.find("\r\n");
                if (eol == std::string_view::npos)
                {
                    return std::nullopt;
                }
                const std::string sizeText(data.substr(0, data.find(';') < eol ? data.find(';') : eol));
                char* end = nullptr;
                const unsigned long size = strtoul(sizeText.c_str(), &end, 16);
                if (end == sizeText.c_str())
                {
                    return std::nullopt;
                }
                data.remove_prefix(eol + 2);
                if (size == 0)
                {
                    return out;
                }
                if (data.size() < size + 2)
                {
                    return std::nullopt;
                }
                out.append(data.substr(0, size));
                data.remove_prefix(size + 2);
            }
        }
    }

    std::optional<LlmBackendAddress> ParseLlmBackend(std::string_view url)
    {
        constexpr std::string_view Scheme = "http://";
        if (url.substr(0, Scheme.size()) != Scheme)
        {
            return std::nullopt;
        }
        url.remove_prefix(Scheme.size());
        if (!url.empty() && url.back() == '/')
        {
            url.remove_suffix(1);
        }
        if (url.empty() || url.find('/') != std::string_view::npos)
        {
            return std::nullopt;
        }
        LlmBackendAddress address;
        address.port = 80;
        const size_t colon = url.rfind(':');
        if (colon == std::string_view::npos || url.back() == ']')
        {
            address.host = std::string(url);
        }
        else
        {
            address.host = std::string(url.substr(0, colon));
            const std::optional<size_t> port = WholeNumber(std::string(url.substr(colon + 1)));
            if (!port || *port == 0 || *port > 65535)
            {
                return std::nullopt;
            }
            address.port = static_cast<uint16_t>(*port);
        }
        if (address.host.size() > 2 && address.host.front() == '[' && address.host.back() == ']')
        {
            address.host = address.host.substr(1, address.host.size() - 2);
        }
        if (address.host.empty())
        {
            return std::nullopt;
        }
        return address;
    }

    bool LlmRequestAllowed(std::string_view method, std::string_view path)
    {
        if (method == "GET")
        {
            return path == ModelsPath;
        }
        return method == "POST" && (path == "/v1/chat/completions" || path == "/v1/completions" || path == "/v1/embeddings");
    }

    std::string BackendRequestHead(const std::string& method, const std::string& path, const LlmBackendAddress& backend, size_t bodyBytes)
    {
        std::string head = method + " " + path + " HTTP/1.1\r\n";
        head += "Host: " + backend.host + ":" + std::to_string(backend.port) + "\r\n";
        head += "Accept: */*\r\n";
        if (method == "POST")
        {
            head += "Content-Type: application/json\r\n";
        }
        head += "Content-Length: " + std::to_string(bodyBytes) + "\r\n";
        head += "Connection: close\r\n\r\n";
        return head;
    }

    std::vector<std::string> ModelsFromBackendJson(std::string_view body)
    {
        std::vector<std::string> ids;
        const std::optional<JsonValue> json = JsonValue::Parse(body);
        if (!json)
        {
            return ids;
        }
        for (const JsonValue& item : (*json)["data"].Items())
        {
            const JsonValue& id = item["id"];
            if (id.IsString() && PrintableId(id.AsString()) && ids.size() < MaxLlmModels &&
                std::find(ids.begin(), ids.end(), id.AsString()) == ids.end())
            {
                ids.push_back(id.AsString());
            }
        }
        return ids;
    }

    std::optional<std::string> HttpBodyOf(std::string_view response)
    {
        const size_t headEnd = response.find("\r\n\r\n");
        const size_t lineEnd = response.find("\r\n");
        if (headEnd == std::string_view::npos || lineEnd == std::string_view::npos)
        {
            return std::nullopt;
        }
        const std::string_view status = response.substr(0, lineEnd);
        if (status.find(" 200") == std::string_view::npos)
        {
            return std::nullopt;
        }
        std::string head(response.substr(0, headEnd));
        for (char& c : head)
        {
            c = static_cast<char>(g_ascii_tolower(c));
        }
        const std::string_view body = response.substr(headEnd + 4);
        if (head.find("transfer-encoding: chunked") != std::string::npos)
        {
            return Unchunk(body);
        }
        return std::string(body);
    }

    Fields EncodeLlmModels(const std::vector<std::string>& models)
    {
        Fields fields{"LLMMODELS"};
        for (const std::string& id : models)
        {
            if (PrintableId(id) && fields.size() <= MaxLlmModels)
            {
                fields.push_back(id);
            }
        }
        return fields;
    }

    std::optional<std::vector<std::string>> ParseLlmModels(const Fields& fields)
    {
        if (fields.empty() || fields[0] != "LLMMODELS")
        {
            return std::nullopt;
        }
        std::vector<std::string> models;
        for (size_t i = 1; i < fields.size() && models.size() < MaxLlmModels; ++i)
        {
            if (PrintableId(fields[i]) && std::find(models.begin(), models.end(), fields[i]) == models.end())
            {
                models.push_back(fields[i]);
            }
        }
        return models;
    }

    LlmServe::LlmServe(bool enabled, std::optional<LlmBackendAddress> backend, int streams)
        : m_enabled{enabled && backend}
        , m_backend{std::move(backend)}
        , m_streams{std::max(1, streams)}
    {
    }

    bool LlmServe::TakeStream()
    {
        int taken = m_taken.load();
        while (taken < m_streams)
        {
            if (m_taken.compare_exchange_weak(taken, taken + 1))
            {
                return true;
            }
        }
        return false;
    }

    void LlmServe::ReleaseStream()
    {
        --m_taken;
    }

    std::vector<std::string> LlmServe::Models() const
    {
        std::lock_guard<std::mutex> lock(m_lock);
        return m_models;
    }

    bool LlmServe::SetModels(std::vector<std::string> models)
    {
        std::sort(models.begin(), models.end());
        std::lock_guard<std::mutex> lock(m_lock);
        if (models == m_models)
        {
            return false;
        }
        m_models = std::move(models);
        return true;
    }

    std::unique_ptr<LlmBackendLink> LlmBackendLink::Connect(const LlmBackendAddress& backend, LlmServe* served, std::string& error, int readTimeoutSeconds)
    {
        g_autoptr(GSocketClient) client = g_socket_client_new();
        g_socket_client_set_timeout(client, ConnectSeconds);
        g_autoptr(GError) failure = nullptr;
        GSocketConnection* connection = g_socket_client_connect_to_host(client, backend.host.c_str(), backend.port, nullptr, &failure);
        if (connection == nullptr)
        {
            error = "The language model server did not answer.";
            return nullptr;
        }
        // A generation may think for minutes before the first byte: no limit unless asked.
        GSocket* socket = g_socket_connection_get_socket(connection);
        g_socket_set_timeout(socket, static_cast<guint>(readTimeoutSeconds));
        g_socket_set_keepalive(socket, TRUE);
        std::unique_ptr<LlmBackendLink> link(new LlmBackendLink());
        link->m_backend = backend;
        link->m_connection = connection;
        link->m_cancel = g_cancellable_new();
        link->m_served = served;
        return link;
    }

    LlmBackendLink::~LlmBackendLink()
    {
        if (m_connection != nullptr)
        {
            g_io_stream_close(G_IO_STREAM(m_connection), nullptr, nullptr);
            g_object_unref(m_connection);
        }
        if (m_cancel != nullptr)
        {
            g_object_unref(m_cancel);
        }
        if (m_served != nullptr)
        {
            m_served->ReleaseStream();
        }
    }

    bool LlmBackendLink::Send(const std::string& method, const std::string& path, const std::string& body)
    {
        const std::string head = BackendRequestHead(method, path, m_backend, body.size());
        GOutputStream* out = g_io_stream_get_output_stream(G_IO_STREAM(m_connection));
        gsize written = 0;
        if (!g_output_stream_write_all(out, head.data(), head.size(), &written, m_cancel, nullptr))
        {
            return false;
        }
        return body.empty() || g_output_stream_write_all(out, body.data(), body.size(), &written, m_cancel, nullptr);
    }

    bool LlmBackendLink::Read(std::string& bytes)
    {
        bytes.resize(LlmChunkBytes);
        GInputStream* in = g_io_stream_get_input_stream(G_IO_STREAM(m_connection));
        g_autoptr(GError) failure = nullptr;
        const gssize got = g_input_stream_read(in, bytes.data(), bytes.size(), m_cancel, &failure);
        if (got > 0)
        {
            bytes.resize(static_cast<size_t>(got));
            m_any = true;
            return true;
        }
        bytes.clear();
        m_broke = got < 0;
        return false;
    }

    int LlmBackendLink::Outcome() const
    {
        if (!m_any)
        {
            return 2;
        }
        return m_broke ? 1 : 0;
    }

    void LlmBackendLink::Cancel()
    {
        m_cancelled = true;
        g_cancellable_cancel(m_cancel);
    }

    std::unique_ptr<LlmCall> CallBackend(LlmServe& served, const std::string& method, const std::string& path, const std::string& body, std::string& error)
    {
        if (!served.Enabled() || !served.Backend())
        {
            error = "Serving language models is off on that computer.";
            return nullptr;
        }
        if (!LlmRequestAllowed(method, path))
        {
            error = "That request is not served.";
            return nullptr;
        }
        if (!served.TakeStream())
        {
            error = "Busy.";
            return nullptr;
        }
        std::unique_ptr<LlmBackendLink> link = LlmBackendLink::Connect(*served.Backend(), &served, error);
        if (!link)
        {
            served.ReleaseStream();
            return nullptr;
        }
        if (!link->Send(method, path, body))
        {
            error = "The language model server broke the connection.";
            return nullptr;
        }
        return link;
    }

    namespace
    {
        // The coordinator's end of verb LLM.
        class ChannelCall : public LlmCall
        {
        public:
            explicit ChannelCall(TrackedChannel channel)
                : m_channel{std::move(channel)}
            {
            }

            bool Read(std::string& bytes) override
            {
                ExecOutput out;
                while (ReadExecOutput(*m_channel, out))
                {
                    if (out.kind == ExecOutput::Kind::Data)
                    {
                        bytes = std::move(out.data);
                        m_any = true;
                        return true;
                    }
                    if (out.kind == ExecOutput::Kind::Exit)
                    {
                        m_outcome = out.exitCode == 0 ? 0 : out.exitCode == 2 && !m_any ? 2 : 1;
                        return false;
                    }
                }
                m_outcome = m_any ? 1 : 2;
                return false;
            }

            int Outcome() const override { return m_outcome; }
            void Cancel() override { m_channel->Close(); }

        private:
            TrackedChannel m_channel;
            bool m_any{};
            int m_outcome{2};
        };
    }

    std::unique_ptr<LlmCall> CallOverChannel(TrackedChannel channel, const std::string& method, const std::string& path, const std::string& body,
        std::string& error)
    {
        if (!channel)
        {
            error = "Could not connect.";
            return nullptr;
        }
        Fields reply;
        if (!channel->WriteFrame({"LLM", method, path, std::to_string(body.size())}) || !channel->ReadFrame(reply) || reply.empty() || reply[0] != "OK")
        {
            error = reply.size() > 1 && reply[0] == "ERR" ? reply[1] : "Could not start the request.";
            return nullptr;
        }
        channel->SetIdleForever();
        if (!body.empty() && !channel->WriteAll(body.data(), body.size()))
        {
            error = "The connection broke while sending.";
            return nullptr;
        }
        return std::make_unique<ChannelCall>(std::move(channel));
    }

    std::optional<std::vector<std::string>> FetchBackendModels(const LlmBackendAddress& backend)
    {
        std::string error;
        std::unique_ptr<LlmBackendLink> link = LlmBackendLink::Connect(backend, nullptr, error, ModelsSeconds);
        if (!link || !link->Send("GET", ModelsPath, ""))
        {
            return std::nullopt;
        }
        std::string answer;
        std::string piece;
        while (answer.size() < MaxModelsAnswerBytes && link->Read(piece))
        {
            answer += piece;
        }
        const std::optional<std::string> body = HttpBodyOf(answer);
        if (!body)
        {
            return std::nullopt;
        }
        return ModelsFromBackendJson(*body);
    }
}
