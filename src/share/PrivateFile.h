#pragma once

// Files only this user may read: made private from the first byte, not chmodded afterwards.

#include <string>
#include <string_view>

namespace Gibson
{
    // Writes `data` to `path` atomically (a temporary beside it, then a rename); the file is created with
    // mode 0600, so it is never readable by others, not even for a moment.
    bool WritePrivateFile(const std::string& path, std::string_view data);
    // `bytes` random bytes from the system's source for secrets, as lowercase hex; empty when it fails.
    std::string SecureRandomHex(size_t bytes);
}
