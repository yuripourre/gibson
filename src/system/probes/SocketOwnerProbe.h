#pragma once

#include "Probe.h"

#include <cstdint>
#include <map>
#include <string>

namespace Gibson
{
    // Which app and process hold each TCP socket inode, from /proc/pid/fd,
    // and who listens on each port (the user it runs as, when its process's
    // files cannot be read).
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
        void NameListeners(SystemSample& sample);

        std::map<uint64_t, std::pair<std::string, std::string>> m_owners;
        // By listening socket inode; kept while the socket is, found or not,
        // so one nobody can see is looked for only once.
        std::map<uint64_t, ListenerOwner> m_listeners;
    };
}
