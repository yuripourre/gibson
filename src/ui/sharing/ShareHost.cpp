#include "ShareHost.h"

#include "ShareFiles.h"
#include "ShareSetup.h"
#include "Show.h"

#include <glib.h>

#include <iostream>

namespace Gibson
{
    ShareHost::ShareHost(AppContext& app)
        : m_app{app}
    {
    }

    ShareHost::~ShareHost()
    {
        Stop();
    }

    bool ShareHost::Start(ShareCallbacks callbacks)
    {
        if (!m_app.config.sharing)
        {
            return false;
        }
#ifndef _WIN32
        if (Shell())
        {
            // The service on this computer shares; the desktop attaches to it, and again whenever it restarts.
            m_desk = std::make_unique<Desk::Client>(Desk::SocketPath(), std::move(callbacks));
            m_desk->Start();
            return true;
        }
#endif
        ShareSettings settings = DefaultShareSettings();
        if (!m_lock.Take(settings.dataFolder))
        {
            std::cerr << "sharing: another Gibson of this user is already sharing" << std::endl;
            return false;
        }
        settings.shareFolder = m_app.config.share;
        settings.remoteCommands = m_app.config.remoteCommands;
        settings.updatePolicy = ParseUpdatePolicy(m_app.config.updates).value_or(UpdatePolicy::Ask);
        settings.generate = m_app.config.generate;
        settings.genCommand = m_app.config.genCommand;
        settings.genTimeoutSeconds = m_app.config.genTimeout;
        settings.genMemoryMax = m_app.config.genMemoryMax;
        settings.genLimits.jobs = m_app.config.genJobs;
        settings.genLimits.resources = m_app.config.genResources;
        settings.genLimits.capabilities = m_app.config.genCapabilities;
        settings.genCapabilities = Config::GenCapabilitiesReader();
        settings.llmServe = m_app.config.llmServe;
        settings.llmBackend = m_app.config.llmBackend;
        settings.llmStreams = m_app.config.llmStreams;
        settings.hosts = [] { return Config::LoadHosts(); };
        settings.sshPort = static_cast<uint16_t>(m_app.config.sshPort);

        m_service = std::make_unique<ShareService>(std::move(settings), std::move(callbacks));
        // What plugins ask to be recognised by port joins the catalog (once, before anything is drawn).
        for (const ServiceSpec& spec : m_service->PluginServices())
        {
            m_app.services.Add(spec);
        }
        if (!m_service->Start())
        {
            m_service.reset();
            return false;
        }
        m_service->SetHasDisplay(HasShowDisplay());
        if (m_app.config.llmApi)
        {
            m_llmApi = StartLlmEndpoint(*m_service, static_cast<uint16_t>(m_app.config.llmApiPort));
        }
        return true;
    }

    void ShareHost::Stop()
    {
        m_alive.reset();
        m_llmApi.reset();
        m_service.reset();
#ifndef _WIN32
        m_desk.reset();
#endif
        m_lock.Release();
    }

    bool ShareHost::Shell() const
    {
#ifdef _WIN32
        return false;
#else
        const char* desk = g_getenv("GIBSON_DESK");
        return desk != nullptr && std::string(desk) == "1";
#endif
    }

    ShareApi* ShareHost::DeskService()
    {
#ifdef _WIN32
        return nullptr;
#else
        return m_desk.get();
#endif
    }

    bool ShareHost::IsSelf(const std::string& fingerprint) const
    {
        const ShareApi* service = Service();
        return service && !fingerprint.empty() && service->Fingerprint() == fingerprint;
    }

    std::string ShareHost::OwnShareUri() const
    {
        const ShareApi* service = Service();
        return service && !service->ShareFolder().empty() ? PathUri(service->ShareFolder()) : std::string();
    }
}
