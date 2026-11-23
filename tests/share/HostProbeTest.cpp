#include "HostProbe.h"

#include "Wire.h"

#include <gtest/gtest.h>

namespace Gibson
{
    TEST(HostProbe, AnAddressIsAHostAndAPort)
    {
        EXPECT_EQ(ParseHostAddress("203.0.113.7"), (HostAddress{"203.0.113.7", ListenPort}));
        EXPECT_EQ(ParseHostAddress(" gpu.example.com:41800 "), (HostAddress{"gpu.example.com", 41800}));
        EXPECT_EQ(ParseHostAddress("my_box"), (HostAddress{"my_box", ListenPort}));
    }

    TEST(HostProbe, AnythingElseIsNotOne)
    {
        for (const char* text : {"", ":41795", "host:", "host:0", "host:70000", "host:12ab", "root@host", "a b", "-flag", "[::1]:41795",
                 "host/path"})
        {
            EXPECT_FALSE(ParseHostAddress(text)) << text;
        }
    }
}
