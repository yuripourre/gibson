#pragma once

#include "AppContext.h"
#include "ShareHost.h"
#include "ShareNotifier.h"
#include "actions/ActionRegistry.h"

#include <string>

namespace Gibson
{
    // The menu of a generation worker's figure (gibson-worker://<fingerprint>/<worker>):
    //
    //   worker-stop     stops the job this computer runs for a paired computer
    //   worker-log      follows the job of another computer in a terminal (gibson-gen status)
    //   worker-update   updates Gibson there through its `run` worker, in a terminal (gibson-update)
    //   job-cancel      stops a detached job, or takes it off the line (gibson-job://)
    class WorkerActions
    {
    public:
        WorkerActions(AppContext& app, ShareHost& host, ShareNotifier& notifier);

        void Register(ActionRegistry& actions);

    private:
        void Stop(const std::string& uri);
        void Cancel(const std::string& uri);
        // Runs `command` in a terminal, as a command object would be, once per `id`.
        void InTerminal(const std::string& id, const std::string& name, const std::string& command);

        AppContext& m_app;
        ShareHost& m_host;
        ShareNotifier& m_notifier;
    };
}
