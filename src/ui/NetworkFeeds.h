#pragma once

// What is around this computer on its network, each while its option is on
// (scan-devices, scan-wifi): the devices on the local network and the Wi-Fi
// networks in range, found on threads of their own and shown in the landscape.

#include "FeedThread.h"

namespace Gibson
{
    class AppContext;

    // The devices on the local network: the neighbour table every 30 s, a
    // gentle sweep that fills it every 10 min, names and makers looked up.
    class NetworkDevicesFeed
    {
    public:
        explicit NetworkDevicesFeed(AppContext& app);
        void SetOn(bool on);

    private:
        AppContext& m_app;
        FeedThread m_thread;
    };

    // The Wi-Fi networks in range, read every 30 s, the adapters asked to
    // look again every 2 min.
    class WifiFeed
    {
    public:
        explicit WifiFeed(AppContext& app);
        void SetOn(bool on);

    private:
        AppContext& m_app;
        FeedThread m_thread;
    };
}
