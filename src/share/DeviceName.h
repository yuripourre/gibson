#pragma once

#include <string>

namespace Gibson
{
    // The name this machine goes by: the device name from Settings (its
    // pretty host name), or the user's name (the host name when it has none).
    std::string DeviceName();

    // `name` without a trailing " on <host>" (older Gibsons named themselves
    // "Ana on fedora"): only when what follows is one word, so a name such as
    // "Studio on the roof" stays as it is.
    std::string WithoutHost(const std::string& name);
}
