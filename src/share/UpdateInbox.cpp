#include "UpdateInbox.h"

#include <glib/gstdio.h>

#include <fcntl.h>
#include <unistd.h>
#ifdef _WIN32
#include "WinPort.h"
#endif

namespace Gibson
{
    namespace
    {
        constexpr int FolderMode = 0700;
        constexpr int FileMode = 0600;
        constexpr const char* PartialSuffix = ".partial";
    }

    std::optional<UpdatePolicy> ParseUpdatePolicy(std::string_view text)
    {
        if (text == "ask")
        {
            return UpdatePolicy::Ask;
        }
        if (text == "auto")
        {
            return UpdatePolicy::Auto;
        }
        if (text == "off")
        {
            return UpdatePolicy::Off;
        }
        return std::nullopt;
    }

    UpdateReceiving::UpdateReceiving(UpdateInbox& inbox, int fd, uint64_t size, std::string partial, std::string finished)
        : m_inbox{inbox}
        , m_fd{fd}
        , m_left{size}
        , m_partial{std::move(partial)}
        , m_finished{std::move(finished)}
    {
    }

    UpdateReceiving::~UpdateReceiving()
    {
        if (m_fd >= 0)
        {
            close(m_fd);
        }
        if (!m_done)
        {
            unlink(m_partial.c_str());
        }
        m_inbox.m_busy = false;
    }

    bool UpdateReceiving::Write(const char* data, size_t length)
    {
        if (m_fd < 0 || length > m_left)
        {
            return false;
        }
        while (length > 0)
        {
            const ssize_t put = write(m_fd, data, length);
            if (put <= 0)
            {
                return false;
            }
            data += put;
            length -= static_cast<size_t>(put);
            m_left -= static_cast<uint64_t>(put);
        }
        return true;
    }

    bool UpdateReceiving::Commit()
    {
        if (m_fd < 0 || m_left != 0)
        {
            return false;
        }
        const int fd = m_fd;
        m_fd = -1;
#ifdef _WIN32
        const bool synced = g_fsync(fd) == 0;
#else
        const bool synced = fsync(fd) == 0;
#endif
        close(fd);
        if (!synced || rename(m_partial.c_str(), m_finished.c_str()) != 0)
        {
            return false;
        }
        m_done = true;
        return true;
    }

    std::unique_ptr<UpdateReceiving> UpdateInbox::Begin(uint64_t size, std::string& error)
    {
        if (m_settings.policy == UpdatePolicy::Off)
        {
            error = "updates are off on that computer";
            return nullptr;
        }
        if (size == 0 || size > MaxUpdateBytes)
        {
            error = "the update is too big";
            return nullptr;
        }
        bool expected = false;
        if (!m_busy.compare_exchange_strong(expected, true))
        {
            error = "another update is arriving";
            return nullptr;
        }
        const std::string finished = ArchivePath();
        const std::string partial = finished + PartialSuffix;
        int fd = -1;
        if (g_mkdir_with_parents(m_settings.folder.c_str(), FolderMode) == 0)
        {
            fd = open(partial.c_str(), O_WRONLY | O_CREAT | O_TRUNC | O_NOFOLLOW | O_CLOEXEC, FileMode);
        }
        if (fd < 0)
        {
            m_busy = false;
            error = "cannot store the update";
            return nullptr;
        }
        return std::unique_ptr<UpdateReceiving>(new UpdateReceiving(*this, fd, size, partial, finished));
    }

    std::string UpdateInbox::ArchivePath() const
    {
        return m_settings.folder + "/" + UpdateArchiveName;
    }

    void UpdateInbox::Announce(const std::string& peer) const
    {
        if (m_arrived)
        {
            m_arrived(peer, ArchivePath());
        }
    }
}
