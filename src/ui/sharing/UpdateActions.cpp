#include "UpdateActions.h"

#include "DataPaths.h"
#include "Names.h"
#include "ShareUri.h"
#include "UpdateCommands.h"

#include <glib/gstdio.h>

#ifdef _WIN32
#include <windows.h>
#endif

#include <cstring>
#include <memory>

namespace Gibson
{
#ifdef _WIN32
    namespace
    {
        // The first bash.exe on PATH outside the Windows folder.
        std::string BashOnPath()
        {
            wchar_t windows[MAX_PATH];
            const UINT length = GetWindowsDirectoryW(windows, MAX_PATH);
            g_autofree char* windowsDir = length > 0 ? g_utf16_to_utf8(reinterpret_cast<const gunichar2*>(windows), length, nullptr, nullptr, nullptr) : nullptr;
            const char* path = g_getenv("PATH");
            g_auto(GStrv) folders = g_strsplit(path ? path : "", G_SEARCHPATH_SEPARATOR_S, -1);
            for (char** folder = folders; *folder != nullptr; ++folder)
            {
                if (**folder == '\0' || (windowsDir && g_ascii_strncasecmp(*folder, windowsDir, strlen(windowsDir)) == 0))
                {
                    continue;
                }
                g_autofree char* bash = g_build_filename(*folder, "bash.exe", nullptr);
                if (g_file_test(bash, G_FILE_TEST_IS_REGULAR))
                {
                    return bash;
                }
            }
            return {};
        }
    }

#endif
    namespace
    {
        constexpr const char* AppFolder = "gibson";
        constexpr const char* UpdateFolder = "update";
        constexpr const char* SourceFolderName = "src";
        constexpr const char* ApplyScript = "update/apply-update.sh";
        constexpr const char* AcceptAction = "accept";
        constexpr const char* DeclineAction = "decline";
        constexpr int PrivateFolderMode = 0700;
        constexpr const char* InstallLogName = "update.log";
        // How often the installer's log is read, and when a silent install stops being shown.
        constexpr guint InstallPollSeconds = 2;
        constexpr gint64 InstallGiveUpSeconds = 45 * 60;

        // The worker that shows an update on its way to a computer.
        std::string SendKey(const std::string& fingerprint)
        {
            return std::string(UpdateSendKeyPrefix) + fingerprint;
        }

        std::string UserFolder(const char* base, const char* name)
        {
            g_autofree char* path = g_build_filename(base, AppFolder, name, nullptr);
            return path;
        }

        struct ArchiveJob
        {
            std::function<void(bool ok, const std::string& error)> done;
            GSubprocess* process{};
        };

        // Runs `argv` and calls `done` on the main thread with how it went.
        void RunAsync(const std::vector<std::string>& argv, std::function<void(bool ok, const std::string& error)> done)
        {
            std::vector<const char*> raw;
            for (const std::string& part : argv)
            {
                raw.push_back(part.c_str());
            }
            raw.push_back(nullptr);
            g_autoptr(GError) error = nullptr;
            GSubprocess* process = g_subprocess_newv(raw.data(), G_SUBPROCESS_FLAGS_STDOUT_SILENCE, &error);
            if (process == nullptr)
            {
                done(false, error ? error->message : "Could not start tar.");
                return;
            }
            auto* job = new ArchiveJob{std::move(done), process};
            g_subprocess_wait_check_async(process, nullptr,
                [](GObject*, GAsyncResult* result, gpointer data) {
                    std::unique_ptr<ArchiveJob> job{static_cast<ArchiveJob*>(data)};
                    g_autoptr(GError) failure = nullptr;
                    const bool ok = g_subprocess_wait_check_finish(job->process, result, &failure);
                    g_object_unref(job->process);
                    job->done(ok, ok ? std::string() : std::string(failure ? failure->message : "tar failed."));
                },
                job);
        }
    }

    UpdateActions::UpdateActions(AppContext& app, ShareHost& host, const PeerDirectory& peers, ShareNotifier& notifier)
        : m_app{app}
        , m_host{host}
        , m_peers{peers}
        , m_notifier{notifier}
    {
    }

    void UpdateActions::Push(const std::string& uri)
    {
        const auto ref = ParseShareUri(uri);
        ShareService* service = m_host.Service();
        if (!ref || !service || m_host.IsSelf(ref->fingerprint) || !service->IsPaired(ref->fingerprint))
        {
            return;
        }
        const std::string fingerprint = ref->fingerprint;
        const std::string name = SanitizeText(m_peers.NameOf(fingerprint), MaxPeerNameBytes);
        if (m_busy.count(fingerprint) > 0)
        {
            m_notifier.Note("Already updating " + name, "An update is still on its way there. Its progress shows as a blue worker on this computer's pad.", {}, nullptr);
            return;
        }
        const std::string source = FindSourceTree();
        if (source.empty())
        {
            m_notifier.Note("Cannot update " + name, "This Gibson does not know where its source is. Run make install from the source folder once.", {}, nullptr);
            return;
        }
        const std::string folder = UserFolder(g_get_user_cache_dir(), UpdateFolder);
        if (g_mkdir_with_parents(folder.c_str(), PrivateFolderMode) != 0)
        {
            m_notifier.Note("Cannot update " + name, "No place to prepare the update.", {}, nullptr);
            return;
        }
        const std::string archive = folder + "/" + OutgoingArchiveName;
        m_busy.insert(fingerprint);
        m_notifier.Note("Updating " + name, "Packing this Gibson's source to send it. A blue worker on the pad shows it until it is delivered.", {}, nullptr);
        service->SetLocalUpdate("Sending Gibson to " + name, SendKey(fingerprint));
        RunAsync(ArchiveCommand(source, archive), [this, fingerprint, name, archive, alive = m_host.Alive()](bool ok, const std::string& error) {
            if (alive.expired())
            {
                return;
            }
            if (!ok)
            {
                Finish(fingerprint, name, archive, false, "Could not pack the source: " + error);
                return;
            }
            Send(fingerprint, name, archive);
        });
    }

    void UpdateActions::Send(const std::string& fingerprint, const std::string& name, const std::string& archive)
    {
        ShareService* service = m_host.Service();
        if (!service)
        {
            return;
        }
        service->SendUpdate(fingerprint, archive, [this, fingerprint, name, archive, alive = m_host.Alive()](bool ok, const std::string& error) {
            if (!alive.expired())
            {
                Finish(fingerprint, name, archive, ok, error);
            }
        });
    }

    void UpdateActions::Finish(const std::string& fingerprint, const std::string& name, const std::string& archive, bool ok, const std::string& error)
    {
        m_busy.erase(fingerprint);
        g_unlink(archive.c_str());
        if (ShareService* service = m_host.Service())
        {
            service->SetLocalUpdate("", SendKey(fingerprint));
        }
        if (ok)
        {
            m_notifier.Note("Update delivered to " + name,
                "It is there now. If " + name + " is not set to `updates=auto`, it asks its user to press Update before it builds; then it builds this version "
                "(a few minutes the first time) and restarts Gibson, and its door goes dark until it is back.",
                {}, nullptr);
            return;
        }
        m_notifier.Note("Could not update " + name, SanitizeText(error, MaxNameBytes), {}, nullptr);
    }

    void UpdateActions::OnReceived(const std::string& sender, const std::string& archive, bool needsApproval)
    {
        const std::string name = SanitizeText(sender, MaxPeerNameBytes);
        if (!needsApproval)
        {
            Apply(name, archive);
            return;
        }
        m_notifier.Note("“" + name + "” sent a new Gibson",
            "Build it and restart Gibson on it? The first build can take a few minutes. The old version is kept.",
            {{AcceptAction, "Update"}, {DeclineAction, "Decline"}},
            [this, name, archive](const std::string& action) {
                if (action == AcceptAction)
                {
                    Apply(name, archive);
                }
            });
    }

    void UpdateActions::Apply(const std::string& sender, const std::string& archive)
    {
        const std::string script = ShareDataFile(ApplyScript);
        if (script.empty() || !g_file_test(archive.c_str(), G_FILE_TEST_IS_REGULAR))
        {
            m_notifier.Note("Cannot update Gibson", "The update or its installer is missing here. Run make install once.", {}, nullptr);
            return;
        }
        const std::string source = UserFolder(g_get_user_data_dir(), UpdateFolder) + "/" + SourceFolderName;
        const std::string unit = "gibson-update-" + std::to_string(g_get_real_time() / G_USEC_PER_SEC);
        const bool haveSystemdRun = g_find_program_in_path("systemd-run") != nullptr;
        std::vector<std::string> command = ApplyCommand(script, archive, source, sender, unit, haveSystemdRun);
#ifdef _WIN32
        // MSYS's bash by its full path: a search would look in System32, where WSL's is, before PATH.
        if (const std::string bash = BashOnPath(); !bash.empty())
        {
            command.front() = bash;
        }
#endif
        std::vector<char*> raw;
        for (std::string& part : command)
        {
            raw.push_back(part.data());
        }
        raw.push_back(nullptr);
        g_autoptr(GError) error = nullptr;
        // What the installer adds to its log from now on says how it went.
        const std::string log = UserFolder(g_get_user_data_dir(), UpdateFolder) + "/" + InstallLogName;
        goffset logOffset = 0;
        if (GStatBuf info{}; g_stat(log.c_str(), &info) == 0)
        {
            logOffset = info.st_size;
        }
        const GSpawnFlags flags = static_cast<GSpawnFlags>(G_SPAWN_SEARCH_PATH | G_SPAWN_STDOUT_TO_DEV_NULL | G_SPAWN_STDERR_TO_DEV_NULL);
        if (!g_spawn_async(nullptr, raw.data(), nullptr, flags, nullptr, nullptr, nullptr, &error))
        {
            m_notifier.Note("Cannot update Gibson", error ? error->message : "Could not start the installer.", {}, nullptr);
            return;
        }
#ifdef _WIN32
        // gibson-desktop restarts it; a Gibson started by hand has nobody to.
        const HANDLE desktop = OpenMutexW(SYNCHRONIZE, FALSE, L"Local\\io.github.yuripourre.Gibson.Desktop");
        const char* after = desktop != nullptr ? "Gibson restarts when it is done." : "Start Gibson again when it is done.";
        if (desktop != nullptr)
        {
            CloseHandle(desktop);
        }
#else
        const char* after = "Gibson restarts when it is done.";
#endif
        m_notifier.Note("Updating Gibson", "Building the version from " + sender + ". " + after, {}, nullptr);
        WatchInstall(sender, logOffset);
    }

    bool UpdateActions::InstallEnded(goffset logOffset) const
    {
        const std::string log = UserFolder(g_get_user_data_dir(), UpdateFolder) + "/" + InstallLogName;
        g_autofree char* text = nullptr;
        gsize size = 0;
        if (!g_file_get_contents(log.c_str(), &text, &size, nullptr) || static_cast<goffset>(size) <= logOffset)
        {
            return false;
        }
        return InstallLogEnded(std::string(text + logOffset, size - static_cast<gsize>(logOffset)));
    }

    void UpdateActions::WatchInstall(const std::string& sender, goffset logOffset)
    {
        ShareService* service = m_host.Service();
        if (!service)
        {
            return;
        }
        service->SetLocalUpdate("Updating Gibson (from " + sender + ")");
        m_installStarted = g_get_monotonic_time();
        if (m_installTimer != 0)
        {
            g_source_remove(m_installTimer);
        }
        struct Watch
        {
            UpdateActions* self;
            goffset offset;
            std::weak_ptr<int> alive;
        };
        auto* watch = new Watch{this, logOffset, m_host.Alive()};
        m_installTimer = g_timeout_add_seconds(InstallPollSeconds, [](gpointer data) -> gboolean {
            auto* w = static_cast<Watch*>(data);
            if (w->alive.expired())
            {
                delete w;
                return G_SOURCE_REMOVE;
            }
            UpdateActions* self = w->self;
            const bool tooLong = g_get_monotonic_time() - self->m_installStarted > InstallGiveUpSeconds * G_USEC_PER_SEC;
            if (!self->InstallEnded(w->offset) && !tooLong)
            {
                return G_SOURCE_CONTINUE;
            }
            if (ShareService* service = self->m_host.Service())
            {
                service->SetLocalUpdate("");
            }
            self->m_installTimer = 0;
            delete w;
            return G_SOURCE_REMOVE;
        }, watch);
    }

    void UpdateActions::Register(ActionRegistry& actions)
    {
        actions.Add("peer-update", [this](const std::string& uri) { Push(uri); });
    }
}
