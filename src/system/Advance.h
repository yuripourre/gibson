#pragma once

// Turning two samples into a snapshot: rates over the time between them,
// levels from the later one. Each concern has its own step, so a new signal
// adds a step rather than growing one function.

#include "Sample.h"

#include <vector>

namespace Gibson
{
    // Seconds between the samples, at least 50 ms so rates never blow up.
    double SecondsBetween(const SystemSample& previous, const SystemSample& current);

    // Memory and swap in use, memory pressure, and processes killed for memory.
    void AdvanceMemory(const SystemSample& previous, const SystemSample& current, SystemSnapshot& snapshot);
    // Load overall and per core, CPU pressure, the package's heat and throttling.
    void AdvanceCpu(const SystemSample& previous, const SystemSample& current, SystemSnapshot& snapshot);
    // Traffic, TCP events and retransmissions, sockets, listening ports, links.
    void AdvanceNetwork(const SystemSample& previous, const SystemSample& current, double seconds, SystemSnapshot& snapshot);
    // Each disk's size, use and I/O rate, and I/O pressure.
    void AdvanceDisks(const SystemSample& previous, const SystemSample& current, double seconds, SystemSnapshot& snapshot);
    // Units become apps by AppName, those with the same name added up.
    void AdvanceApps(const SystemSample& previous, const SystemSample& current, double seconds, SystemSnapshot& snapshot);
    void AdvanceContainers(const SystemSample& previous, const SystemSample& current, double seconds, SystemSnapshot& snapshot);
    // System services from the later sample (no rate to compute).
    void AdvanceServices(const SystemSample& previous, const SystemSample& current, SystemSnapshot& snapshot);
    // Dedicated GPU VRAM from the later sample.
    void AdvanceVideo(const SystemSample& previous, const SystemSample& current, SystemSnapshot& snapshot);

    // What a step reads: two samples and the time between them.
    struct AdvanceInput
    {
        const SystemSample& previous;
        const SystemSample& current;
        double seconds;
    };

    // One concern's step. To follow a new signal, add a step to the list
    // (the snapshot starts empty and each step fills in its part).
    using AdvanceStep = void (*)(const AdvanceInput& input, SystemSnapshot& snapshot);

    // Memory, CPU, network, disks, apps, containers and services, in that order.
    const std::vector<AdvanceStep>& BuiltinAdvanceSteps();

    // Runs each step in order.
    SystemSnapshot Advance(const SystemSample& previous, const SystemSample& current, const std::vector<AdvanceStep>& steps = BuiltinAdvanceSteps());
}
