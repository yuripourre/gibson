#include "HostProbe.h"

#include "Wire.h"

#include <gtest/gtest.h>

namespace Gibson
{
    TEST(HostProbe, AnAddressIsAHostAndAnSshPort)
    {
        EXPECT_EQ(ParseHostAddress("203.0.113.7"), (HostAddress{"203.0.113.7", SshPort, {}}));
        EXPECT_EQ(ParseHostAddress(" gpu.example.com:2222 "), (HostAddress{"gpu.example.com", 2222, {}}));
        EXPECT_EQ(ParseHostAddress("my_box"), (HostAddress{"my_box", SshPort, {}}));
    }

    TEST(HostProbe, AnAccountMayBeNamed)
    {
        EXPECT_EQ(ParseHostAddress("gibson@203.0.113.7"), (HostAddress{"203.0.113.7", SshPort, "gibson"}));
        EXPECT_EQ(ParseHostAddress("ana.b@vps.example.com:2222"), (HostAddress{"vps.example.com", 2222, "ana.b"}));
        for (const char* text : {"@host", "-x@host", "a b@host", "ana@"})
        {
            EXPECT_FALSE(ParseHostAddress(text)) << text;
        }
    }

    TEST(HostProbe, AnythingElseIsNotOne)
    {
        for (const char* text : {"", ":41795", "host:", "host:0", "host:70000", "host:12ab", "a b", "-flag", "[::1]:41795",
                 "host/path"})
        {
            EXPECT_FALSE(ParseHostAddress(text)) << text;
        }
    }
}
