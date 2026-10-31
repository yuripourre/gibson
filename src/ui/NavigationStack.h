#pragma once

#include "Navigation.h"

#include <functional>
#include <string>
#include <vector>

namespace Gibson
{
    // The folders we are in: the world at the bottom, then each room opened
    // from it. Knows how to build and climb stacks, and nothing of how a room
    // is shown (so it is easy to test).
    class NavigationStack
    {
    public:
        // Names another computer's door from its fingerprint.
        using PeerNamer = std::function<std::string(const std::string& fingerprint)>;

        NavigationStack(std::string home, PeerNamer peerName = {});

        // Starts over with just the world.
        void Reset(Folder world);
        void Set(std::vector<Folder> folders) { m_folders = std::move(folders); }
        const std::vector<Folder>& Folders() const { return m_folders; }
        const Folder& Top() const { return m_folders.back(); }
        const Folder& World() const { return m_folders.front(); }
        bool InWorld() const { return m_folders.size() == 1; }
        std::vector<std::string> Crumbs() const;

        // The world followed by the folders from Home (or the root) down to `uri`.
        std::vector<Folder> StackFor(const std::string& uri, const std::string& name = {}) const;
        // The same for a place on another computer (a gibson:// uri).
        std::vector<Folder> PeerStackFor(const std::string& uri) const;
        // Where going up one level leads.
        std::vector<Folder> UpStack() const;

        // Going up `levels` (at least one, at most to the world's neighbour).
        struct Ascent
        {
            std::vector<Folder> stack;
            // The folder being left, to be selected on arrival.
            std::string leaving;
        };
        Ascent Ascend(int levels) const;

    private:
        std::string m_home;
        PeerNamer m_peerName;
        std::vector<Folder> m_folders;
    };
}
