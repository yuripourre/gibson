#pragma once

// A plugin is one feature that reaches across the paired link: it may add
// verbs other computers can call (remote execution, updates, ...), frames on
// the control link, and services Gibson recognises by port (so they show on
// the islands). The built-in ones (ExecPlugin, UpdatePlugin, GenPlugin) go through
// the same door as any other: ShareService::AddPlugin, before Start().
//
// Everything a plugin adds is in place before the service runs and is not
// changed after, so the hot paths read it without locks.

#include "BulkRouter.h"
#include "BuiltinProtocol.h"
#include "ServiceCatalog.h"

#include <functional>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

namespace Gibson
{
    // When a verb may be used: `allowed` is asked before the handler runs, and
    // `refusal` is what the caller reads when it says no. This is the one
    // place a setting (remote-commands, updates...) turns a verb off.
    struct VerbGate
    {
        std::function<bool(const BulkServices&)> allowed;
        std::string refusal;
    };

    class PluginHost
    {
    public:
        PluginHost(ShareProtocol& protocol, std::vector<ServiceSpec>& services)
            : m_protocol{protocol}
            , m_services{services}
        {
        }

        // A request a paired computer may make; refused with `gate.refusal` while gated off.
        void AddVerb(std::unique_ptr<BulkHandler> handler, VerbGate gate = {});
        // A frame on the long-lived control link.
        void AddControl(std::unique_ptr<ControlHandler> handler) { m_protocol.control.Add(std::move(handler)); }
        // A service shown on the plates of the port it listens on.
        void AddService(ServiceSpec spec) { m_services.push_back(std::move(spec)); }

    private:
        ShareProtocol& m_protocol;
        std::vector<ServiceSpec>& m_services;
    };

    class Plugin
    {
    public:
        virtual ~Plugin() = default;
        virtual std::string_view Id() const = 0;
        // Adds what it offers; called once.
        virtual void Contribute(PluginHost& host) = 0;
    };

    // Remote commands: EXEC (run one here, with a terminal), SHOW (open a picture
    // or a video fullscreen) and CMDS (list the ones shared), gated by the
    // `remote-commands` setting. CMDS stays open.
    std::unique_ptr<Plugin> MakeExecPlugin();
    // UPDATE: a new Gibson sent over the link, gated by the `updates` setting.
    std::unique_ptr<Plugin> MakeUpdatePlugin();
    // Asset generation: GEN (a job for the worker here), GENSTART (a detached
    // one) and GENCAPS (what it can make), gated by the `generate` setting and a
    // `gen-command` being set; GENSTATUS (what the job is doing) and GENJOBS,
    // GENATTACH, GENFETCH, GENCANCEL, GENREMOVE (the detached jobs kept here),
    // gated by `generate` alone.
    std::unique_ptr<Plugin> MakeGenPlugin();
    // The model on the CPU prism: PRISMMESH (the mesh shown, open to every
    // paired computer) and SETPRISM (a new one, or none), gated by `remote-commands`.
    std::unique_ptr<Plugin> MakePrismPlugin();
    // Language models: LLM (a request for the server here), gated by `llm-serve`,
    // and LLMMODELS (which models it has) on the control link.
    std::unique_ptr<Plugin> MakeLlmPlugin();
}
