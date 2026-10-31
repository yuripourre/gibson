#include "NavigationStack.h"

#include "ShareUri.h"

#include <algorithm>

namespace Gibson
{
    NavigationStack::NavigationStack(std::string home, PeerNamer peerName)
        : m_home{std::move(home)}
        , m_peerName{std::move(peerName)}
    {
    }

    void NavigationStack::Reset(Folder world)
    {
        m_folders.clear();
        m_folders.push_back(std::move(world));
    }

    std::vector<std::string> NavigationStack::Crumbs() const
    {
        std::vector<std::string> crumbs;
        for (const Folder& folder : m_folders)
        {
            crumbs.push_back(folder.name);
        }
        return crumbs;
    }

    std::vector<Folder> NavigationStack::StackFor(const std::string& uri, const std::string& name) const
    {
        if (IsShareUri(uri))
        {
            return PeerStackFor(uri);
        }
        std::vector<Folder> stack{World()};
        for (Folder& folder : AncestorChain(uri, name, m_home))
        {
            stack.push_back(std::move(folder));
        }
        return stack;
    }

    std::vector<Folder> NavigationStack::PeerStackFor(const std::string& uri) const
    {
        std::vector<Folder> stack{World()};
        const auto ref = ParseShareUri(uri);
        if (!ref)
        {
            return stack;
        }
        const std::string peer = m_peerName ? m_peerName(ref->fingerprint) : ref->fingerprint;
        stack.push_back({MakeShareUri(ref->fingerprint, {}), peer});
        std::string path;
        for (const std::string& segment : ShareSegments(ref->path))
        {
            path += path.empty() ? segment : "/" + segment;
            stack.push_back({MakeShareUri(ref->fingerprint, path), segment});
        }
        return stack;
    }

    std::vector<Folder> NavigationStack::UpStack() const
    {
        if (m_folders.size() > 1 && IsShareUri(Top().uri))
        {
            return {m_folders.begin(), m_folders.end() - 1};
        }
        return ParentStack(m_folders, m_home);
    }

    NavigationStack::Ascent NavigationStack::Ascend(int levels) const
    {
        levels = std::clamp(levels, 1, std::max(1, static_cast<int>(m_folders.size()) - 1));
        Ascent ascent;
        ascent.stack = levels == 1 ? UpStack() : std::vector<Folder>(m_folders.begin(), m_folders.end() - levels);
        ascent.leaving = levels == 1 ? Top().uri : m_folders[ascent.stack.size()].uri;
        return ascent;
    }
}
