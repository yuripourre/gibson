#pragma once

#include "Probe.h"
#include "SystemMonitor.h"

#include <string>
#include <vector>

namespace Gibson
{
    // One row of ListUnitFiles: a unit path or name, and its enablement.
    struct UnitFileRecord
    {
        std::string name;
        std::string state;
    };

    // One row of ListUnits: the loaded unit, without its job.
    struct LoadedUnitRecord
    {
        std::string name;
        std::string description;
        std::string active;
        std::string sub;
    };

    // Your *.service units. A unit file under /etc/systemd/system or
    // /usr/local/lib/systemd/system stays, as does an enabled unit and an
    // installed docker.service. Vendor units that are only disabled or static,
    // and loaded units with no file, are left out. A file with nothing loaded
    // is inactive. Failed first, then ones that are changing, then active,
    // then the rest, and by name inside each group.
    std::vector<SystemService> MergeServices(const std::vector<UnitFileRecord>& files, const std::vector<LoadedUnitRecord>& loaded);

    // The system manager's services, from the system bus. Empty when the bus
    // cannot be reached; a later failed refresh keeps the last list.
    class ServiceProbe : public Probe
    {
    public:
        ServiceProbe();
        ~ServiceProbe() override;
        void Read(SystemSample& sample) override;

    private:
        struct Bus;
        // The system bus, opened on first use. Null until then, and after a failed refresh.
        Bus* m_bus{};
        std::vector<SystemService> m_last;
        // The unit files (a scan of every unit folder by the manager) and the loaded units are asked
        // for far less often than the monitor samples: each is kept, and asked again after its own wait.
        std::vector<UnitFileRecord> m_files;
        std::vector<LoadedUnitRecord> m_units;
        int64_t m_filesAt{};
        int64_t m_unitsAt{};
    };
}
