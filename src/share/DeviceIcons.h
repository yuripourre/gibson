#pragma once

// Which model a device on the network stands as, read from data/devices/*.ini
// (and the same folders as the inventory). A rule names words found in the
// device's name, the model it announces or its Google Home name, or a kind
// (phone, tv, ...) for when no word matched: an iPhone by name, and any other
// phone as the fallback. A file is data: add one and restart Gibson. Yours in
// ~/.config/gibson/devices/ replace a shipped rule with the same id.

#include "Neighbours.h"

#include <optional>
#include <string>
#include <vector>

namespace Gibson
{
    struct DeviceIconRule
    {
        std::string id;
        // Already case-folded. Any one of them, as a substring, selects the rule.
        std::vector<std::string> words;
        // "phone", "tv", "speaker", "router", "computer" or "printer". Empty
        // when the words are enough. With no words, this is the fallback for
        // that kind once every word rule has missed.
        std::string kind;
        // A model file: absolute, or relative to the data folders (icons/devices/iphone.glb).
        std::string model;
        // Radians about the vertical axis, from the ini's `yaw` in degrees.
        // 0 keeps the model's own +Z toward the viewer.
        float yaw = 0;
        bool operator==(const DeviceIconRule&) const = default;
    };

    // The manifest `text`: lines of key=value (id, words, kind, model, yaw; words are
    // comma-separated), # for a comment. Needs an id, a model, and a word or a kind.
    std::optional<DeviceIconRule> ParseDeviceIcon(const std::string& text);

    // Every rule in `folders`, earlier files first (by name), a later folder
    // replacing the same id. A relative model path is resolved to a file.
    std::vector<DeviceIconRule> LoadDeviceIcons(const std::vector<std::string>& folders);

    // The rule for `device`: the first whose word appears, else the first
    // kind-only rule for what the device looks like. Null when nothing matches.
    const DeviceIconRule* IconForDevice(const std::vector<DeviceIconRule>& rules, const NetworkDevice& device);
}
