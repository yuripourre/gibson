#include "handlers/LlmHandler.h"

#include "LlmServe.h"
#include "RemoteExec.h"

#include <atomic>
#include <thread>

namespace Gibson
{
    namespace
    {
        constexpr const char* Refused = "That request is not served.";
        constexpr const char* TooBig = "The request is too big.";
        constexpr const char* Busy = "Busy.";

        std::optional<size_t> Count(const std::string& text)
        {
            if (text.empty() || text.size() > 12 || text.find_first_not_of("0123456789") != std::string::npos)
            {
                return std::nullopt;
            }
            return static_cast<size_t>(std::stoull(text));
        }

        // Gives the stream back however the request ends.
        class StreamHold
        {
        public:
            explicit StreamHold(LlmServe& llm)
                : m_llm{llm}
            {
            }
            ~StreamHold() { m_llm.ReleaseStream(); }
            StreamHold(const StreamHold&) = delete;
            StreamHold& operator=(const StreamHold&) = delete;

        private:
            LlmServe& m_llm;
        };
    }

    BulkNext LlmHandler::Handle(BulkSession& session, const Fields& request)
    {
        Channel& channel = session.channel;
        LlmServe& llm = session.services.llm;
        const std::string& method = request[1];
        const std::string& path = request[2];
        const std::optional<size_t> bodyBytes = Count(request[3]);
        if (!bodyBytes || !LlmRequestAllowed(method, path) || (method == "GET" && *bodyBytes != 0))
        {
            channel.WriteFrame({"ERR", Refused});
            return BulkNext::Continue;
        }
        if (*bodyBytes > MaxLlmBodyBytes || !llm.Backend())
        {
            channel.WriteFrame({"ERR", llm.Backend() ? TooBig : Refused});
            return BulkNext::Continue;
        }
        if (!llm.TakeStream())
        {
            channel.WriteFrame({"ERR", Busy});
            return BulkNext::Continue;
        }
        StreamHold hold(llm);
        std::string error;
        std::unique_ptr<LlmBackendLink> link = LlmBackendLink::Connect(*llm.Backend(), nullptr, error);
        if (!link)
        {
            channel.WriteFrame({"ERR", error});
            return BulkNext::Continue;
        }
        // Loading a model may take longer than the connection's idle limit: the keepalive ends dead links.
        channel.SetIdleForever();
        if (!channel.WriteFrame({"OK"}))
        {
            return BulkNext::End;
        }
        std::string body(*bodyBytes, '\0');
        if (*bodyBytes > 0 && !channel.ReadExactly(body.data(), body.size()))
        {
            return BulkNext::End;
        }
        if (!link->Send(method, path, body))
        {
            ExecOutput out;
            out.kind = ExecOutput::Kind::Exit;
            out.exitCode = 2;
            WriteExecOutput(channel, out);
            channel.Close();
            return BulkNext::End;
        }
        body.clear();
        body.shrink_to_fit();

        // The caller sends nothing more: this read ends when it hangs up, and then the backend stops.
        std::atomic<bool> gone{false};
        std::thread reader([&] {
            char byte = 0;
            channel.ReadExactly(&byte, 1);
            gone = true;
            link->Cancel();
        });
        std::string piece;
        bool written = true;
        while (written && !gone && link->Read(piece))
        {
            ExecOutput out;
            out.kind = ExecOutput::Kind::Data;
            out.data = std::move(piece);
            written = WriteExecOutput(channel, out);
        }
        if (written && !gone)
        {
            ExecOutput out;
            out.kind = ExecOutput::Kind::Exit;
            out.exitCode = link->Outcome();
            WriteExecOutput(channel, out);
        }
        link->Cancel();
        channel.Close();
        reader.join();
        return BulkNext::End;
    }

    void LlmModelsHandler::Handle(ControlSession& session, const Fields& frame)
    {
        if (const auto models = ParseLlmModels(frame))
        {
            ControlServices& services = session.services;
            session.Post([&services, peer = session.peer, models = *models] {
                if (services.events.llmModels)
                {
                    services.events.llmModels(peer, models);
                }
            });
        }
    }
}
