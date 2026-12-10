#include "Plugin.h"

#include "handlers/ExecHandler.h"
#include "handlers/ShowHandler.h"
#include "handlers/GenHandler.h"
#include "handlers/GenJobHandlers.h"
#include "handlers/LlmHandler.h"
#include "handlers/PrismHandlers.h"
#include "handlers/UpdateHandler.h"

namespace Gibson
{
    namespace
    {
        // Runs `inner` only while its gate lets the request through.
        class GatedHandler : public BulkHandler
        {
        public:
            GatedHandler(std::unique_ptr<BulkHandler> inner, VerbGate gate)
                : m_inner{std::move(inner)}
                , m_gate{std::move(gate)}
            {
            }

            std::string_view Verb() const override { return m_inner->Verb(); }
            size_t FieldCount() const override { return m_inner->FieldCount(); }

            BulkNext Handle(BulkSession& session, const Fields& request) override
            {
                if (!m_gate.allowed(session.services))
                {
                    session.channel.WriteFrame({"ERR", m_gate.refusal});
                    return BulkNext::Continue;
                }
                return m_inner->Handle(session, request);
            }

        private:
            std::unique_ptr<BulkHandler> m_inner;
            VerbGate m_gate;
        };

        class ExecPlugin : public Plugin
        {
        public:
            std::string_view Id() const override { return "exec"; }

            void Contribute(PluginHost& host) override
            {
                host.AddVerb(std::make_unique<ExecHandler>(),
                    {[](const BulkServices& services) { return services.exec.enabled.load(); }, "Remote commands are off on that computer."});
                host.AddVerb(std::make_unique<ExecPipeHandler>(),
                    {[](const BulkServices& services) { return services.exec.enabled.load(); }, "Remote commands are off on that computer."});
                const VerbGate remote{[](const BulkServices& services) { return services.exec.enabled.load(); }, "Remote commands are off on that computer."};
                host.AddVerb(std::make_unique<ShowHandler>(), remote);
                host.AddVerb(std::make_unique<ShowStopHandler>(), remote);
                host.AddVerb(std::make_unique<ShowControlHandler>(), remote);
                // Listing what is shared stays open to every paired computer.
                host.AddVerb(std::make_unique<CommandsHandler>());
            }
        };

        class UpdatePlugin : public Plugin
        {
        public:
            std::string_view Id() const override { return "update"; }

            void Contribute(PluginHost& host) override
            {
                // The inbox answers with its own reason (policy, size, busy), so no gate here.
                host.AddVerb(std::make_unique<UpdateHandler>());
            }
        };

        class PrismPlugin : public Plugin
        {
        public:
            std::string_view Id() const override { return "prism"; }

            void Contribute(PluginHost& host) override
            {
                // The model shown is shown to every paired computer; setting it is a remote command.
                host.AddVerb(std::make_unique<PrismMeshHandler>());
                const VerbGate remote{[](const BulkServices& services) { return services.exec.enabled.load(); }, "Remote commands are off on that computer."};
                host.AddVerb(std::make_unique<SetPrismHandler>(1), remote);
                host.AddVerb(std::make_unique<SetPrismHandler>(3), remote);
            }
        };

        class LlmPlugin : public Plugin
        {
        public:
            std::string_view Id() const override { return "llm"; }

            void Contribute(PluginHost& host) override
            {
                host.AddVerb(std::make_unique<LlmHandler>(),
                    {[](const BulkServices& services) { return services.llm.Enabled(); }, "Serving language models is off on that computer."});
                host.AddControl(std::make_unique<LlmModelsHandler>());
            }
        };

        class GenPlugin : public Plugin
        {
        public:
            std::string_view Id() const override { return "gen"; }

            void Contribute(PluginHost& host) override
            {
                // Two gates, the outer one first: jobs are off, then there is no worker to run them.
                auto gated = [](std::unique_ptr<BulkHandler> handler) {
                    return std::make_unique<GatedHandler>(std::move(handler),
                        VerbGate{[](const BulkServices& services) { return !services.gen.command.empty(); }, "No generator is set up on that computer."});
                };
                const VerbGate off{[](const BulkServices& services) { return services.gen.enabled; }, "Generating is off on that computer."};
                host.AddVerb(gated(std::make_unique<GenCapsHandler>()), off);
                // Each with and without what the job needs (an older caller sends four fields), and with what it requires.
                host.AddVerb(gated(std::make_unique<GenHandler>(4)), off);
                host.AddVerb(gated(std::make_unique<GenHandler>(5)), off);
                host.AddVerb(gated(std::make_unique<GenHandler>(6)), off);
                host.AddVerb(gated(std::make_unique<GenStartHandler>(4)), off);
                host.AddVerb(gated(std::make_unique<GenStartHandler>(5)), off);
                host.AddVerb(gated(std::make_unique<GenStartHandler>(6)), off);
                // What a job is doing, and the detached jobs kept here, need no worker to answer, only jobs to be on.
                host.AddVerb(std::make_unique<GenStatusHandler>(), off);
                host.AddVerb(std::make_unique<GenJobsHandler>(), off);
                host.AddVerb(std::make_unique<GenAttachHandler>(), off);
                host.AddVerb(std::make_unique<GenFetchHandler>(), off);
                host.AddVerb(std::make_unique<GenCancelHandler>(), off);
                host.AddVerb(std::make_unique<GenRemoveHandler>(), off);
                host.AddVerb(std::make_unique<GenStopServiceHandler>(), off);
            }
        };
    }

    void PluginHost::AddVerb(std::unique_ptr<BulkHandler> handler, VerbGate gate)
    {
        if (gate.allowed)
        {
            handler = std::make_unique<GatedHandler>(std::move(handler), std::move(gate));
        }
        m_protocol.bulk.Add(std::move(handler));
    }

    std::unique_ptr<Plugin> MakeExecPlugin()
    {
        return std::make_unique<ExecPlugin>();
    }

    std::unique_ptr<Plugin> MakeUpdatePlugin()
    {
        return std::make_unique<UpdatePlugin>();
    }

    std::unique_ptr<Plugin> MakePrismPlugin()
    {
        return std::make_unique<PrismPlugin>();
    }

    std::unique_ptr<Plugin> MakeGenPlugin()
    {
        return std::make_unique<GenPlugin>();
    }

    std::unique_ptr<Plugin> MakeLlmPlugin()
    {
        return std::make_unique<LlmPlugin>();
    }
}
