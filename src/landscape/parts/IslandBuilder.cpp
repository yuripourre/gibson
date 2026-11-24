#include "IslandBuilder.h"

#include "Obelisk.h"
#include "Format.h"
#include "PeerText.h"
#include "Station.h"

#include <glib.h>

#include <algorithm>
#include <optional>

namespace Gibson
{
    namespace
    {
        constexpr size_t MaxIslandCommands = 5;
        constexpr float CommandStep = 0.9f;
        constexpr float CommandBackInset = 0.35f;
        constexpr float MonolithWidth = 0.45f;
        constexpr float MonolithHeight = 1.0f;
        constexpr float MonolithDepth = 0.28f;
        constexpr float MonolithScreenHeight = 0.12f;
        constexpr float MonolithScreenInset = 0.08f;
        constexpr float MonolithScreenDepth = 0.02f;
        constexpr float MonolithDarken = 0.45f;
        constexpr size_t MaxCommandTitleChars = 40;
        // Plates in a row on the pad; eight fit its width.
        constexpr size_t MaxIslandPorts = 8;
        constexpr float PortStep = 0.55f;
        // Back from the front edge, past the door, and still in front of the workers.
        constexpr float PortRowInset = 0.9f;
        // "CPU 34%  ·  62 °C" on the pad's floor in front of the prism, as on this computer's own pad.
        constexpr float CpuLabelZ = 0.75f;
        constexpr float CpuLabelHeight = 0.24f;

        std::string Truncated(const std::string& text, size_t characters)
        {
            if (!g_utf8_validate(text.c_str(), -1, nullptr) || g_utf8_strlen(text.c_str(), -1) <= static_cast<glong>(characters))
            {
                return g_utf8_validate(text.c_str(), -1, nullptr) ? text : std::string();
            }
            return text.substr(0, static_cast<size_t>(g_utf8_offset_to_pointer(text.c_str(), static_cast<glong>(characters)) - text.c_str()));
        }

        float Fraction(double used, double total)
        {
            return total > 0 ? static_cast<float>(std::clamp(used / total, 0.0, 1.0)) : 0.0f;
        }
    }

    float IslandFrontEdge(const Vec3& center)
    {
        return StationFrontEdge(center, IslandScale().padDepth);
    }

    void BuildIsland(const PeerView& peer, float x, float z, bool lit, const std::string& target, const std::string& detail, const Signals& signals,
        bool dark, const ServiceCatalog* services, LandGeometry& out, const ModelRoam& roam, const std::shared_ptr<const ModelMesh>& prismModel)
    {
        const bool known = lit && peer.stats.known;
        const StationScale scale = IslandScale();
        const float cpu = known ? static_cast<float>(peer.stats.cpuPercent) / PercentScale : 0.0f;
        // Hot glows like this computer's prism does: by its temperature when it tells one, else by its load.
        const bool hot = known && peer.celsius > 0;
        const float glow = hot ? HeatOf(peer.celsius) : cpu;
        const std::string heat = hot ? std::to_string(peer.celsius) + " °C" : std::string();
        const float memory = known ? Fraction(peer.stats.memUsed, peer.stats.memTotal) : 0.0f;
        const PadRim pad = PadRimFor(signals, lit);
        const std::string cpuText = known ? "CPU " + std::to_string(peer.stats.cpuPercent) + "%" +
                (peer.stats.cores > 0 ? " of " + std::to_string(peer.stats.cores) + " cores" : std::string()) +
                (hot ? "\n" + heat : std::string())
                                          : std::string("CPU");
        const std::string memoryText = known ? FormatSize(peer.stats.memUsed) + " of " + FormatSize(peer.stats.memTotal) : std::string("Memory");
        std::vector<LandBox> boxes;
        BuildStationCore(x, z, scale, lit, pad, glow, memory, -1, signals, out, &boxes, peer.name, target, cpuText, memoryText, {}, prismModel);
        if (known)
        {
            out.labels.push_back(PadLabel("CPU " + std::to_string(peer.stats.cpuPercent) + "%" + (hot ? "  ·  " + heat : std::string()), x,
                z + CpuLabelZ, CpuLabelHeight, PaletteFor(dark).subtext));
        }
        out.boxes.push_back({{x - scale.padWidth / 2, 0, z - scale.padDepth / 2}, {x + scale.padWidth / 2, scale.padHeight, z + scale.padDepth / 2},
            {peer.name, detail, {x, scale.padHeight, z}, 0, target}});
        for (LandBox& box : boxes)
        {
            out.boxes.push_back(std::move(box));
        }
        const size_t gpus = known ? std::min(peer.stats.gpus.size(), MaxIslandGpus) : 0;
        for (size_t i = 0; i < gpus; ++i)
        {
            const VideoMemory& gpu = peer.stats.gpus[i];
            const float vfill = Fraction(gpu.used, gpu.total);
            std::string vdetail = FormatSize(gpu.used) + " of " + FormatSize(gpu.total);
            if (!gpu.name.empty())
            {
                vdetail += "\n" + gpu.name;
            }
            std::vector<LandBox> videoBoxes;
            BuildStationVideo(x, z, scale, lit, vfill, signals, out, &videoBoxes, peer.name, target, vdetail, i, VideoTitle(i, gpus));
            for (LandBox& box : videoBoxes)
            {
                out.boxes.push_back(std::move(box));
            }
        }

        std::vector<PeerDisk> disks;
        if (known)
        {
            disks = peer.stats.disks;
            std::stable_sort(disks.begin(), disks.end(), [](const PeerDisk& a, const PeerDisk& b) {
                return Fraction(a.used, a.total) > Fraction(b.used, b.total);
            });
            disks.resize(std::min(disks.size(), scale.maxDisks));
        }
        const float pz = z + scale.tankZ;
        std::vector<StationDisk> stationDisks;
        for (size_t i = 0; i < disks.size(); ++i)
        {
            StationDisk entry;
            entry.fill = Fraction(disks[i].used, disks[i].total);
            entry.hoverTitle = peer.name + " · " + disks[i].name;
            entry.hoverDetail = FormatSize(disks[i].used) + " of " + FormatSize(disks[i].total);
            entry.pickAnchor = {x + scale.diskX + static_cast<float>(i) * scale.diskStep, scale.padHeight + scale.tankHeight, pz};
            stationDisks.push_back(std::move(entry));
        }
        BuildStationDisks(x + scale.diskX, pz, scale.padHeight, scale, signals.stone, signals, stationDisks, out, target);

        if (known)
        {
            // Along the pad's front, centered; the ones that fit, in port order.
            const size_t count = std::min(peer.stats.ports.size(), MaxIslandPorts);
            const float pz = z + scale.padDepth / 2 - PortRowInset;
            for (size_t i = 0; i < count; ++i)
            {
                const PeerPort& port = peer.stats.ports[i];
                const float px = x + (static_cast<float>(i) - static_cast<float>(count - 1) / 2.0f) * PortStep;
                // Who listens, as it told (PORTNAMES): a port it took at random still shows what it is.
                // A service that must see the command was checked there; the name is that check.
                // While it is only installed, the port number is enough, as it is for any other service.
                const auto named = std::find_if(peer.portNames.begin(), peer.portNames.end(), [&](const PeerPortName& n) { return n.port == port.port; });
                const PeerPortName* told = named != peer.portNames.end() ? &*named : nullptr;
                std::optional<ListenerOwner> listener;
                const ServiceSpec* service = services != nullptr ? services->ForPort(port.port) : nullptr;
                const bool listening = (port.flags & PortListening) != 0;
                if (service != nullptr && !service->cmdline.empty() && listening && (told == nullptr || told->service != service->id))
                {
                    service = nullptr;
                }
                if (told != nullptr)
                {
                    listener = ListenerOwner{told->process, {}};
                    if (service == nullptr && services != nullptr)
                    {
                        if (!told->service.empty())
                        {
                            service = services->ForId(told->service);
                        }
                        service = service != nullptr ? service : services->ForProcess(told->process);
                    }
                }
                // Its computer's address, as the pad's: its right-click menu is the door's.
                BuildPortPlate(px, pz, scale.padHeight, port.port, port.flags, service, dark, peer.name, out, listener ? &*listener : nullptr, target, roam);
            }
        }

        const size_t shown = std::min(peer.commands.size(), MaxIslandCommands);
        const float back = z - scale.padDepth / 2 + CommandBackInset;
        const Vec3 monolith = signals.stone * (1.0f - MonolithDarken);
        for (size_t i = 0; i < shown; ++i)
        {
            const PeerCommand& command = peer.commands[i];
            const float cx = x + (static_cast<float>(i) - static_cast<float>(shown - 1) / 2.0f) * CommandStep;
            out.blocks.push_back(Block(cx, scale.padHeight, back, MonolithWidth, MonolithHeight, MonolithDepth, monolith));
            out.blocks.push_back(Block(cx, scale.padHeight + MonolithHeight - MonolithScreenHeight - MonolithScreenInset, back + MonolithDepth / 2,
                MonolithWidth - 2 * MonolithScreenInset, MonolithScreenHeight, MonolithScreenDepth, lit ? signals.ok : signals.stone));
            const std::string title = command.name.empty() ? command.command : command.name;
            out.boxes.push_back({{cx - MonolithWidth / 2, scale.padHeight, back - MonolithDepth / 2}, {cx + MonolithWidth / 2, scale.padHeight + MonolithHeight, back + MonolithDepth / 2},
                {peer.name + " · " + Truncated(title, MaxCommandTitleChars), command.command + (lit ? "\nDouble-click to run it on " + peer.name : std::string()),
                    {cx, scale.padHeight + MonolithHeight, back}, 0, lit ? RunScheme + peer.fingerprint + "/" + command.id : target}});
        }
        // Last, to keep the pieces' order: the deck the rim shows around.
        BuildPadDeck(x, z, scale.padWidth, scale.padDepth, scale, signals, out);
    }
}
