#pragma once

#include "EntryReader.h"

#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace Gibson
{
    struct Listing
    {
        std::string uri;
        std::string name;
        std::vector<Entry> entries;
        // More than maxItems were there; only the first ones are listed.
        bool truncated{};
    };

    // Lists a folder on a worker thread.
    class DirectoryLister
    {
    public:
        // `listing` is null on failure, with `error` saying why. On the main thread.
        using Listed = std::function<void(std::shared_ptr<Listing> listing, const std::string& error)>;

        explicit DirectoryLister(const EntryReader& reader)
            : m_reader{reader}
        {
        }

        // Somewhere else may list some uris (another computer's share): when
        // this returns true it took the job and will call `done` itself.
        using Remote = std::function<bool(const std::string& uri, bool showHidden, int maxItems, Listed done)>;
        void SetRemote(Remote remote) { m_remote = std::move(remote); }

        // Hidden and backup files are left out unless `showHidden`.
        void List(const std::string& uri, bool showHidden, int maxItems, Listed done);

    private:
        const EntryReader& m_reader;
        Remote m_remote;
    };
}
