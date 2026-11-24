#pragma once

// Which TCP ports of a device answer (Check This Device): a connect to each,
// closed at once, a few at a time. Blocking, for a thread of its own.

#include <cstdint>
#include <functional>
#include <vector>

namespace Gibson
{
    // The ports of `ports` that accept a connection at `address` within
    // `timeoutMs`, in order; stops early once `stop` says so.
    std::vector<uint16_t> OpenTcpPorts(uint32_t address, const std::vector<uint16_t>& ports, int timeoutMs, const std::function<bool()>& stop);
}
