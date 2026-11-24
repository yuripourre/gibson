#pragma once

// Data-driven security checks: JSON files Gibson loads but never compiles, one
// per CVE or exposure, so the set grows by dropping a file in a folder. The
// shape follows the standards people already use — the CVE id, a CPE 2.3 name
// with an NVD-style version range for what is affected, a CVSS score, and
// references, as an advisory (CSAF) would. The one bespoke part is a small,
// strictly non-destructive "read" of a fact (a version or a banner the device
// gives up without a login), because no standard covers safe LAN probing:
// OVAL is host-side XML, nuclei sends payloads. A check chooses WHAT to read,
// never sends a payload, so the format can add a CVE check but never an exploit.

#include "Neighbours.h"

#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <vector>

namespace Gibson
{
    // One affected product, as NVD lists it: a CPE 2.3 name and an optional
    // version range. An empty bound is open on that side.
    struct Affected
    {
        // cpe:2.3:<part>:<vendor>:<product>:<version>:...  Vendor and product are
        // matched (globs) against what the device reports; the version in the CPE
        // is usually "*", the real bound is the range below.
        std::string vendor;
        std::string product;
        std::string versionStartIncluding;
        std::string versionEndExcluding;
        // A single affected version (CPE's own version field, when not "*"/"-").
        std::string versionExact;
    };

    // How an exposure check (no CVE/version) decides from the fact it read.
    enum class CheckOp
    {
        Present,  // the fact is there at all (a port open, a service answered)
        Absent,
        Equals,
        Contains,
        Matches, // regex
    };

    struct SecurityCheck
    {
        std::string cve;   // "CVE-2023-39780", or an "exposure-adb" id for a config check
        std::string title;
        double cvssScore{};
        std::string severity; // given, or derived from the score
        std::string cvssVector;
        std::vector<std::string> references;
        std::string advice;
        // Shown when the fact cannot be read from outside (a login-gated version):
        // the check is then reported as unverified with this note.
        std::string manual;

        // The affected products (CVE-style). Empty for an exposure/config check.
        std::vector<Affected> affected;

        // Extra device hints, and the gate that the right ports are open.
        struct Match
        {
            std::vector<std::string> kind; // speaker|tv|router|phone|computer|printer
            std::vector<uint16_t> ports;   // every one must be open
        } match;

        // The fact to read, from a fixed menu; never a payload.
        struct Read
        {
            // port-open | banner | http | adb-state | web-no-login | device-field | manual
            std::string from;
            uint16_t port{};
            std::string path;    // for http
            std::string field;   // for device-field: model|software|vendor|name|address
            std::string extract; // optional regex; group 1 (else group 0) is the value kept
        } read;

        // For an exposure check (no `affected`): how the fact decides.
        struct When
        {
            CheckOp op{CheckOp::Present};
            std::string value;
        } when;
    };

    // Parses one check's JSON; nullopt when it has no id, no usable read, or a
    // `from`/op this Gibson does not know.
    std::optional<SecurityCheck> ParseSecurityCheck(const std::string& json);

    // Whether `check` could apply to `device` (CPE vendor/product, kind and the
    // required ports) — before the version is read.
    bool MatchesDevice(const SecurityCheck& check, const NetworkDevice& device, const std::vector<uint16_t>& open);

    enum class CheckStatus
    {
        Vulnerable, // affected version in range, or the exposure's condition held
        Clear,
        Unverified, // the fact could not be read (e.g. a version behind a login)
    };
    // The verdict for a CVE check from the version read (nullopt = unreadable).
    CheckStatus DecideAffected(const std::vector<Affected>& affected, const NetworkDevice& device, const std::optional<std::string>& version);
    // The verdict for an exposure check from the fact read.
    CheckStatus DecideExposure(const SecurityCheck::When& when, const std::optional<std::string>& fact);

    // a < b for mixed dotted/underscored versions ("3.0.0.4.386_51598" < "..._51948").
    bool VersionBelow(const std::string& a, const std::string& b);
    // A CPE 2.3 vendor/product matches the device's vendor/model (loose, case- and
    // punctuation-insensitive, with '*' globs), so "asus" matches "ASUSTeK...".
    bool CpeMatchesDevice(const Affected& affected, const NetworkDevice& device);

    struct CheckResult
    {
        SecurityCheck check;
        CheckStatus status{};
        std::string fact; // the version or banner read, for the report
    };

    // The seam the real sockets plug into, so the engine is tested without a network.
    struct CheckProbes
    {
        std::function<bool(uint16_t port)> portOpen;
        std::function<std::optional<std::string>(uint16_t port)> banner;
        std::function<std::optional<std::string>(uint16_t port, const std::string& path)> http;
        std::function<std::optional<std::string>()> adbState;
        std::function<std::optional<std::string>(uint16_t port)> webNoLogin;
    };
    std::optional<std::string> ReadFact(const SecurityCheck& check, const NetworkDevice& device, const CheckProbes& probes);

    // Runs every matching check against `device`; vulnerable and unverified
    // findings come back, clear ones are left out.
    std::vector<CheckResult> RunChecks(const std::vector<SecurityCheck>& checks, const NetworkDevice& device, const std::vector<uint16_t>& open,
        const CheckProbes& probes);

    // Loads every *.json check from `folders`; a later folder's id overrides an
    // earlier one, so a user's copy wins over the shipped one.
    std::vector<SecurityCheck> LoadChecks(const std::vector<std::string>& folders);
    std::vector<std::string> CheckFolders();
}
