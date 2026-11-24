#pragma once

// What a TV or cast device says it is, for its hover card: the pages Google
// Cast devices and Sony TVs answer anyone on the network with (the Google Home
// app reads the same), asked once an hour, read only.
//   http://<ip>:8008/setup/eureka_info      Cast: its name, Cast build, update waiting
//   http://<ip>:8008/ssdp/device-desc.xml   Cast/DIAL: maker and model
//   http://<ip>/sony/system                 Sony: getInterfaceInformation (model, API)

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

namespace Gibson
{
    struct DeviceIdentity
    {
        // What its owner called it in the Google Home app ("Family Room speaker").
        std::string label;
        // "Sony BRAVIA KD-50X85J"; empty when it said nothing.
        std::string model;
        // "Cast 3.72.446070, no update waiting · Sony API 5.7.0"; empty when it said nothing.
        std::string software;
        bool operator==(const DeviceIdentity&) const = default;
    };

    // The string value of `"key":` in `json` (the first one, at any depth); empty when there is none.
    std::string JsonStringField(std::string_view json, std::string_view key);
    // The bool value of `"key":`; nullopt when there is none.
    std::optional<bool> JsonBoolField(std::string_view json, std::string_view key);
    // The text of the first <tag> element of `xml`, entities decoded; empty when none.
    std::string XmlElement(std::string_view xml, std::string_view tag);

    // A chunked HTTP body joined; nullopt for a broken one.
    std::optional<std::string> Dechunk(std::string_view body);
    // What the three pages' bodies (any may be empty) say together.
    DeviceIdentity IdentityFrom(std::string_view castInfo, std::string_view deviceDescription, std::string_view sonyInterface);

    // The body of a plain HTTP request on the local network (HTTP/1.1, closed
    // after, chunks joined, at most 64 KiB, `timeoutSeconds`); nullopt unless it answered 200.
    std::optional<std::string> LocalHttp(uint32_t address, uint16_t port, const std::string& method, const std::string& path, const std::string& body,
        int timeoutSeconds);

    // Asks the device at `address` the three pages. Blocking: a few seconds at most.
    DeviceIdentity LookUpIdentity(uint32_t address);
}
