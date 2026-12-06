#pragma once

// What goes over the network, as pure encode and parse functions: the
// beacon (one UDP datagram) and frames (length-prefixed, on a TLS stream).

#include "Peer.h"

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace Gibson
{
    // The UDP port beacons use, and the version they carry. The version is 2
    // since the connections moved from TLS to ssh: a Gibson of version 1 cannot
    // talk to this one, and does not show up as a door.
    constexpr uint16_t BeaconPort = 47615;
    constexpr int ProtocolVersion = 2;
    // Where ssh listens when nothing says otherwise: the only port Gibson uses
    // to reach another computer, and it is not Gibson's.
    constexpr uint16_t SshPort = 22;
    // The longest account name a beacon or a HELLO carries.
    constexpr size_t MaxAccountChars = 32;
    constexpr size_t MaxBeaconBytes = 256;
    // Frames carry commands and listings; file bodies follow a frame raw.
    constexpr size_t MaxFrameBytes = 1024 * 1024;
    // Fields in one frame. The biggest frame sent is a listing (MaxListItems times 4);
    // a megabyte of newlines would otherwise make a million strings (some 50 MB) of
    // one frame from anyone, paired or not.
    constexpr size_t MaxFrameFields = 16384;
    constexpr size_t FingerprintChars = 64;

    struct Beacon
    {
        std::string fingerprint;
        // Where this computer's ssh listens.
        uint16_t port{};
        std::string name;
        // The account Gibson runs as there, which ssh logs in as. Empty: unknown, or not a plain
        // account name; the one ssh would use is tried.
        std::string user;
        // Asks whoever hears it to answer once, directly.
        bool query{};
        // This machine is going away, for a nap (asleep) or for good.
        bool goodbye{};
        bool asleep{};
    };

    std::string EncodeBeacon(const Beacon& beacon);
    std::optional<Beacon> ParseBeacon(std::string_view data);

    // A frame is a list of text fields; the first is the verb.
    using Fields = std::vector<std::string>;
    // 4-byte big-endian length, then the fields joined by newlines. Fields
    // with a newline are not allowed (checked by the callers' name rules).
    std::string EncodeFrame(const Fields& fields);
    // The length a header announces, or nullopt when it is too big.
    std::optional<size_t> FrameLength(const unsigned char header[4]);
    Fields ParseFields(std::string_view payload);

    // STATS frames carry a peer's numbers; parsing clamps everything.
    Fields EncodeStats(const PeerStats& stats);
    // `fields` is a whole frame, verb included.
    std::optional<PeerStats> ParseStats(const Fields& fields);

    // PORTNAMES frames say who listens on a computer's ports (PeerPortName):
    // a frame of its own, which a Gibson that does not know it passes by,
    // where a STATS frame that grew would be refused whole.
    Fields EncodePortNames(const std::vector<PeerPortName>& names);
    std::optional<std::vector<PeerPortName>> ParsePortNames(const Fields& fields);

    // A WEBPORT frame says where a computer serves its browser terminals (0: it does not,
    // any more). Its own frame too, so an older Gibson passes it by.
    Fields EncodeWebPort(uint16_t port);
    std::optional<uint16_t> ParseWebPort(const Fields& fields);

    // A SHOW frame says this computer will open a picture or a video fullscreen
    // (1), or will not (0). Its own frame, so an older Gibson passes it by.
    // The bulk verb SHOW is a different connection.
    Fields EncodeShow(bool on);
    std::optional<bool> ParseShow(const Fields& fields);

    // A CPUTEMP frame says how hot a computer's CPU is (°C, whole; 0: it cannot tell).
    // Its own frame, beside STATS: an older Gibson ignores it, where a longer STATS
    // would make it drop the stats.
    constexpr int MaxCpuCelsius = 150;
    Fields EncodeCpuTemp(int celsius);
    std::optional<int> ParseCpuTemp(const Fields& fields);
    // NETLINKS <count> then <name> <ipv4 or -> <w|e|v> <0|1> for each, at most
    // MaxPeerLinks: the interfaces of the computer sending it. An older Gibson
    // ignores the frame.
    Fields EncodeNetLinks(const std::vector<PeerLink>& links);
    std::optional<std::vector<PeerLink>> ParseNetLinks(const Fields& fields);

    // A PRISMMODEL frame says which model a computer stands on its CPU prism:
    // the key of its mesh (64 lowercase hex, its SHA-256), or none for a plain
    // prism. Its own frame, so an older Gibson passes it by; fields past the
    // key are ignored, for later versions.
    Fields EncodePrismModel(const std::string& key);
    std::optional<std::string> ParsePrismModel(const Fields& fields);
    // Whether `key` is a mesh's key: 64 lowercase hex digits.
    bool ValidMeshKey(std::string_view key);

    bool ValidFingerprint(std::string_view fingerprint);
    // First chars of a fingerprint, for names that clash.
    std::string ShortFingerprint(std::string_view fingerprint);
    // Whether `name` is a plain account name: what ssh may log in as, and nothing it could read as an option.
    bool ValidSshAccount(std::string_view name);
    // Whether `text` can be handed to ssh as the place to dial: an IP address or a host name, plain
    // characters only, not longer than a name can be, and nothing that starts like an option.
    bool ValidDialAddress(std::string_view text);
    // Lowercase hex SHA-256 of `bytes`.
    std::string Sha256Hex(std::string_view bytes);
}
