// Windows readers for the same SystemSample the Linux probes fill.
// Advance and the landscape do not change.

#include "CgroupParsers.h"
#include "probes/AppProbe.h"
#include "probes/ContainerProbe.h"
#include "probes/CpuProbe.h"
#include "probes/DiskProbe.h"
#include "probes/LinkProbe.h"
#include "probes/MemoryProbe.h"
#include "probes/NetworkProbe.h"
#include "probes/PressureProbe.h"
#include "probes/ServiceProbe.h"
#include "probes/SocketOwnerProbe.h"
#include "probes/ThermalProbe.h"
#include "probes/VideoProbe.h"

#include <winsock2.h>
#include <ws2tcpip.h>
#include <objbase.h>
#include <winioctl.h>

#include "WinPort.h"
#include "WindowRules.h"
#include "win/TopWindows.h"

#include <dxgi.h>
#include <iphlpapi.h>
#include <netioapi.h>
#include <pdh.h>
#include <pdhmsg.h>
#include <psapi.h>
#include <tlhelp32.h>
#include <wbemidl.h>

#include <algorithm>
#include <cwchar>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <vector>

namespace Gibson
{
    namespace
    {
        constexpr size_t MaxSockets = 512;
        constexpr size_t ShortId = 12;
        constexpr int Established = 5;
        constexpr int SynSent = 3;
        constexpr int SynReceived = 4;
        constexpr int Listening = 2;
        constexpr uint32_t Loopback = 0x7f000001u;
        constexpr double KelvinScale = 273.15;
        constexpr double Tenths = 10.0;
        constexpr unsigned HundredNsPerUsec = 10;
        constexpr ULONG ProcessorPerformance = 8;

        struct ProcessorSample
        {
            LARGE_INTEGER IdleTime;
            LARGE_INTEGER KernelTime;
            LARGE_INTEGER UserTime;
            LARGE_INTEGER DpcTime;
            LARGE_INTEGER InterruptTime;
            ULONG InterruptCount;
        };

        uint64_t FileTime(const FILETIME& time)
        {
            ULARGE_INTEGER value{};
            value.LowPart = time.dwLowDateTime;
            value.HighPart = time.dwHighDateTime;
            return value.QuadPart;
        }

        std::string BaseName(const std::wstring& path)
        {
            const size_t slash = path.find_last_of(L"\\/");
            std::wstring name = slash == std::wstring::npos ? path : path.substr(slash + 1);
            if (name.size() > 4 && _wcsicmp(name.c_str() + name.size() - 4, L".exe") == 0)
            {
                name.resize(name.size() - 4);
            }
            return Narrow(name);
        }

        std::string ProcessName(DWORD pid)
        {
            const HANDLE process = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
            if (process == nullptr)
            {
                return {};
            }
            wchar_t path[MAX_PATH];
            DWORD length = MAX_PATH;
            std::string name;
            if (QueryFullProcessImageNameW(process, 0, path, &length))
            {
                name = BaseName(std::wstring(path, length));
            }
            CloseHandle(process);
            return name;
        }

        // The executable's path, so a service can be told from its folder.
        std::string ProcessImage(DWORD pid)
        {
            const HANDLE process = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
            if (process == nullptr)
            {
                return {};
            }
            wchar_t path[MAX_PATH];
            DWORD length = MAX_PATH;
            std::string image;
            if (QueryFullProcessImageNameW(process, 0, path, &length))
            {
                image = Narrow(std::wstring(path, length));
            }
            CloseHandle(process);
            return image;
        }

        bool HiddenAddress(uint32_t address)
        {
            return address == Loopback || (address >> 24) == 127;
        }

        void AddSocket(SystemSample& sample, uint32_t localAddress, int localPort, const std::string& remote, int remotePort, int state, DWORD pid)
        {
            if (sample.sockets.size() >= MaxSockets && state != Listening)
            {
                return;
            }
            if (state == Listening)
            {
                sample.listening.push_back(localPort);
                sample.listeners.push_back({localPort, pid, 0});
                if (!HiddenAddress(localAddress) && localAddress != 0)
                {
                    sample.exposed.push_back(localPort);
                }
                return;
            }
            if (state != Established && state != SynSent && state != SynReceived)
            {
                return;
            }
            Socket socket;
            socket.remote = remote;
            socket.remotePort = remotePort;
            socket.localPort = localPort;
            socket.established = state == Established;
            socket.outgoing = state == SynSent;
            socket.inode = pid;
            socket.process = ProcessName(pid);
            sample.sockets.push_back(std::move(socket));
        }

        // Each process's executable name by id, from a Toolhelp snapshot,
        // which needs no access to the processes themselves.
        std::map<DWORD, std::string> SnapshotNames()
        {
            std::map<DWORD, std::string> names;
            const HANDLE snapshot = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
            if (snapshot == INVALID_HANDLE_VALUE)
            {
                return names;
            }
            PROCESSENTRY32W entry{};
            entry.dwSize = sizeof(entry);
            for (BOOL more = Process32FirstW(snapshot, &entry); more; more = Process32NextW(snapshot, &entry))
            {
                names[entry.th32ProcessID] = BaseName(entry.szExeFile);
            }
            CloseHandle(snapshot);
            return names;
        }

        std::string HttpBody(const std::string& response)
        {
            const size_t body = response.find("\r\n\r\n");
            return body == std::string::npos ? std::string{} : response.substr(body + 4);
        }

        double PackageCelsius()
        {
            const HRESULT started = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
            if (FAILED(started) && started != RPC_E_CHANGED_MODE)
            {
                return 0;
            }
            double celsius = 0;
            IWbemLocator* locator = nullptr;
            if (SUCCEEDED(CoCreateInstance(CLSID_WbemLocator, nullptr, CLSCTX_INPROC_SERVER, IID_IWbemLocator, reinterpret_cast<void**>(&locator))))
            {
                IWbemServices* services = nullptr;
                BSTR path = SysAllocString(L"ROOT\\WMI");
                const HRESULT connected = locator->ConnectServer(path, nullptr, nullptr, nullptr, 0, nullptr, nullptr, &services);
                SysFreeString(path);
                if (SUCCEEDED(connected))
                {
                    CoSetProxyBlanket(services, RPC_C_AUTHN_WINNT, RPC_C_AUTHZ_NONE, nullptr, RPC_C_AUTHN_LEVEL_CALL, RPC_C_IMP_LEVEL_IMPERSONATE, nullptr, EOAC_NONE);
                    IEnumWbemClassObject* enumerator = nullptr;
                    BSTR language = SysAllocString(L"WQL");
                    BSTR query = SysAllocString(L"SELECT CurrentTemperature FROM MSAcpi_ThermalZoneTemperature");
                    const HRESULT queried = services->ExecQuery(language, query, WBEM_FLAG_FORWARD_ONLY, nullptr, &enumerator);
                    SysFreeString(language);
                    SysFreeString(query);
                    if (SUCCEEDED(queried))
                    {
                        IWbemClassObject* object = nullptr;
                        ULONG got = 0;
                        if (enumerator->Next(1000, 1, &object, &got) == S_OK && object != nullptr)
                        {
                            VARIANT value;
                            VariantInit(&value);
                            if (SUCCEEDED(object->Get(L"CurrentTemperature", 0, &value, nullptr, nullptr)) && value.vt == VT_I4)
                            {
                                celsius = static_cast<double>(value.lVal) / Tenths - KelvinScale;
                            }
                            VariantClear(&value);
                            object->Release();
                        }
                        enumerator->Release();
                    }
                    services->Release();
                }
                locator->Release();
            }
            if (started == S_OK)
            {
                CoUninitialize();
            }
            return celsius > 0 && celsius < 150 ? celsius : 0;
        }
    }

    std::string AskDockerSocket()
    {
        const HANDLE pipe = CreateFileW(L"\\\\.\\pipe\\docker_engine", GENERIC_READ | GENERIC_WRITE, 0, nullptr, OPEN_EXISTING, 0, nullptr);
        if (pipe == INVALID_HANDLE_VALUE)
        {
            return {};
        }
        const char request[] = "GET /containers/json HTTP/1.0\r\nHost: docker\r\n\r\n";
        DWORD written = 0;
        const BOOL sent = WriteFile(pipe, request, sizeof(request) - 1, &written, nullptr);
        std::string response;
        char buffer[8192];
        DWORD got = 0;
        while (sent && ReadFile(pipe, buffer, sizeof(buffer), &got, nullptr) && got > 0 && response.size() < (4u << 20))
        {
            response.append(buffer, got);
        }
        CloseHandle(pipe);
        return HttpBody(response);
    }

    void MemoryProbe::Read(SystemSample& sample)
    {
        MEMORYSTATUSEX memory{};
        memory.dwLength = sizeof(memory);
        if (!GlobalMemoryStatusEx(&memory))
        {
            return;
        }
        sample.memTotal = static_cast<double>(memory.ullTotalPhys);
        sample.memAvailable = static_cast<double>(memory.ullAvailPhys);
        if (memory.ullTotalPageFile > memory.ullTotalPhys)
        {
            sample.swapTotal = static_cast<double>(memory.ullTotalPageFile - memory.ullTotalPhys);
            sample.swapFree = static_cast<double>(memory.ullAvailPageFile > memory.ullAvailPhys ? memory.ullAvailPageFile - memory.ullAvailPhys : 0);
        }
    }

    void PressureProbe::Read(SystemSample&)
    {
        // Windows has no pressure-stall files. The fields stay at zero.
    }

    void CpuProbe::Read(SystemSample& sample)
    {
        FILETIME idle{};
        FILETIME kernel{};
        FILETIME user{};
        if (GetSystemTimes(&idle, &kernel, &user))
        {
            const uint64_t idleTicks = FileTime(idle);
            const uint64_t kernelTicks = FileTime(kernel);
            const uint64_t userTicks = FileTime(user);
            const uint64_t busy = kernelTicks > idleTicks ? kernelTicks - idleTicks + userTicks : userTicks;
            sample.cpu.push_back({busy, kernelTicks + userTicks});
        }
        using Query = LONG(WINAPI*)(ULONG, void*, ULONG, ULONG*);
        const auto query = reinterpret_cast<Query>(GetProcAddress(GetModuleHandleW(L"ntdll.dll"), "NtQuerySystemInformation"));
        if (query == nullptr)
        {
            return;
        }
        std::vector<ProcessorSample> cores(64);
        ULONG bytes = 0;
        if (query(ProcessorPerformance, cores.data(), static_cast<ULONG>(cores.size() * sizeof(ProcessorSample)), &bytes) < 0 || bytes < sizeof(ProcessorSample))
        {
            return;
        }
        const size_t count = bytes / sizeof(ProcessorSample);
        for (size_t i = 0; i < count; ++i)
        {
            const uint64_t idleTicks = static_cast<uint64_t>(cores[i].IdleTime.QuadPart);
            const uint64_t kernelTicks = static_cast<uint64_t>(cores[i].KernelTime.QuadPart);
            const uint64_t userTicks = static_cast<uint64_t>(cores[i].UserTime.QuadPart);
            const uint64_t total = kernelTicks + userTicks;
            const uint64_t busy = total > idleTicks ? total - idleTicks : 0;
            sample.cpu.push_back({busy, total});
        }
    }

    void ThermalProbe::Read(SystemSample& sample)
    {
        sample.packageTemp = PackageCelsius();
        sample.throttles = 0;
    }

    namespace
    {
        constexpr UINT NvidiaVendor = 0x10DE;
        constexpr size_t LuidPrefixSize = 40;

        // Dedicated memory in use on each adapter by every process, from the
        // "GPU Adapter Memory" counters (what Task Manager shows). The query
        // is opened once; the wildcard picks up adapters that appear later.
        class AdapterMemoryCounters
        {
        public:
            AdapterMemoryCounters()
            {
                if (PdhOpenQueryW(nullptr, 0, &m_query) != ERROR_SUCCESS)
                {
                    m_query = nullptr;
                    return;
                }
                if (PdhAddEnglishCounterW(m_query, L"\\GPU Adapter Memory(*)\\Dedicated Usage", 0, &m_counter) != ERROR_SUCCESS)
                {
                    PdhCloseQuery(m_query);
                    m_query = nullptr;
                }
            }
            ~AdapterMemoryCounters()
            {
                if (m_query != nullptr)
                {
                    PdhCloseQuery(m_query);
                }
            }
            AdapterMemoryCounters(const AdapterMemoryCounters&) = delete;
            AdapterMemoryCounters& operator=(const AdapterMemoryCounters&) = delete;

            // Bytes in use on the adapter `luid`: its instances are named
            // luid_0x<high>_0x<low>_phys_<n>.
            double Used(const LUID& luid)
            {
                if (m_query == nullptr || PdhCollectQueryData(m_query) != ERROR_SUCCESS)
                {
                    return 0;
                }
                DWORD size = 0;
                DWORD count = 0;
                if (PdhGetFormattedCounterArrayW(m_counter, PDH_FMT_LARGE, &size, &count, nullptr) != static_cast<PDH_STATUS>(PDH_MORE_DATA))
                {
                    return 0;
                }
                std::vector<BYTE> buffer(size);
                auto* items = reinterpret_cast<PDH_FMT_COUNTERVALUE_ITEM_W*>(buffer.data());
                if (PdhGetFormattedCounterArrayW(m_counter, PDH_FMT_LARGE, &size, &count, items) != ERROR_SUCCESS)
                {
                    return 0;
                }
                wchar_t prefix[LuidPrefixSize]{};
                swprintf(prefix, LuidPrefixSize, L"luid_0x%08lX_0x%08lX", static_cast<unsigned long>(luid.HighPart),
                         static_cast<unsigned long>(luid.LowPart));
                const size_t prefixLength = wcslen(prefix);
                double used = 0;
                for (DWORD i = 0; i < count; ++i)
                {
                    if (_wcsnicmp(items[i].szName, prefix, prefixLength) == 0 && items[i].FmtValue.CStatus == ERROR_SUCCESS)
                    {
                        used += static_cast<double>(items[i].FmtValue.largeValue);
                    }
                }
                return used;
            }

        private:
            PDH_HQUERY m_query{};
            PDH_HCOUNTER m_counter{};
        };
    }

    void VideoProbe::Read(SystemSample& sample)
    {
        sample.gpus.clear();
        IDXGIFactory1* factory = nullptr;
        if (FAILED(CreateDXGIFactory1(IID_IDXGIFactory1, reinterpret_cast<void**>(&factory))))
        {
            return;
        }
        struct Adapter
        {
            VideoMemory memory;
            LUID luid{};
            UINT vendor{};
        };
        std::vector<Adapter> adapters;
        IDXGIAdapter1* adapter = nullptr;
        for (UINT index = 0; factory->EnumAdapters1(index, &adapter) != DXGI_ERROR_NOT_FOUND; ++index)
        {
            DXGI_ADAPTER_DESC1 desc{};
            if (SUCCEEDED(adapter->GetDesc1(&desc)) && (desc.Flags & DXGI_ADAPTER_FLAG_SOFTWARE) == 0 && desc.DedicatedVideoMemory > 0)
            {
                adapters.push_back({{Narrow(desc.Description), 0, static_cast<double>(desc.DedicatedVideoMemory)}, desc.AdapterLuid, desc.VendorId});
            }
            adapter->Release();
        }
        factory->Release();
        std::stable_sort(adapters.begin(), adapters.end(), [](const Adapter& a, const Adapter& b) { return a.memory.total > b.memory.total; });
        static AdapterMemoryCounters counters;
        bool nvidiaTaken = false;
        for (Adapter& card : adapters)
        {
            if (sample.gpus.size() >= MaxGpus)
            {
                break;
            }
            // NVML knows the biggest NVIDIA card's use best (CUDA's too).
            if (card.vendor == NvidiaVendor && !nvidiaTaken)
            {
                nvidiaTaken = true;
                if (const std::optional<GpuMemory> memory = m_nvidia->Largest())
                {
                    card.memory.total = memory->total;
                    card.memory.used = memory->used;
                    sample.gpus.push_back(card.memory);
                    continue;
                }
            }
            card.memory.used = std::min(counters.Used(card.luid), card.memory.total);
            sample.gpus.push_back(card.memory);
        }
    }

    void NetworkProbe::Read(SystemSample& sample)
    {
        PMIB_IF_TABLE2 table = nullptr;
        if (GetIfTable2(&table) == NO_ERROR && table != nullptr)
        {
            for (ULONG i = 0; i < table->NumEntries; ++i)
            {
                const MIB_IF_ROW2& row = table->Table[i];
                if (row.Type == IF_TYPE_SOFTWARE_LOOPBACK)
                {
                    continue;
                }
                sample.rx += row.InOctets;
                sample.tx += row.OutOctets;
                const std::string name = Narrow(row.Alias);
                sample.linkFaults[name] = {row.InErrors + row.OutErrors, row.InDiscards + row.OutDiscards};
            }
            FreeMibTable(table);
        }
        MIB_TCPSTATS stats{};
        if (GetTcpStatisticsEx(&stats, AF_INET) == NO_ERROR)
        {
            sample.activeOpens = stats.dwActiveOpens;
            sample.passiveOpens = stats.dwPassiveOpens;
            sample.attemptFails = stats.dwAttemptFails;
            sample.resets = stats.dwEstabResets;
            sample.retransSegs = stats.dwRetransSegs;
            sample.outSegs = stats.dwOutSegs;
        }

        DWORD size = 0;
        GetExtendedTcpTable(nullptr, &size, FALSE, AF_INET, TCP_TABLE_OWNER_PID_ALL, 0);
        std::vector<char> bytes(size);
        if (size > 0 && GetExtendedTcpTable(bytes.data(), &size, FALSE, AF_INET, TCP_TABLE_OWNER_PID_ALL, 0) == NO_ERROR)
        {
            const auto* rows = reinterpret_cast<MIB_TCPTABLE_OWNER_PID*>(bytes.data());
            for (DWORD i = 0; i < rows->dwNumEntries; ++i)
            {
                const MIB_TCPROW_OWNER_PID& row = rows->table[i];
                char remote[INET_ADDRSTRLEN] = {};
                in_addr address{};
                address.s_addr = row.dwRemoteAddr;
                inet_ntop(AF_INET, &address, remote, sizeof(remote));
                AddSocket(sample, ntohl(row.dwLocalAddr), ntohs(static_cast<uint16_t>(row.dwLocalPort)), remote,
                    ntohs(static_cast<uint16_t>(row.dwRemotePort)), static_cast<int>(row.dwState), row.dwOwningPid);
            }
        }
    }

    void SocketOwnerProbe::Read(SystemSample& sample)
    {
        // NetworkProbe already stored the owning process on each connected
        // socket; listeners have only their process id (in `inode`).
        std::set<uint64_t> live;
        for (const ListenSocket& listener : sample.listeners)
        {
            live.insert(listener.inode);
        }
        std::erase_if(m_listeners, [&](const auto& entry) { return !live.count(entry.first); });

        // Names from a process snapshot, for processes too protected to open.
        std::optional<std::map<DWORD, std::string>> snapshotNames;
        for (const ListenSocket& listener : sample.listeners)
        {
            if (m_listeners.count(listener.inode))
            {
                continue;
            }
            const DWORD pid = static_cast<DWORD>(listener.inode);
            const std::string image = ProcessImage(pid);
            std::string name = ProcessName(pid);
            if (name.empty())
            {
                if (!snapshotNames)
                {
                    snapshotNames = SnapshotNames();
                }
                const auto found = snapshotNames->find(pid);
                name = found != snapshotNames->end() ? found->second : "pid " + std::to_string(pid);
            }
            m_listeners[listener.inode] = {name, {}, image};
        }

        sample.listenerOwners.clear();
        for (const ListenSocket& listener : sample.listeners)
        {
            if (const auto owner = m_listeners.find(listener.inode); owner != m_listeners.end())
            {
                sample.listenerOwners.emplace(listener.port, owner->second);
            }
        }
    }

    void LinkProbe::Read(SystemSample& sample)
    {
        PMIB_IF_TABLE2 table = nullptr;
        if (GetIfTable2(&table) != NO_ERROR || table == nullptr)
        {
            return;
        }
        for (ULONG i = 0; i < table->NumEntries; ++i)
        {
            const MIB_IF_ROW2& row = table->Table[i];
            const std::string name = Narrow(row.Alias);
            if (!ShowLink(name) || IsVirtualAdapter(name) || row.Type == IF_TYPE_SOFTWARE_LOOPBACK)
            {
                continue;
            }
            const bool vpn = row.Type == IF_TYPE_PPP || row.Type == IF_TYPE_TUNNEL || IsTunnelName(name);
            sample.links.push_back({name, row.OperStatus == IfOperStatusUp, vpn, row.Type == IF_TYPE_IEEE80211});
        }
        FreeMibTable(table);
        std::sort(sample.links.begin(), sample.links.end(), [](const auto& a, const auto& b) { return a.name < b.name; });
    }

    void DiskProbe::Read(SystemSample& sample)
    {
        wchar_t drives[512];
        const DWORD length = GetLogicalDriveStringsW(static_cast<DWORD>(std::size(drives)), drives);
        if (length == 0 || length >= std::size(drives))
        {
            return;
        }
        for (const wchar_t* drive = drives; *drive != L'\0' && sample.mounts.size() < DiskProbe::MaxDisks; drive += wcslen(drive) + 1)
        {
            if (GetDriveTypeW(drive) != DRIVE_FIXED)
            {
                continue;
            }
            ULARGE_INTEGER free{};
            ULARGE_INTEGER total{};
            if (!GetDiskFreeSpaceExW(drive, nullptr, &total, &free) || total.QuadPart == 0)
            {
                continue;
            }
            const std::string path = Narrow(drive);
            const std::string device = path.size() >= 2 ? path.substr(0, 2) : path;
            sample.mounts.push_back({path, device, static_cast<double>(total.QuadPart), static_cast<double>(total.QuadPart - free.QuadPart)});
            const std::wstring devicePath = L"\\\\.\\" + std::wstring(drive, 2);
            const HANDLE disk = CreateFileW(devicePath.c_str(), 0, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING, 0, nullptr);
            if (disk == INVALID_HANDLE_VALUE)
            {
                continue;
            }
            DISK_PERFORMANCE performance{};
            DWORD got = 0;
            if (DeviceIoControl(disk, IOCTL_DISK_PERFORMANCE, nullptr, 0, &performance, sizeof(performance), &got, nullptr))
            {
                sample.sectors[device] = static_cast<uint64_t>(performance.BytesRead.QuadPart + performance.BytesWritten.QuadPart) / 512;
            }
            CloseHandle(disk);
        }
    }

    void AppProbe::Read(SystemSample& sample)
    {
        // An app is a program with a window Alt-Tab would show (on any virtual
        // desktop), named the way the open windows name theirs.
        std::map<DWORD, std::string> windows;
        for (const TopWindow& window : ReadTopWindows())
        {
            WindowFacts facts = window.facts;
            facts.cloaked = false;
            if (window.pid != 0 && ListedLikeAltTab(facts))
            {
                windows[window.pid];
            }
        }
        std::map<std::string, SystemSample::Unit> grouped;
        for (auto& [pid, name] : windows)
        {
            const HANDLE process = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION | PROCESS_VM_READ, FALSE, pid);
            if (process == nullptr)
            {
                continue;
            }
            wchar_t path[MAX_PATH];
            DWORD pathLength = MAX_PATH;
            if (!QueryFullProcessImageNameW(process, 0, path, &pathLength))
            {
                CloseHandle(process);
                continue;
            }
            const std::string program = Narrow(std::wstring(path, pathLength));
            name = AppIdFromExePath(program);
            PROCESS_MEMORY_COUNTERS_EX memory{};
            memory.cb = sizeof(memory);
            FILETIME created{};
            FILETIME exited{};
            FILETIME kernel{};
            FILETIME user{};
            const bool haveMemory = GetProcessMemoryInfo(process, reinterpret_cast<PROCESS_MEMORY_COUNTERS*>(&memory), sizeof(memory)) != FALSE;
            const bool haveCpu = GetProcessTimes(process, &created, &exited, &kernel, &user) != FALSE;
            CloseHandle(process);
            if (name.empty() || name == "gibson" || name == "gibson-desktop" || name == "gibson-supervisor" || !haveMemory)
            {
                continue;
            }
            SystemSample::Unit& unit = grouped[name];
            unit.name = name;
            unit.desktopId = name;
            // The program's own icon (render/win/ShellIcon reads it).
            if (unit.iconFile.empty())
            {
                unit.iconFile = program;
            }
            unit.memory += static_cast<double>(memory.WorkingSetSize);
            if (haveCpu)
            {
                unit.cpuUsec += (FileTime(kernel) + FileTime(user)) / HundredNsPerUsec;
            }
            unit.processes += 1;
        }
        std::vector<SystemSample::Unit> units;
        units.reserve(grouped.size());
        for (auto& [name, unit] : grouped)
        {
            units.push_back(std::move(unit));
        }
        std::sort(units.begin(), units.end(), [](const SystemSample::Unit& a, const SystemSample::Unit& b) { return a.memory > b.memory; });
        if (units.size() > AppProbe::MaxUnits)
        {
            units.resize(AppProbe::MaxUnits);
        }
        sample.units = std::move(units);
    }

    void ContainerProbe::Read(SystemSample& sample)
    {
        for (ContainerName& container : DockerNames(AskDockerSocket()))
        {
            if (sample.containers.size() >= ContainerProbe::MaxContainers)
            {
                break;
            }
            SystemSample::Container row;
            row.id = container.id;
            row.engine = "docker";
            row.name = container.name.empty() ? container.id.substr(0, std::min(ShortId, container.id.size())) : container.name;
            row.image = container.image;
            sample.containers.push_back(std::move(row));
        }
    }

    void ServiceProbe::Read(SystemSample& sample)
    {
        const SC_HANDLE manager = OpenSCManagerW(nullptr, nullptr, SC_MANAGER_ENUMERATE_SERVICE);
        if (manager == nullptr)
        {
            sample.services = m_last;
            return;
        }
        DWORD needed = 0;
        DWORD count = 0;
        DWORD resume = 0;
        EnumServicesStatusExW(manager, SC_ENUM_PROCESS_INFO, SERVICE_WIN32, SERVICE_STATE_ALL, nullptr, 0, &needed, &count, &resume, nullptr);
        std::vector<char> buffer(needed);
        resume = 0;
        if (!EnumServicesStatusExW(manager, SC_ENUM_PROCESS_INFO, SERVICE_WIN32, SERVICE_STATE_ALL, reinterpret_cast<LPBYTE>(buffer.data()), needed, &needed, &count, &resume, nullptr))
        {
            CloseServiceHandle(manager);
            sample.services = m_last;
            return;
        }
        const auto* rows = reinterpret_cast<ENUM_SERVICE_STATUS_PROCESSW*>(buffer.data());
        std::vector<SystemService> services;
        for (DWORD i = 0; i < count; ++i)
        {
            const ENUM_SERVICE_STATUS_PROCESSW& row = rows[i];
            std::string active = "inactive";
            std::string sub = "dead";
            switch (row.ServiceStatusProcess.dwCurrentState)
            {
            case SERVICE_RUNNING:
                active = "active";
                sub = "running";
                break;
            case SERVICE_START_PENDING:
                active = "activating";
                sub = "start";
                break;
            case SERVICE_STOP_PENDING:
                active = "deactivating";
                sub = "stop";
                break;
            case SERVICE_PAUSED:
                active = "inactive";
                sub = "paused";
                break;
            default:
                break;
            }
            std::string fileState = "disabled";
            const SC_HANDLE service = OpenServiceW(manager, row.lpServiceName, SERVICE_QUERY_CONFIG);
            if (service != nullptr)
            {
                DWORD configBytes = 0;
                QueryServiceConfigW(service, nullptr, 0, &configBytes);
                std::vector<char> configBuffer(configBytes);
                auto* config = reinterpret_cast<QUERY_SERVICE_CONFIGW*>(configBuffer.data());
                if (QueryServiceConfigW(service, config, configBytes, &configBytes))
                {
                    fileState = config->dwStartType == SERVICE_AUTO_START ? "enabled" : "disabled";
                }
                CloseServiceHandle(service);
            }
            if (active == "inactive" && fileState != "enabled")
            {
                continue;
            }
            SystemService item;
            item.name = Narrow(row.lpServiceName);
            item.description = Narrow(row.lpDisplayName);
            item.active = active;
            item.sub = sub;
            item.fileState = fileState;
            services.push_back(std::move(item));
        }
        CloseServiceHandle(manager);
        std::sort(services.begin(), services.end(), [](const SystemService& a, const SystemService& b) {
            const auto rank = [](const std::string& state) {
                if (state == "activating" || state == "deactivating")
                {
                    return 0;
                }
                return state == "active" ? 1 : 2;
            };
            if (rank(a.active) != rank(b.active))
            {
                return rank(a.active) < rank(b.active);
            }
            return a.name < b.name;
        });
        m_last = std::move(services);
        sample.services = m_last;
    }
}
