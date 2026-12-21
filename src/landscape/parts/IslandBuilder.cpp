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
        constexpr size_t MaxIslandPorts = IslandMaxPorts;
        constexpr float PortStep = 0.55f;
        // The plates stand on the pad's front edge, in front of the workers.
        constexpr float PortEdgeInset = 0.14f;
        // The row keeps this far left of where the screen's panel starts.
        constexpr float ScreenClear = 0.15f;
        constexpr float PlugInset = 0.45f;
        constexpr float PlugWidth = 0.22f;
        constexpr float PlugHeight = 0.12f;
        constexpr float PlugDepth = 0.1f;
        // "CPU 34%  ·  62 °C" on the pad's floor in front of the prism, as on this computer's own pad.
        // Its network interfaces: a column of little lamp posts along the pad's
        // right side, past the disks, from the back toward the front.
        constexpr float LinkSideInset = 0.25f;
        constexpr float LinkBackInset = 0.45f;
        constexpr float LinkStep = 0.45f;
        constexpr float LinkPostWidth = 0.05f;
        constexpr float LinkPostHeight = 0.32f;
        constexpr float LinkLamp = 0.13f;
        constexpr float LinkAntenna = 0.18f;
        constexpr float LinkLabelHeight = 0.11f;
        constexpr float LinkLabelLift = 0.12f;
        // The name, upright behind the pad's back edge and above everything standing on the pad.
        constexpr float BannerGap = 0.45f;
        constexpr float BannerLift = 1.9f;
        constexpr float BannerHeight = 0.45f;
        // The CPU temperature tank stands in the tank row, between the memory tank and the disks.
        constexpr float ThermoDanger = 0.9f;
        constexpr float ThermoCap = 0.08f;
        constexpr float CpuLabelZ = 0.75f;
        constexpr float CpuLabelHeight = 0.24f;
        // A screen beside the door, on the front of the pad, facing this computer.
        constexpr float ScreenWidth = 1.15f;
        constexpr float ScreenHeight = 0.72f;
        constexpr float ScreenBezel = 0.06f;
        constexpr float ScreenDepth = 0.08f;
        constexpr float ScreenPanelDepth = 0.02f;
        // The panel stands proud of the bezel. Flush with it, the rounded fronts occupy the same depth.
        constexpr float ScreenPanelGap = 0.01f;
        constexpr float ScreenSide = 1.85f;
        constexpr float ScreenRimInset = 0.12f;
        constexpr float ScreenLabelGap = 0.28f;
        constexpr float ScreenLabelHeight = 0.14f;
        constexpr float ScreenPanelRed = 0.04f;
        constexpr float ScreenPanelGreen = 0.05f;
        constexpr float ScreenPanelBlue = 0.07f;
        constexpr float ScreenWelcomeGlow = 0.35f;
        constexpr float ScreenWelcomeLight = 0.8f;
        // A drag that will not be taken still lights the panel, dimmer than one that will.
        constexpr float ScreenDragLight = 0.25f;
        // The still sits just in front of the panel, so the two faces do not share a depth.
        constexpr float ScreenPreviewGap = 0.02f;

        void BuildShowScreen(const PeerView& peer, float x, float z, const StationScale& scale, const Signals& signals, bool dark, const ShowDrag& dragging,
            const std::string& preview, LandGeometry& out)
        {
            const float front = z + scale.padDepth / 2;
            const float sx = x + ScreenSide;
            const float sz = front - ScreenDepth / 2 - ScreenRimInset;
            const float base = scale.padHeight;
            const bool welcome = dragging.over && dragging.welcome;
            const Vec3 panelColor = welcome ? Lighten(signals.ok, ScreenWelcomeGlow)
                : dragging.over ? signals.stone
                                : Vec3{ScreenPanelRed, ScreenPanelGreen, ScreenPanelBlue};
            out.blocks.push_back(Block(sx, base, sz, ScreenWidth, ScreenHeight, ScreenDepth, signals.stone));
            const float face = sz + ScreenDepth / 2;
            const float panelZ = face + ScreenPanelGap + ScreenPanelDepth / 2;
            const float panelHeight = ScreenHeight - 2 * ScreenBezel;
            BlockInstance panel = Block(sx, base + ScreenBezel, panelZ, ScreenWidth - 2 * ScreenBezel, panelHeight, ScreenPanelDepth, panelColor);
            const float glow = welcome ? ScreenWelcomeLight : dragging.over ? ScreenDragLight : 0;
            out.blocks.push_back(Lit(panel, glow));
            if (!preview.empty())
            {
                const float panelWidth = ScreenWidth - 2 * ScreenBezel;
                LandIcon still;
                still.appId = std::string("show:") + peer.fingerprint;
                still.x = sx;
                still.y = base + ScreenBezel + panelHeight / 2;
                still.z = panelZ + ScreenPanelDepth / 2 + ScreenPreviewGap;
                still.file = preview;
                still.flat = true;
                still.axisU = {1, 0, 0};
                still.axisV = {0, 1, 0};
                still.fitWidth = panelWidth;
                still.fitHeight = panelHeight;
                out.icons.push_back(std::move(still));
            }
            const std::string words = dragging.over && !dragging.hint.empty() ? dragging.hint : std::string("Show");
            const Vec3 text = welcome ? TextColorsFor(dark).ok : PaletteFor(dark).subtext;
            out.labels.push_back({words, sx, front + ScreenLabelGap, ScreenLabelHeight, text, 1});
            const std::string detail = dragging.over && !dragging.hint.empty() ? dragging.hint
                                                                                : std::string("Drop an image or a video to show it here\nDouble-click to watch it here\nRight-click to open a file, or for the controls");
            const float top = base + ScreenHeight;
            out.boxes.push_back({{sx - ScreenWidth / 2, base, sz - ScreenDepth / 2}, {sx + ScreenWidth / 2, top, panelZ + ScreenPanelDepth / 2},
                {peer.name, detail, {sx, top, sz}, 0, std::string(ShowScheme) + peer.fingerprint}});
        }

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

    Vec3 IslandPortPlace(const Vec3& center, size_t index, size_t count, bool hasScreen)
    {
        const StationScale scale = IslandScale();
        float middle = center.x;
        if (hasScreen && count > 0)
        {
            // The row's right end stays left of the screen.
            const float rightEnd = center.x + static_cast<float>(count - 1) / 2.0f * PortStep;
            const float limit = center.x + ScreenSide - ScreenWidth / 2 - ScreenClear;
            middle -= std::max(0.0f, rightEnd - limit);
        }
        return {middle + (static_cast<float>(index) - static_cast<float>(count - 1) / 2.0f) * PortStep, 0, center.z + scale.padDepth / 2 - PortEdgeInset};
    }

    Vec3 IslandPlugPlace(const Vec3& center)
    {
        const StationScale scale = IslandScale();
        return {center.x - scale.padWidth / 2 + PlugInset, 0, center.z + scale.padDepth / 2 - PortEdgeInset};
    }

    float IslandFrontEdge(const Vec3& center)
    {
        return StationFrontEdge(center, IslandScale().padDepth);
    }

    Vec3 IslandLinkPlace(float x, float z, const StationScale& scale, size_t index)
    {
        return {x + scale.padWidth / 2 - LinkSideInset, 0, z - scale.padDepth / 2 + LinkBackInset + static_cast<float>(index) * LinkStep};
    }

    void BuildIsland(const PeerView& peer, float x, float z, bool lit, const std::string& target, const std::string& detail, const Signals& signals,
        bool dark, const ServiceCatalog* services, LandGeometry& out, const ModelRoam& roam, const std::shared_ptr<const ModelMesh>& prismModel,
        bool links, const ShowDrag& dragging, const std::string& preview)
    {
        const bool known = lit && peer.stats.known;
        const StationScale scale = IslandScale();
        const float cpu = known ? static_cast<float>(peer.stats.cpuPercent) / PercentScale : 0.0f;
        // Hot glows like this computer's prism does: by its temperature when it tells one, else by its load.
        const bool hot = known && peer.celsius > 0;
        // The pyramid shows load; the temperature has a column of its own.
        const float glow = cpu;
        const std::string heat = hot ? std::to_string(peer.celsius) + " °C" : std::string();
        const float memory = known ? Fraction(peer.stats.memUsed, peer.stats.memTotal) : 0.0f;
        // A pad being updated glows amber, so it is seen from afar that something is being installed there.
        const PadRim pad = lit && PeerUpdating(peer) ? PadRim{Lerp(signals.stone, signals.warn, 0.4f + 0.6f * UpdatePulse(roam.now)), UpdatePulse(roam.now)} : PadRimFor(signals, lit);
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
        // The name: bright, upright and big, behind the pad.
        LandLabel banner{ShortLabel(peer.name), x, z - scale.padDepth / 2 - BannerGap, BannerHeight, PaletteFor(dark).text, lit ? 1.0f : 0.6f};
        banner.upright = true;
        banner.y = scale.padHeight + BannerLift;
        out.labels.push_back(banner);
        // The CPU temperature: a column that fills and warms with it; empty grey while none is told.
        {
            const float heatFill = hot ? HeatOf(peer.celsius) : 0.0f;
            const Vec3 at{x + (scale.memoryX + scale.diskX) / 2, scale.padHeight, z + scale.tankZ};
            const float ThermoWidth = scale.tankWidth / 3, ThermoHeight = scale.tankHeight, ThermoDepth = scale.tankDepth;
            BuildTank(at, ThermoWidth, ThermoHeight, ThermoDepth, scale.tankInset / 3, heatFill, signals.stone, hot ? LoadColor(signals, heatFill) : signals.stone, out);
            if (hot && heatFill >= ThermoDanger)
            {
                const float pulse = UpdatePulse(roam.now);
                out.blocks.push_back(Lit(Block(at.x, at.y + ThermoHeight, at.z, ThermoWidth, ThermoCap, ThermoDepth, LoadColor(signals, 1.0f)), pulse));
            }
            out.boxes.push_back({{at.x - ThermoWidth / 2, at.y, at.z - ThermoDepth / 2}, {at.x + ThermoWidth / 2, at.y + ThermoHeight, at.z + ThermoDepth / 2},
                {peer.name + " · CPU temperature", hot ? heat : "No temperature from " + peer.name, {at.x, at.y + ThermoHeight, at.z}, 0, target}});
        }
        const size_t gpus = known ? std::min(peer.stats.gpus.size(), MaxIslandGpus) : 0;
        const std::vector<VideoMemory> shownGpus(peer.stats.gpus.begin(), peer.stats.gpus.begin() + static_cast<std::ptrdiff_t>(gpus));
        for (size_t i = 0; i < gpus; ++i)
        {
            const VideoMemory& gpu = peer.stats.gpus[i];
            const float vfill = Fraction(gpu.used, gpu.total);
            const std::string vdetail = VideoDetail(gpu);
            std::vector<LandBox> videoBoxes;
            BuildStationVideo(x, z, scale, lit, vfill, signals, out, &videoBoxes, peer.name, target, vdetail, i, VideoTitle(shownGpus, i));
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
            for (size_t i = 0; i < count; ++i)
            {
                const PeerPort& port = peer.stats.ports[i];
                const Vec3 place = IslandPortPlace({x, 0, z}, i, count, lit && peer.show);
                const float px = place.x;
                const float pz = place.z;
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

        if (lit)
        {
            // Where the connections that use no plate here end.
            const Vec3 plug = IslandPlugPlace({x, 0, z});
            out.blocks.push_back(Block(plug.x, scale.padHeight, plug.z, PlugWidth, PlugHeight, PlugDepth, signals.stone));
            out.boxes.push_back({{plug.x - PlugWidth / 2, scale.padHeight, plug.z - PlugDepth / 2}, {plug.x + PlugWidth / 2, scale.padHeight + PlugHeight, plug.z + PlugDepth / 2},
                {peer.name + " · Other connections", "Connections to a port that has no plate here end at this plug", {plug.x, scale.padHeight + PlugHeight, plug.z}, 0, target}});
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
        // Its network interfaces, as it told (NETLINKS); not in low power mode.
        if (known && links)
        {
            const size_t count = std::min(peer.links.size(), MaxPeerLinks);
            for (size_t i = 0; i < count; ++i)
            {
                const PeerLink& link = peer.links[i];
                const Vec3 at = IslandLinkPlace(x, z, scale, i);
                const Vec3 lamp = !lit || !link.up ? signals.stone : link.kind == 'v' ? signals.up : signals.ok;
                const float base = scale.padHeight;
                out.blocks.push_back(Block(at.x, base, at.z, LinkPostWidth, LinkPostHeight, LinkPostWidth, signals.stone));
                out.blocks.push_back(Lit(Block(at.x, base + LinkPostHeight, at.z, LinkLamp, LinkLamp, LinkLamp, lamp), lit && link.up ? 0.9f : 0));
                float top = base + LinkPostHeight + LinkLamp;
                if (link.kind == 'w')
                {
                    // A Wi-Fi card has an antenna.
                    out.blocks.push_back(Block(at.x + LinkLamp / 3, top, at.z, LinkPostWidth / 2, LinkAntenna, LinkPostWidth / 2, signals.stone));
                    top += LinkAntenna;
                }
                LandLabel name{link.name, at.x, at.z, LinkLabelHeight, PaletteFor(dark).subtext, lit ? 1.0f : 0.6f};
                name.upright = true;
                name.y = top + LinkLabelLift;
                out.labels.push_back(name);
                const std::string kind = link.kind == 'w' ? "Wi-Fi" : link.kind == 'v' ? "VPN" : "Wired";
                out.boxes.push_back({{at.x - LinkLamp, base, at.z - LinkLamp}, {at.x + LinkLamp, top, at.z + LinkLamp},
                    {peer.name + " · " + link.name,
                        kind + " · " + (link.up ? "up" : "down") + (link.address.empty() ? std::string() : "\n" + link.address),
                        {at.x, top, at.z}, 0, target}});
            }
        }
        if (lit && peer.show)
        {
            BuildShowScreen(peer, x, z, scale, signals, dark, dragging, preview, out);
        }
        // Last, to keep the pieces' order: the deck the rim shows around.
        BuildPadDeck(x, z, scale.padWidth, scale.padDepth, scale, signals, out);
    }
}
