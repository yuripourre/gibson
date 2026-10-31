#pragma once

// The one folder that is shared, and the only way into it. Every path is
// walked one name at a time from a directory fd with O_NOFOLLOW, so nothing
// outside the folder is reachable and no symbolic link is followed. Safe to
// use from several threads.

#include "Peer.h"
#include <cstdint>
#include <string>
#include <vector>

namespace Gibson
{
    // (ReceivedFolder and FromAttribute are in Peer.h, where the launcher's
    // guard also reads them.)
    constexpr const char* PartialPrefix = ".gibson-partial-";
    // What a receiver always keeps free.
    constexpr uint64_t FreeSpaceReserve = 256ull * 1024 * 1024;
    constexpr int MaxFolderDepth = 16;

    struct ShareItem
    {
        std::string name;
        bool directory{};
        uint64_t size{};
        double mtime{};
    };

    class ShareFs
    {
    public:
        ShareFs() = default;
        ~ShareFs();
        ShareFs(const ShareFs&) = delete;
        ShareFs& operator=(const ShareFs&) = delete;

        // Creates the folder when missing. False when it is not a usable folder.
        bool Open(const std::string& path);
        bool IsOpen() const { return m_root >= 0; }
        const std::string& Path() const { return m_path; }

        // Regular files and folders in `relative` (valid names only, never
        // Received at the top), at most `maxItems`.
        bool List(const std::string& relative, int maxItems, std::vector<ShareItem>& items, std::string& error) const;
        // A read-only descriptor for a regular file, and its size; -1 on failure.
        int OpenRead(const std::string& relative, uint64_t& size, std::string& error) const;

        // Receiving a file into Received/`sender`/`folder`/`name`.
        class Writer
        {
        public:
            Writer() = default;
            ~Writer();
            Writer(const Writer&) = delete;
            Writer& operator=(const Writer&) = delete;
            bool Write(const char* data, size_t length);
            // Syncs and moves it into place under a name that is not taken.
            // `finalName` is what it became.
            bool Commit(std::string& finalName);
            void Abort();

        private:
            friend class ShareFs;
            int m_folder{-1};
            int m_file{-1};
            std::string m_partial;
            std::string m_name;
            uint64_t m_expected{};
            uint64_t m_written{};
        };
        // False with `error` when the name or folder is refused or space is short.
        bool BeginReceive(const std::string& sender, const std::string& folder, const std::string& name, uint64_t size,
            const std::string& fromFingerprint, Writer& writer, std::string& error) const;
        // Makes Received/`sender`/`folder`/`name`.
        bool MakeReceivedFolder(const std::string& sender, const std::string& folder, const std::string& name, std::string& error) const;

        // Removes partial files left in Received (after a crash).
        void SweepPartials() const;
        // The sender's folder name in Received: its name made safe for a file name.
        static std::string SafeFolderName(const std::string& name, const std::string& fingerprint);

    private:
        // Descriptor of the folder at `relative` below `base`, or -1.
        int WalkFolder(int base, const std::string& relative, bool create, std::string& error) const;
        int ReceivedFolderFd(const std::string& sender, const std::string& folder, std::string& error) const;
        void SweepFolder(int folder, int depth) const;

        int m_root{-1};
        std::string m_path;
    };
}
