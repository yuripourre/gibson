#include "SecurityChecks.h"

#include <gtest/gtest.h>

namespace Gibson
{
    namespace
    {
        NetworkDevice Dev(const std::string& vendor, const std::string& model, const std::string& software = {})
        {
            NetworkDevice d;
            d.address = "192.168.50.1";
            d.vendor = vendor;
            d.model = model;
            d.software = software;
            return d;
        }
    }

    TEST(SecurityChecks, VersionBelowHandlesAsusStyleBuilds)
    {
        EXPECT_TRUE(VersionBelow("3.0.0.4.386_51598", "3.0.0.4.386_51948"));
        EXPECT_FALSE(VersionBelow("3.0.0.4.386_51948", "3.0.0.4.386_51948"));
        EXPECT_FALSE(VersionBelow("3.0.0.4.388_34164", "3.0.0.4.386_51948"));
        EXPECT_TRUE(VersionBelow("2.2.0", "2.3.6"));
        EXPECT_FALSE(VersionBelow("2.3.9", "2.3.10") == false); // 2.3.9 < 2.3.10 numerically
        EXPECT_TRUE(VersionBelow("2.3.9", "2.3.10"));
    }

    TEST(SecurityChecks, CpeVendorAndProductMatchLoosely)
    {
        const Affected asus{"asus", "rt-ax55_firmware", "", "", ""};
        EXPECT_TRUE(CpeMatchesDevice(asus, Dev("ASUSTeK Computer Inc.", "RT-AX55")));
        EXPECT_FALSE(CpeMatchesDevice(asus, Dev("ASUSTeK Computer Inc.", "RT-AX1800S")));
        const Affected anyAsus{"asus", "*", "", "", ""};
        EXPECT_TRUE(CpeMatchesDevice(anyAsus, Dev("ASUSTeK Computer Inc.", "RT-AX1800S")));
        EXPECT_FALSE(CpeMatchesDevice(anyAsus, Dev("Sony", "KD-50X85J")));
    }

    TEST(SecurityChecks, ParsesTheStandardShape)
    {
        const auto check = ParseSecurityCheck(R"J({
            "cve": "CVE-2023-39780",
            "title": "ASUS RT-AX command injection",
            "cvss": {"score": 8.8, "vector": "CVSS:3.1/AV:N"},
            "references": ["https://nvd.nist.gov/vuln/detail/CVE-2023-39780"],
            "affected": [{"cpe": "cpe:2.3:o:asus:rt-ax55_firmware:*:*:*:*:*:*:*:*",
                          "versionEndExcluding": "3.0.0.4.386_51948"}],
            "advice": "Update firmware.",
            "read": {"from": "device-field", "field": "software", "extract": "([0-9][0-9._]+)"},
            "manual": "Check Administration -> Firmware."
        })J");
        ASSERT_TRUE(check);
        EXPECT_EQ(check->cve, "CVE-2023-39780");
        EXPECT_EQ(check->severity, "high");
        EXPECT_DOUBLE_EQ(check->cvssScore, 8.8);
        ASSERT_EQ(check->affected.size(), 1u);
        EXPECT_EQ(check->affected[0].vendor, "asus");
        EXPECT_EQ(check->affected[0].versionEndExcluding, "3.0.0.4.386_51948");
        EXPECT_EQ(check->read.from, "device-field");
        // No severity and no score is medium. A score of 9 or more is critical.
        // An explicit word wins over the score.
        const auto bare = ParseSecurityCheck(R"J({"id": "exposure-x", "read": {"from": "port-open", "port": 1}})J");
        ASSERT_TRUE(bare);
        EXPECT_EQ(bare->severity, "medium");
        const auto critical = ParseSecurityCheck(R"J({"id": "exposure-y", "cvss": {"score": 9.8}, "read": {"from": "manual"}})J");
        ASSERT_TRUE(critical);
        EXPECT_EQ(critical->severity, "critical");
        const auto named = ParseSecurityCheck(R"J({"id": "exposure-z", "severity": "low", "cvss": {"score": 9.8}, "read": {"from": "manual"}})J");
        ASSERT_TRUE(named);
        EXPECT_EQ(named->severity, "low");
        // No id at all is rejected; an unknown read is rejected.
        EXPECT_FALSE(ParseSecurityCheck(R"J({"title": "x"})J"));
        EXPECT_FALSE(ParseSecurityCheck(R"J({"cve": "x", "read": {"from": "exec-payload"}})J"));
    }

    TEST(SecurityChecks, DecidesAffectedByVersionRange)
    {
        const std::vector<Affected> affected{{"asus", "rt-ax55_firmware", "", "3.0.0.4.386_51948", ""}};
        const NetworkDevice d = Dev("ASUSTeK", "RT-AX55");
        EXPECT_EQ(DecideAffected(affected, d, "3.0.0.4.386_51598"), CheckStatus::Vulnerable);
        EXPECT_EQ(DecideAffected(affected, d, "3.0.0.4.386_51948"), CheckStatus::Clear);
        // Could not read the version: unverified, not a false all-clear.
        EXPECT_EQ(DecideAffected(affected, d, std::nullopt), CheckStatus::Unverified);
        // Different model: not vulnerable even at a low version.
        EXPECT_EQ(DecideAffected(affected, Dev("ASUSTeK", "RT-AX1800S"), "3.0.0.4.386_51598"), CheckStatus::Clear);
    }

    TEST(SecurityChecks, RunsAnExposureCheckFromTheProbes)
    {
        const auto adb = ParseSecurityCheck(R"J({
            "cve": "exposure-adb", "title": "ADB with no authorization", "severity": "high",
            "match": {"port": 5555},
            "read": {"from": "adb-state"}, "when": {"equals": "no-auth"}
        })J");
        ASSERT_TRUE(adb);
        CheckProbes probes;
        probes.portOpen = [](uint16_t) { return true; };
        probes.adbState = []() -> std::optional<std::string> { return "no-auth"; };
        const auto tv = Dev("Sony", "KD-50X85J");
        auto hits = RunChecks({*adb}, tv, {5555, 8008}, probes);
        ASSERT_EQ(hits.size(), 1u);
        EXPECT_EQ(hits[0].status, CheckStatus::Vulnerable);
        // ADB present but authorized: clear, no finding.
        probes.adbState = []() -> std::optional<std::string> { return "open"; };
        EXPECT_TRUE(RunChecks({*adb}, tv, {5555}, probes).empty());
        // Port not open: the check does not match, so it is not run.
        EXPECT_TRUE(RunChecks({*adb}, tv, {8008}, probes).empty());
    }

    TEST(SecurityChecks, AVersionBehindALoginIsReportedUnverified)
    {
        const auto check = ParseSecurityCheck(R"J({
            "cve": "CVE-0000-0001", "title": "router fw",
            "affected": [{"cpe": "cpe:2.3:o:asus:rt-ax1800s_firmware:*:*:*:*:*:*:*:*", "versionEndExcluding": "3.0.0.4.386_70000"}],
            "match": {"kind": "router"},
            "read": {"from": "manual"}, "manual": "Check the router UI."
        })J");
        ASSERT_TRUE(check);
        NetworkDevice router = Dev("ASUSTeK Computer Inc.", "RT-AX1800S");
        router.router = true;
        CheckProbes probes;
        auto hits = RunChecks({*check}, router, {80}, probes);
        ASSERT_EQ(hits.size(), 1u);
        EXPECT_EQ(hits[0].status, CheckStatus::Unverified);
        EXPECT_EQ(hits[0].check.manual, "Check the router UI.");
    }

    TEST(SecurityChecks, ConfirmsAnOpenDockerApiAndFileSharingOnAnAppliance)
    {
        const auto docker = ParseSecurityCheck(R"J({
            "id": "exposure-docker", "title": "Docker engine API open with no login", "severity": "critical",
            "match": {"port": 2375},
            "read": {"from": "http", "port": 2375, "path": "/version"},
            "when": {"contains": "ApiVersion"}
        })J");
        const auto smb = ParseSecurityCheck(R"J({
            "id": "exposure-smb-appliance", "title": "File sharing open on a TV, speaker, or phone", "severity": "high",
            "match": {"kind": ["tv", "speaker", "phone"], "port": 445},
            "read": {"from": "port-open", "port": 445},
            "when": {"present": true}
        })J");
        ASSERT_TRUE(docker);
        ASSERT_TRUE(smb);
        CheckProbes probes;
        probes.portOpen = [](uint16_t) { return true; };
        probes.http = [](uint16_t, const std::string&) -> std::optional<std::string> { return "HTTP/1.1 200 OK\r\n\r\n{\"ApiVersion\":\"1.41\"}"; };
        const NetworkDevice computer = Dev("Dell", "optiplex");
        auto hits = RunChecks({*docker}, computer, {2375}, probes);
        ASSERT_EQ(hits.size(), 1u);
        EXPECT_EQ(hits[0].status, CheckStatus::Vulnerable);
        EXPECT_EQ(hits[0].check.severity, "critical");
        // A refusal is not the open API.
        probes.http = [](uint16_t, const std::string&) -> std::optional<std::string> { return "HTTP/1.1 401 Unauthorized\r\n\r\n"; };
        EXPECT_TRUE(RunChecks({*docker}, computer, {2375}, probes).empty());
        // SMB on a TV is the check; the same port on a computer is not.
        NetworkDevice tv = Dev("Sony", "KD-50X85J");
        tv.name = "BRAVIA";
        hits = RunChecks({*smb}, tv, {445}, probes);
        ASSERT_EQ(hits.size(), 1u);
        EXPECT_EQ(hits[0].status, CheckStatus::Vulnerable);
        EXPECT_TRUE(RunChecks({*smb}, computer, {445}, probes).empty());
    }
}
