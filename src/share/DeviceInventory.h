#pragma once

// Your own notes on the devices on the network, as JSON files Gibson loads but
// never compiles: name a device by its MAC or address and give it a label,
// vendor, model or kind. Gibson lays these over what it discovers, so a device
// that does not announce its model still gets one — which is what lets the
// version-based security checks match it. Your files live in
// ~/.config/gibson/devices/ (or ~/.local/share/gibson/devices/). The icon a
// kind of device stands as is a separate ini file in the same folders
// (DeviceIcons).

#include "Neighbours.h"

#include <optional>
#include <string>
#include <vector>

namespace Gibson
{
    struct InventoryEntry
    {
        // Matched against a device by MAC first (case-insensitive), else address.
        std::string mac;
        std::string address;
        // What to set on the matched device; an empty field leaves what was found.
        std::string name;
        std::string vendor;
        std::string model;
        std::string notes;
        bool operator==(const InventoryEntry&) const = default;
    };

    // Parses one inventory file; nullopt when it names no mac or address.
    std::optional<InventoryEntry> ParseInventoryEntry(const std::string& json);

    // Lays the matching entry (if any) over `device`: a field the entry sets
    // replaces what was discovered, and `notes` is appended to the vendor line
    // for the hover card. Returns whether anything changed.
    bool ApplyInventory(const std::vector<InventoryEntry>& entries, NetworkDevice& device);

    std::vector<InventoryEntry> LoadInventory(const std::vector<std::string>& folders);
    std::vector<std::string> InventoryFolders();
}
