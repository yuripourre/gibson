#pragma once

// The Wi-Fi networks in range (Show Wi-Fi Networks): NetworkManager on Linux,
// the WLAN API on Windows. Blocking, for the feed's own thread.

#include "Neighbours.h"

#include <cstddef>

namespace Gibson
{
    // Networks drawn along the river at most.
    inline constexpr size_t MaxWifiNetworks = 16;

    // What the adapters see now, strongest first (the one this computer is on
    // first of all). With `requestScan`, also asks them to look again; the
    // answer comes a few seconds later, in the next read.
    WifiScan ScanWifi(bool requestScan);
}
