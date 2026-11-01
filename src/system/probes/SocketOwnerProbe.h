#pragma once

#include "Probe.h"

#include <cstdint>
#include <map>
#include <string>

namespace Gibson
{
    // Which app and process hold each TCP socket inode, from /proc/pid/fd.
    class SocketOwnerProbe : public Probe
    {
    public:
        SocketOwnerProbe(const HostFiles& files, std::string manager)
            : m_files{files}
            , m_manager{std::move(manager)}
        {
        }
        void Read(SystemSample& sample) override;

    private:
        const HostFiles& m_files;
        std::string m_manager;
        std::map<uint64_t, std::pair<std::string, std::string>> m_owners;
    };
}
