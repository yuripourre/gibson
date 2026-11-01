#pragma once

// A machine made of strings, for the probes.

#include "HostFiles.h"

#include <map>
#include <set>
#include <string>

namespace Gibson::TestSupport
{
    class FakeFiles : public HostFiles
    {
    public:
        // Adds a file; the folders on its path appear in their parents' lists.
        void Add(const std::string& path, const std::string& contents) { m_files[path] = contents; }
        void AddSpace(const std::string& path, DiskSpace space) { m_spaces[path] = space; }
        void AddLink(const std::string& path, const std::string& target) { m_links[path] = target; }

        std::string Read(const std::string& path) const override
        {
            const auto found = m_files.find(path);
            return found == m_files.end() ? std::string{} : found->second;
        }

        std::string Link(const std::string& path) const override
        {
            const auto found = m_links.find(path);
            return found == m_links.end() ? std::string{} : found->second;
        }

        std::vector<std::string> List(const std::string& folder) const override
        {
            const std::string prefix = folder.ends_with('/') ? folder : folder + "/";
            std::set<std::string> names;
            for (const auto& [path, contents] : m_files)
            {
                if (path.starts_with(prefix))
                {
                    const std::string rest = path.substr(prefix.size());
                    names.insert(rest.substr(0, rest.find('/')));
                }
            }
            for (const auto& [path, target] : m_links)
            {
                (void)target;
                if (path.starts_with(prefix))
                {
                    const std::string rest = path.substr(prefix.size());
                    names.insert(rest.substr(0, rest.find('/')));
                }
            }
            return {names.begin(), names.end()};
        }

        std::optional<DiskSpace> Space(const std::string& path) const override
        {
            const auto found = m_spaces.find(path);
            return found == m_spaces.end() ? std::nullopt : std::optional<DiskSpace>{found->second};
        }

        std::string Resolve(const std::string& path) const override
        {
            const auto found = m_links.find(path);
            return found == m_links.end() ? path : found->second;
        }

        bool Exists(const std::string& path) const override { return m_files.contains(path) || m_links.contains(path); }

    private:
        std::map<std::string, std::string> m_files;
        std::map<std::string, DiskSpace> m_spaces;
        std::map<std::string, std::string> m_links;
    };
}
