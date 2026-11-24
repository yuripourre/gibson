#include "NetworkProbe.h"

#include "NetParsers.h"

namespace Gibson
{
#if !defined(_WIN32) && !defined(__APPLE__)
    namespace
    {
        constexpr size_t MaxSockets = 512;
    }

    void NetworkProbe::Read(SystemSample& sample)
    {
        for (const auto& [name, counters] : ParseNetDevices(m_files.Read("/proc/net/dev")))
        {
            if (name != "lo")
            {
                sample.rx += counters.rx;
                sample.tx += counters.tx;
            }
            sample.linkFaults[name] = {counters.errors, counters.drops};
        }
        const TcpCounters tcp = ParseTcpSnmp(m_files.Read("/proc/net/snmp"));
        sample.activeOpens = tcp.activeOpens;
        sample.passiveOpens = tcp.passiveOpens;
        sample.attemptFails = tcp.attemptFails;
        sample.resets = tcp.resets;
        sample.retransSegs = tcp.retransSegs;
        sample.outSegs = tcp.outSegs;

        TcpTable table;
        ParseTcpTable(m_files.Read("/proc/net/tcp"), false, MaxSockets, table);
        ParseTcpTable(m_files.Read("/proc/net/tcp6"), true, MaxSockets, table);
        MarkIncoming(table);
        sample.sockets = std::move(table.sockets);
        sample.listening.assign(table.listening.begin(), table.listening.end());
        sample.exposed.assign(table.exposed.begin(), table.exposed.end());
        sample.listeners = std::move(table.listeners);
    }
#endif
}
