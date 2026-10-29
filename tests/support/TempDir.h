#pragma once

// A scratch directory for tests that touch files.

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
}
