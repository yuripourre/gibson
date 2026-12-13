#pragma once

// The computers and generation jobs the terminal page lists. The HTTP server
// holds the JSON; the app fills these structs from its PeerView list.

#include <string>
#include <vector>

namespace Gibson
{
    struct WebPeerGpu
    {
        std::string name;
        double used{};
        double total{};
        bool shared{};
    };

    struct WebPeerDisk
    {
        std::string name;
        double used{};
        double total{};
    };

    struct WebPeerJob
    {
        std::string id;
        std::string label;
        bool running{};
        // Negative: none yet.
        double progress{-1};
        std::string message;
        double elapsed{};
        std::string worker;
        bool gpu{};
        std::vector<std::string> lines;
    };

    struct WebPeerWaiting
    {
        std::string id;
        std::string label;
        bool gpu{};
        bool core{};
    };

    struct WebPeerInfo
    {
        std::string fingerprint;
        std::string name;
        std::string state;
        bool self{};
        bool statsKnown{};
        int cpuPercent{};
        int cores{};
        double memUsed{};
        double memTotal{};
        std::vector<WebPeerGpu> gpus;
        std::vector<WebPeerDisk> disks;
        int jobsLimit{};
        int gpuSlots{};
        std::vector<WebPeerJob> jobs;
        std::vector<WebPeerWaiting> waiting;
    };

    // {"peers":[...]} for GET /api/peers.
    std::string WebPeersJson(const std::vector<WebPeerInfo>& peers);
}
