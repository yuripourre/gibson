#include "ExposureCheck.h"

#include "DeviceRisk.h"

#include <gtest/gtest.h>

#include <algorithm>

namespace Gibson
{
    TEST(ExposureCheck, AdbReplySaysWhetherItAsksForAuthorization)
    {
        EXPECT_EQ(AdbReplyState(std::string("CNXN\x00\x00\x00\x01", 8)), "no-auth");
        EXPECT_EQ(AdbReplyState(std::string("AUTH\x01\x00\x00\x00", 8)), "open");
        EXPECT_EQ(AdbReplyState("nope"), "");
        EXPECT_EQ(AdbReplyState("ab"), "");
    }

    TEST(ExposureCheck, AWebPageCountsAsOpenOnlyWithNoSignOfLogin)
    {
        // The router serves its login form at / with a 200: protected.
        EXPECT_FALSE(HttpUnprotected("HTTP/1.0 200 OK\r\n\r\n<html><form><input type=\"password\"></form></html>"));
        EXPECT_FALSE(HttpUnprotected("HTTP/1.1 200 OK\r\n\r\n<script>window.location='/Main_Login.asp'</script>"));
        // An admin page with no login is exposed.
        EXPECT_TRUE(HttpUnprotected("HTTP/1.1 200 OK\r\nServer: x\r\n\r\n<html><body>Camera settings</body></html>"));
        // Asked to log in, or sent to a login page: protected.
        EXPECT_FALSE(HttpUnprotected("HTTP/1.1 401 Unauthorized\r\nWWW-Authenticate: Basic\r\n\r\n"));
        EXPECT_FALSE(HttpUnprotected("HTTP/1.1 302 Found\r\nLocation: /login\r\n\r\n"));
        // A redirect somewhere that is not a login still counts as open.
        EXPECT_TRUE(HttpUnprotected("HTTP/1.1 302 Found\r\nLocation: /home\r\n\r\n"));
        EXPECT_FALSE(HttpUnprotected("HTTP/1.1 404 Not Found\r\n\r\n"));
        EXPECT_FALSE(HttpUnprotected("garbage"));
    }

    TEST(DeviceRisk, AnExposureIsRedEvenWithNoRiskyPort)
    {
        // A TV with ADB open and no authorization, nothing else wrong.
        const std::vector<uint16_t> open{5555, 8008};
        const std::vector<Exposure> exposures{{"adb-no-auth", 5555, "ADB accepts connections and asks for no authorization"}};
        const DeviceAssessment assessment = AssessDevice(DeviceKind::Tv, open, exposures);
        EXPECT_TRUE(assessment.red);
        EXPECT_NE(assessment.warning.find("ADB"), std::string::npos);
        // The exposure stands in for its port: no separate bare "5555" finding.
        const int forAdb = std::count_if(assessment.findings.begin(), assessment.findings.end(), [](const PortFinding& f) { return f.port == 5555; });
        EXPECT_EQ(forAdb, 1);
        EXPECT_EQ(assessment.findings[0].verdict, PortVerdict::RedFlag);
        // With no exposures and only expected ports, nothing is red.
        EXPECT_FALSE(AssessDevice(DeviceKind::Tv, {8008, 8009}, {}).red);
    }
}
