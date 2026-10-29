#pragma once

#include "Probe.h"

namespace Gibson
{
    // Traffic and errors per interface (/proc/net/dev), TCP counters
    // (/proc/net/snmp), and the TCP sockets (/proc/net/tcp, tcp6).
    class NetworkProbe : public Probe
    {
    public:
        explicit NetworkProbe(const HostFiles& files)
            : m_files{files}
        {
        }
        void Read(SystemSample& sample) override;

    private:
        const HostFiles& m_files;
    };
}
