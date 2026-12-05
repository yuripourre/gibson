#include "WorkerActions.h"

#include "ShareUri.h"

#include <gtk/gtk.h>

namespace Gibson
{
    namespace
    {
        // How often the log terminal asks again.
        constexpr int LogEverySeconds = 2;
    }

    WorkerActions::WorkerActions(AppContext& app, ShareHost& host, ShareNotifier& notifier)
        : m_app{app}
        , m_host{host}
        , m_notifier{notifier}
    {
    }

    void WorkerActions::Stop(const std::string& uri)
    {
        const auto ref = ParseWorkerUri(uri);
        ShareService* service = m_host.Service();
        if (!ref || !service || !m_host.IsSelf(ref->fingerprint))
        {
            return;
        }
        // The one job this figure has; a uri with no figure names the worker, and all it has.
        const bool stopped = ref->figure.empty() ? service->StopLocalJob(ref->worker) : service->StopLocalJobByKey(ref->figure);
        if (!stopped)
        {
            m_notifier.Note("Nothing to stop", "No job is running here now.", {}, nullptr);
        }
    }

    void WorkerActions::Cancel(const std::string& uri)
    {
        const auto ref = ParseJobUri(uri);
        ShareService* service = m_host.Service();
        if (!ref || !service)
        {
            return;
        }
        service->CancelJob(ref->fingerprint, ref->id, [this, alive = m_host.Alive()](bool ok, const std::string& error) {
            if (alive.expired() || ok)
            {
                return;
            }
            m_notifier.Note("Could not cancel the job", error.empty() ? "It is not waiting or running." : error, {}, nullptr);
        });
    }

    void WorkerActions::InTerminal(const std::string& id, const std::string& name, const std::string& command)
    {
        g_autoptr(GdkAppLaunchContext) context = gdk_display_get_app_launch_context(gdk_display_get_default());
        const std::string error = m_app.commands.Run(id, name, command, g_get_home_dir(), G_APP_LAUNCH_CONTEXT(context));
        if (!error.empty())
        {
            m_notifier.Note("Cannot open a terminal", error, {}, nullptr);
        }
    }

    void WorkerActions::Register(ActionRegistry& actions)
    {
        actions.Add("worker-stop", [this](const std::string& uri) { Stop(uri); });
        actions.Add("job-cancel", [this](const std::string& uri) { Cancel(uri); });
        // The fingerprint is hex and the worker name plain (ParseWorkerUri), so both go into the line as they are.
        actions.Add("worker-log", [this](const std::string& uri) {
            if (const auto ref = ParseWorkerUri(uri); ref && !m_host.IsSelf(ref->fingerprint))
            {
                InTerminal("worker-log-" + ref->fingerprint, "Job log",
                    "watch -t -n " + std::to_string(LogEverySeconds) + " gibson-gen status --peer " + ref->fingerprint);
            }
        });
        actions.Add("worker-update", [this](const std::string& uri) {
            if (const auto ref = ParseWorkerUri(uri); ref && !m_host.IsSelf(ref->fingerprint))
            {
                InTerminal("worker-update-" + ref->fingerprint, "Update Gibson",
                    "gibson-update --peer " + ref->fingerprint + "; read -r -p 'Press Enter to close. '");
            }
        });
    }
}
