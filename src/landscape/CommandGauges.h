#pragma once

#include "Circuits.h"
#include "CommandRunner.h"
#include "LandParts.h"

#include <cstdint>
#include <string>
#include <vector>

namespace Gibson
{
    // Where a command object stands, for its gauges and status line.
    struct CommandMark
    {
        std::string id;
        float x, z;
    };

    // A command object as the landscape shows it.
    struct LandCommand
    {
        CommandMark mark;
        CommandState state;
        // Gauge heights, quantized.
        float memory{}, cpu{};
        // When (on the landscape's clock) it last stopped, for the exit flash.
        float stoppedAt{-1e9f};
        int connections{};
    };

    // Seconds the exit flash lasts.
    constexpr float FlashSeconds = 3;

    // Run at least once and not finished (never-run commands have no unit).
    bool Live(const CommandState& state);
    // The memory gauge's height for `bytes`: logarithmic, 0 for nothing.
    float MemoryHeight(double bytes);

    // The line under a command: "running 3m · 1.2 GB · 45% CPU", "done",
    // "failed (2)"... Finished states say how, not when: the hover card has
    // the time, and a ticking "ago" would redraw every second. `nowUs` is
    // wall-clock microseconds, like the state's times.
    std::string CommandStatusText(const CommandState& state, int connections, int64_t nowUs);

    // Memory on the right, CPU on the left, a heartbeat plate while running
    // (`now` on the landscape's clock), a flash when it stops, the status
    // line, and traces to the hosts it talks to.
    void BuildCommandGauges(const District& district, const std::vector<LandCommand>& commands, const std::vector<Remote>& remotes,
        double memTotal, float now, int64_t nowUs, bool dark, LandGeometry& out,
        const std::map<std::string, Vec3>& peerAnchors = {});

    // A command whose connections grew sends a pulse to its first host;
    // records each command's connection count.
    void SpawnCommandPulses(std::vector<Pulse>& pulses, std::vector<LandCommand>& commands, const District& district,
        const std::vector<Remote>& remotes, float now, bool dark, const std::map<std::string, Vec3>& peerAnchors = {});
}
