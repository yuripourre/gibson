#include "Nvml.h"

#ifdef _WIN32
#include <windows.h>
#else
#include <dlfcn.h>
#endif

namespace Gibson
{
    namespace
    {
        // The few NVML declarations used (nvml.h is not needed to build).
        using NvmlReturn = int;
        constexpr NvmlReturn NvmlSuccess = 0;
        using NvmlDevice = struct NvmlDeviceOpaque*;
        struct NvmlMemory
        {
            unsigned long long total;
            unsigned long long free;
            unsigned long long used;
        };
        constexpr unsigned NameSize = 96;

        void* OpenLibrary()
        {
#ifdef _WIN32
            if (HMODULE module = LoadLibraryW(L"nvml.dll"))
            {
                return reinterpret_cast<void*>(module);
            }
            // Drivers before 2019 kept it here instead of in System32.
            return reinterpret_cast<void*>(LoadLibraryW(L"C:\\Program Files\\NVIDIA Corporation\\NVSMI\\nvml.dll"));
#else
            return dlopen("libnvidia-ml.so.1", RTLD_NOW | RTLD_LOCAL);
#endif
        }

        void* Symbol(void* library, const char* name)
        {
#ifdef _WIN32
            return reinterpret_cast<void*>(GetProcAddress(reinterpret_cast<HMODULE>(library), name));
#else
            return dlsym(library, name);
#endif
        }

        void CloseLibrary(void* library)
        {
#ifdef _WIN32
            FreeLibrary(reinterpret_cast<HMODULE>(library));
#else
            dlclose(library);
#endif
        }

        template <typename Function>
        bool Bind(void* library, const char* name, Function& function)
        {
            function = reinterpret_cast<Function>(Symbol(library, name));
            return function != nullptr;
        }
    }

    struct NvidiaMemory::Library
    {
        void* handle{};
        NvmlReturn (*init)(){};
        NvmlReturn (*shutdown)(){};
        NvmlReturn (*count)(unsigned*){};
        NvmlReturn (*byIndex)(unsigned, NvmlDevice*){};
        NvmlReturn (*byBusId)(const char*, NvmlDevice*){};
        NvmlReturn (*memory)(NvmlDevice, NvmlMemory*){};
        NvmlReturn (*name)(NvmlDevice, char*, unsigned){};
        bool started{};

        ~Library()
        {
            if (started)
            {
                shutdown();
            }
            if (handle != nullptr)
            {
                CloseLibrary(handle);
            }
        }

        std::optional<GpuMemory> Read(NvmlDevice device) const
        {
            NvmlMemory info{};
            if (memory(device, &info) != NvmlSuccess || info.total == 0)
            {
                return std::nullopt;
            }
            GpuMemory card;
            card.total = static_cast<double>(info.total);
            card.used = static_cast<double>(info.used < info.total ? info.used : info.total);
            char text[NameSize]{};
            card.name = name(device, text, NameSize) == NvmlSuccess ? std::string(text) : std::string("NVIDIA");
            return card;
        }
    };

    NvidiaMemory::NvidiaMemory() = default;
    NvidiaMemory::~NvidiaMemory() = default;

    NvidiaMemory::Library* NvidiaMemory::Open()
    {
        if (m_tried)
        {
            return m_library.get();
        }
        m_tried = true;
        auto library = std::make_unique<Library>();
        library->handle = OpenLibrary();
        if (library->handle == nullptr)
        {
            return nullptr;
        }
        const bool bound = Bind(library->handle, "nvmlInit_v2", library->init) &&
                           Bind(library->handle, "nvmlShutdown", library->shutdown) &&
                           Bind(library->handle, "nvmlDeviceGetCount_v2", library->count) &&
                           Bind(library->handle, "nvmlDeviceGetHandleByIndex_v2", library->byIndex) &&
                           Bind(library->handle, "nvmlDeviceGetHandleByPciBusId_v2", library->byBusId) &&
                           Bind(library->handle, "nvmlDeviceGetMemoryInfo", library->memory) &&
                           Bind(library->handle, "nvmlDeviceGetName", library->name);
        if (!bound || library->init() != NvmlSuccess)
        {
            return nullptr;
        }
        library->started = true;
        m_library = std::move(library);
        return m_library.get();
    }

    std::optional<GpuMemory> NvidiaMemory::Card(const std::string& pciBusId)
    {
        const Library* library = Open();
        NvmlDevice device{};
        if (library == nullptr || library->byBusId(pciBusId.c_str(), &device) != NvmlSuccess)
        {
            return std::nullopt;
        }
        return library->Read(device);
    }

    std::optional<GpuMemory> NvidiaMemory::Largest()
    {
        const Library* library = Open();
        unsigned count = 0;
        if (library == nullptr || library->count(&count) != NvmlSuccess)
        {
            return std::nullopt;
        }
        std::optional<GpuMemory> best;
        for (unsigned index = 0; index < count; ++index)
        {
            NvmlDevice device{};
            if (library->byIndex(index, &device) != NvmlSuccess)
            {
                continue;
            }
            const std::optional<GpuMemory> card = library->Read(device);
            if (card && (!best || card->total > best->total))
            {
                best = card;
            }
        }
        return best;
    }
}
