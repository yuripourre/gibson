#pragma once

#include "Probe.h"

#include <string>

namespace Gibson
{
    // The user's apps and session services: one cgroup each under the user's
    // service manager (`manager`, ending in '/'), read whole, so a slice
    // counts everything under it. Gibson's own commands are left out. A
    // terminal's Claude Code sessions come from `claudeSessions` (ending in
    // '/'): the file of each claude process in it, read by its pid alone.
    class AppProbe : public Probe
    {
    public:
        static constexpr size_t MaxUnits = 160;

        AppProbe(const HostFiles& files, std::string manager, std::string claudeSessions = {})
            : m_files{files}
            , m_manager{std::move(manager)}
            , m_claudeSessions{std::move(claudeSessions)}
        {
        }
        void Read(SystemSample& sample) override;

    private:
        const HostFiles& m_files;
        std::string m_manager;
        std::string m_claudeSessions;
    };
}
