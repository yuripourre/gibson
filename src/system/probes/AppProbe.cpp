#include "AppProbe.h"

#include "Text.h"

namespace Gibson
{
    void AppProbe::Read(SystemSample& sample)
    {
        for (const char* slice : {"app.slice/", "session.slice/"})
        {
            const std::string dir = m_manager + slice;
            for (const std::string& name : m_files.List(dir))
            {
                if (sample.units.size() >= MaxUnits)
                {
                    return;
                }
                // Commands show as commands.
                if (name.starts_with("gibson-cmd-") || !(name.ends_with(".scope") || name.ends_with(".service") || name.ends_with(".slice")))
                {
                    continue;
                }
                const std::string path = dir + name + "/";
                const int processes = static_cast<int>(ToNumber(m_files.Read(path + "pids.current")));
                if (processes == 0)
                {
                    continue;
                }
                sample.units.push_back({name, ValueOf(m_files.Read(path + "cpu.stat"), "usage_usec"),
                    static_cast<double>(ToNumber(m_files.Read(path + "memory.current"))), processes});
            }
        }
    }
}
