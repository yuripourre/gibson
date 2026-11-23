#pragma once

// What every program that runs the ShareService needs before it starts it:
// the lock that makes it the one owner of this user's identity, and the
// folders it keeps its state in. The desktop (ShareHost) and gibson-headless
// both start sharing this way, so the two never share from one data folder.

#include "ShareService.h"

#include <string>

namespace Gibson
{
    // Holds the lock on <dataFolder>/share.lock while it lives: two Gibsons
    // sharing from the same data folder would fight over the certificate, the
    // peers file and the share.
    class ShareLock
    {
    public:
        ShareLock() = default;
        ~ShareLock() { Release(); }
        ShareLock(const ShareLock&) = delete;
        ShareLock& operator=(const ShareLock&) = delete;

        // Makes the folder when missing; false when another process holds the lock.
        bool Take(const std::string& dataFolder);
        void Release();
        bool Held() const { return m_fd >= 0; }

    private:
        int m_fd{-1};
    };

    // The folders of this user (identity, peers.ini, caches, updates, jobs, the
    // local socket) and the test switch, with everything gibson.conf says left
    // at its default for the caller to fill in.
    ShareSettings DefaultShareSettings();
}
