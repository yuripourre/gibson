#pragma once

#include <string>
#include <vector>

namespace Gibson
{
    // The file:// uri of a path.
    std::string PathUri(const std::string& path);
    // The local paths of file:// uris; the others are left out.
    std::vector<std::string> FilePaths(const std::vector<std::string>& items);
    // The mime type a name suggests ("" when unknown).
    std::string GuessMime(const std::string& name);
}
