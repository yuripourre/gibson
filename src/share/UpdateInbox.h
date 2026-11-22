#pragma once

// Where a new version of Gibson from a paired computer lands: one archive of
// the source, kept in a private folder until its owner says to build it. The
// inbox only stores; nothing in it is run here.

#include <atomic>
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <string_view>

namespace Gibson
{
    // The biggest archive taken in (the source tree is a few megabytes).
    constexpr uint64_t MaxUpdateBytes = 256ull * 1024 * 1024;
    // Each arrival gets a name of its own, "incoming-<random>.tar.gz", and the one a
    // prompt asks about is the one built: a later arrival never takes its place,
    // and it removes the earlier ones, so an old prompt then has nothing to build.
    constexpr const char* UpdateArchivePrefix = "incoming-";
    constexpr const char* UpdateArchiveSuffix = ".tar.gz";

    enum class UpdatePolicy
    {
        // The user is asked each time (the default).
        Ask,
        // Paired computers update this one without asking.
        Auto,
        // Updates from other computers are refused.
        Off,
    };

    std::optional<UpdatePolicy> ParseUpdatePolicy(std::string_view text);

    struct UpdateSettings
    {
        UpdatePolicy policy{UpdatePolicy::Ask};
        // A private folder that holds the archive.
        std::string folder;
    };

    class UpdateInbox;

    // One archive on its way in. Dropping it without Commit() throws it away.
    class UpdateReceiving
    {
    public:
        ~UpdateReceiving();
        UpdateReceiving(const UpdateReceiving&) = delete;
        UpdateReceiving& operator=(const UpdateReceiving&) = delete;

        bool Write(const char* data, size_t length);
        // Puts the archive in place, true when the whole size arrived.
        bool Commit();
        // Where it is once committed.
        const std::string& Path() const { return m_finished; }

    private:
        friend class UpdateInbox;
        UpdateReceiving(UpdateInbox& inbox, int fd, uint64_t size, std::string partial, std::string finished);

        UpdateInbox& m_inbox;
        int m_fd;
        uint64_t m_left;
        std::string m_partial;
        std::string m_finished;
        bool m_done{false};
    };

    class UpdateInbox
    {
    public:
        // `arrived(peer fingerprint, archive path)` runs on the worker that received it.
        using Arrived = std::function<void(const std::string& peer, const std::string& archive)>;

        UpdateInbox(UpdateSettings settings, Arrived arrived)
            : m_settings{std::move(settings)}
            , m_arrived{std::move(arrived)}
        {
        }

        UpdatePolicy Policy() const { return m_settings.policy; }
        // Room for one archive of `size` bytes: null (and `error`) when updates
        // are off, the size is out of range or another one is arriving.
        std::unique_ptr<UpdateReceiving> Begin(uint64_t size, std::string& error);
        // Tells the owner that the archive from `peer` is in place at `archive`.
        void Announce(const std::string& peer, const std::string& archive) const;

    private:
        friend class UpdateReceiving;

        UpdateSettings m_settings;
        Arrived m_arrived;
        std::atomic<bool> m_busy{false};
    };
}
