#include "ShareHost.h"

#include "ShareFiles.h"

#include <fcntl.h>
#include <unistd.h>
#ifdef _WIN32
#include "WinPort.h"
#include <io.h>
#else
#include <sys/file.h>
#endif

#include <iostream>

namespace Gibson
{
    namespace
    {
        constexpr const char* TestModeVariable = "GIBSON_SHARE_TEST";
        constexpr const char* AppFolder = "gibson";
        constexpr const char* LockFile = "share.lock";
        constexpr mode_t PrivateFolderMode = 0700;
        constexpr mode_t PrivateFileMode = 0600;

        std::string UserPath(const char* base, const char* tail)
        {
            g_autofree char* path = g_build_filename(base, tail, nullptr);
            return path;
        }

        // The lock that makes one Gibson the owner of an identity: two sharing
        // from the same data folder would fight over the certificate, the
        // peers file and the share.
        int TakeLock(const std::string& dataFolder)
        {
            g_mkdir_with_parents(dataFolder.c_str(), PrivateFolderMode);
            g_autofree char* path = g_build_filename(dataFolder.c_str(), LockFile, nullptr);
            const int fd = open(path, O_RDWR | O_CREAT | O_CLOEXEC, PrivateFileMode);
            if (fd < 0)
            {
                return -1;
            }
#ifdef _WIN32
            OVERLAPPED overlapped{};
            const HANDLE handle = reinterpret_cast<HANDLE>(_get_osfhandle(fd));
            const bool locked = handle != INVALID_HANDLE_VALUE &&
                LockFileEx(handle, LOCKFILE_EXCLUSIVE_LOCK | LOCKFILE_FAIL_IMMEDIATELY, 0, 1, 0, &overlapped);
            if (!locked)
#else
            if (flock(fd, LOCK_EX | LOCK_NB) != 0)
#endif
            {
                close(fd);
                return -1;
            }
            return fd;
        }
    }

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
        const std::string dataFolder = UserPath(g_get_user_data_dir(), AppFolder);
        m_lock = TakeLock(dataFolder);
        if (m_lock < 0)
        {
            std::cerr << "sharing: another Gibson of this user is already sharing" << std::endl;
            return false;
        }
        ShareSettings settings;
        settings.dataFolder = dataFolder;
        g_autofree char* peersFolder = g_build_filename(g_get_user_config_dir(), AppFolder, nullptr);
        settings.peersFile = UserPath(peersFolder, "peers.ini");
        settings.shareFolder = m_app.config.share;
        g_autofree char* cache = g_build_filename(g_get_user_cache_dir(), AppFolder, "share", nullptr);
        settings.cacheFolder = cache;
        settings.testMode = g_getenv(TestModeVariable) != nullptr;
        settings.remoteCommands = m_app.config.remoteCommands;
        settings.updatePolicy = ParseUpdatePolicy(m_app.config.updates).value_or(UpdatePolicy::Ask);
        g_autofree char* updateFolder = g_build_filename(dataFolder.c_str(), "update", nullptr);
        settings.updateFolder = updateFolder;
        settings.generate = m_app.config.generate;
        settings.genCommand = m_app.config.genCommand;
        settings.genTimeoutSeconds = m_app.config.genTimeout;
        settings.genLimits.jobs = m_app.config.genJobs;
        settings.genLimits.resources = m_app.config.genResources;
        g_autofree char* genFolder = g_build_filename(g_get_user_cache_dir(), AppFolder, "gen", nullptr);
        settings.genFolder = genFolder;
        g_autofree char* genJobsFolder = g_build_filename(g_get_user_cache_dir(), AppFolder, "jobs", nullptr);
        settings.genJobsFolder = genJobsFolder;
        settings.apiSocket = ApiSocketPath();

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
        return true;
    }

    void ShareHost::Stop()
    {
        m_alive.reset();
        m_service.reset();
        if (m_lock >= 0)
        {
            close(m_lock);
            m_lock = -1;
        }
    }

    bool ShareHost::IsSelf(const std::string& fingerprint) const
    {
        return m_service && m_service->Fingerprint() == fingerprint;
    }

    std::string ShareHost::OwnShareUri() const
    {
        return m_service ? PathUri(m_service->ShareFolder()) : std::string();
    }
}
