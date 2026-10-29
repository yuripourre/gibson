#pragma once

// Helpers shared by the tests.

#include "FsService.h"

#include <glib.h>

#include <cstdlib>
#include <string>

namespace Gibson::TestSupport
{
    // A scratch directory, removed with everything in it afterwards.
    class TempDir
    {
    public:
        TempDir()
        {
            g_autofree char* path = g_dir_make_tmp("gibson-test-XXXXXX", nullptr);
            m_path = path;
        }
        ~TempDir()
        {
            const std::string command = "rm -rf '" + m_path + "'";
            [[maybe_unused]] const int status = std::system(command.c_str());
        }
        TempDir(const TempDir&) = delete;
        TempDir& operator=(const TempDir&) = delete;

        const std::string& Path() const { return m_path; }
        std::string operator/(const std::string& name) const { return m_path + "/" + name; }
        void MakeFolder(const std::string& name) const { g_mkdir_with_parents((m_path + "/" + name).c_str(), 0700); }
        void MakeFile(const std::string& name, const std::string& contents = {}) const
        {
            g_file_set_contents((m_path + "/" + name).c_str(), contents.c_str(), static_cast<gssize>(contents.size()), nullptr);
        }

    private:
        std::string m_path;
    };

    // An entry as a listing would give it; the name doubles as the sort key.
    inline Entry MakeEntry(const std::string& name, Kind kind = Kind::Other, double size = 0, int childCount = 0)
    {
        Entry entry;
        entry.name = name;
        entry.sortKey = name;
        entry.uri = "file:///test/" + name;
        entry.kind = kind;
        entry.size = size;
        entry.childCount = childCount;
        return entry;
    }

    // Contents of tests/fixtures/<name>.
    inline std::string Fixture(const std::string& name)
    {
        g_autofree char* path = g_build_filename(GIBSON_FIXTURES, name.c_str(), nullptr);
        g_autofree char* contents = nullptr;
        if (!g_file_get_contents(path, &contents, nullptr, nullptr))
        {
            return {};
        }
        return contents;
    }
}
