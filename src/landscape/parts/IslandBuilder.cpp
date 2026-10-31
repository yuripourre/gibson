#include "IslandBuilder.h"

#include "Format.h"
#include "PeerSlots.h"
#include "PeerText.h"
#include "Station.h"

#include <glib.h>

#include <algorithm>

namespace Gibson
{
    namespace
    {
        constexpr float IslandStep = 6.0f;
        constexpr float IslandGap = 9.0f;
        constexpr float DefaultRiverBack = 30.0f;
        constexpr float WallBehind = 4.0f;
        constexpr float PadWidth = 5.0f;
        constexpr float PadHeight = 0.1f;
        constexpr float PadLighten = 0.06f;
        constexpr float PieceScale = 0.8f;
        constexpr float PieceZ = -0.5f;
        constexpr float MemoryX = -1.7f;
        constexpr float DiskX = 1.3f;
        constexpr float DiskStep = 0.6f;
        constexpr size_t MaxIslandDisks = 3;
        constexpr float BlockWidth = 0.5f;
        constexpr float BlockHeight = 1.4f;
        constexpr float BlockDepth = 0.3f;
        constexpr float BlockInset = 0.12f;
        constexpr float MemoryPressureFloor = 0.15f;
        constexpr float MemoryPressureSpan = 0.85f;
        // The commands it shares stand along the back of the pad, as small monoliths.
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

    // At most `characters` characters of `text`, cut between characters.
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

    Vec3 IslandCenter(const District& district, size_t slot, float riverBack)
    {
        const float back = (riverBack != 0 ? riverBack : district.oz - DefaultRiverBack) - WallBehind - IslandGap;
        return {district.ox + (static_cast<float>(slot) - static_cast<float>(PeerSlots::MaxDoors - 1) / 2.0f) * IslandStep, 0, back - IslandPadDepth / 2};
    }

    float IslandFrontEdge(const Vec3& center)
    {
        return center.z + IslandPadDepth / 2;
    }

    // The computer itself, standing on a pad: its CPU prism, memory block
    // and disk blocks like the ones of this machine, in stone while it
    // is off or has told nothing. All of it answers to the door's address.
    void BuildIsland(const PeerView& peer, float x, float z, bool lit, const std::string& target, const std::string& detail, const Signals& signals,
        LandGeometry& out)
    {
        const bool known = lit && peer.stats.known;
        const float cpu = known ? static_cast<float>(peer.stats.cpuPercent) / PercentScale : 0.0f;
        const float memory = known ? Fraction(peer.stats.memUsed, peer.stats.memTotal) : 0.0f;
        const Vec3 padColor = lit ? Lighten(signals.stone, PadLighten) : signals.stone;
        out.blocks.push_back(Block(x, 0, z, PadWidth, PadHeight, IslandPadDepth, padColor));
        out.boxes.push_back({{x - PadWidth / 2, 0, z - IslandPadDepth / 2}, {x + PadWidth / 2, PadHeight, z + IslandPadDepth / 2}, {peer.name, detail, {x, PadHeight, z}, 0, target}});
        const float pz = z + PieceZ;

        const float top = BuildPyramid(x, PadHeight, pz, PieceScale, known ? LoadColor(signals, cpu) : signals.stone, out);
        const float half = PyramidBaseWidth * PieceScale / 2;
        const std::string cpuText = known ? "CPU " + std::to_string(peer.stats.cpuPercent) + "%" +
                (peer.stats.cores > 0 ? " of " + std::to_string(peer.stats.cores) + " cores" : std::string())
                                          : std::string("CPU");
        out.boxes.push_back({{x - half, PadHeight, pz - half}, {x + half, top, pz + half}, {peer.name + " · CPU", cpuText, {x, top, pz}, 0, target}});

        const float mx = x + MemoryX;
        BuildTank({mx, PadHeight, pz}, BlockWidth, BlockHeight, BlockDepth, BlockInset, memory, signals.stone,
            known ? Pressure(signals.trace, signals, (memory - MemoryPressureFloor) / MemoryPressureSpan) : signals.stone, out);
        out.boxes.push_back({{mx - BlockWidth / 2, PadHeight, pz - BlockDepth / 2}, {mx + BlockWidth / 2, PadHeight + BlockHeight, pz + BlockDepth / 2},
            {peer.name + " · Memory", known ? FormatSize(peer.stats.memUsed) + " of " + FormatSize(peer.stats.memTotal) : std::string("Memory"),
                {mx, PadHeight + BlockHeight, pz}, 0, target}});

        std::vector<PeerDisk> disks;
        if (known)
        {
            disks = peer.stats.disks;
            std::stable_sort(disks.begin(), disks.end(), [](const PeerDisk& a, const PeerDisk& b) {
                return Fraction(a.used, a.total) > Fraction(b.used, b.total);
            });
            disks.resize(std::min(disks.size(), MaxIslandDisks));
        }
        for (size_t i = 0; i < disks.size(); ++i)
        {
            const float dx = x + DiskX + static_cast<float>(i) * DiskStep;
            const float fill = Fraction(disks[i].used, disks[i].total);
            BuildTank({dx, PadHeight, pz}, BlockWidth, BlockHeight, BlockDepth, BlockInset, fill, signals.stone, DiskColor(signals, fill, 0.0f), out);
            out.boxes.push_back({{dx - BlockWidth / 2, PadHeight, pz - BlockDepth / 2}, {dx + BlockWidth / 2, PadHeight + BlockHeight, pz + BlockDepth / 2},
                {peer.name + " · " + disks[i].name, FormatSize(disks[i].used) + " of " + FormatSize(disks[i].total), {dx, PadHeight + BlockHeight, pz}, 0,
                    target}});
        }

        const size_t shown = std::min(peer.commands.size(), MaxIslandCommands);
        const float back = z - IslandPadDepth / 2 + CommandBackInset;
        const Vec3 monolith = signals.stone * (1.0f - MonolithDarken);
        for (size_t i = 0; i < shown; ++i)
        {
            const PeerCommand& command = peer.commands[i];
            const float cx = x + (static_cast<float>(i) - static_cast<float>(shown - 1) / 2.0f) * CommandStep;
            out.blocks.push_back(Block(cx, PadHeight, back, MonolithWidth, MonolithHeight, MonolithDepth, monolith));
            out.blocks.push_back(Block(cx, PadHeight + MonolithHeight - MonolithScreenHeight - MonolithScreenInset, back + MonolithDepth / 2,
                MonolithWidth - 2 * MonolithScreenInset, MonolithScreenHeight, MonolithScreenDepth, lit ? signals.ok : signals.stone));
            const std::string title = command.name.empty() ? command.command : command.name;
            out.boxes.push_back({{cx - MonolithWidth / 2, PadHeight, back - MonolithDepth / 2}, {cx + MonolithWidth / 2, PadHeight + MonolithHeight, back + MonolithDepth / 2},
                {peer.name + " · " + Truncated(title, MaxCommandTitleChars), command.command + (lit ? "\nDouble-click to run it on " + peer.name : std::string()),
                    {cx, PadHeight + MonolithHeight, back}, 0, lit ? RunScheme + peer.fingerprint + "/" + command.id : target}});
        }
    }
}
