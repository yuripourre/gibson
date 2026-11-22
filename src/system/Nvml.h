#pragma once

#include <memory>
#include <optional>
#include <string>

namespace Gibson
{
    // One card's memory as its driver counts it: every process's, CUDA's too.
    struct GpuMemory
    {
        double total{};
        double used{};
        std::string name;
    };

    // NVIDIA's management library (NVML, what nvidia-smi reads), loaded from
    // the driver on first use. Without the driver or the library every
    // answer is none, and it is not looked for again.
    class NvidiaMemory
    {
    public:
        NvidiaMemory();
        virtual ~NvidiaMemory();
        NvidiaMemory(const NvidiaMemory&) = delete;
        NvidiaMemory& operator=(const NvidiaMemory&) = delete;

        // The card at `pciBusId` (as in sysfs: 0000:01:00.0), or none.
        virtual std::optional<GpuMemory> Card(const std::string& pciBusId);
        // The NVIDIA card with the most memory, or none.
        virtual std::optional<GpuMemory> Largest();

    private:
        struct Library;
        Library* Open();

        std::unique_ptr<Library> m_library;
        bool m_tried{};
    };
}
