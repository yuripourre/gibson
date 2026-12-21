#include "WebSignIn.h"

#include <gtest/gtest.h>

namespace Gibson
{
    TEST(WebSignIn, PutsAnotherHostInTheLink)
{
    EXPECT_EQ(Gibson::WithWebHost("https://192.168.50.250:47616/#k3y", "100.64.0.1"), "https://100.64.0.1:47616/#k3y");
    EXPECT_EQ(Gibson::WithWebHost("https://[fd00::2]:47616/#k3y", "100.64.0.1"), "https://100.64.0.1:47616/#k3y");
    EXPECT_EQ(Gibson::WithWebHost("https://192.168.50.250:47616/#k3y", "fd7a::1"), "https://[fd7a::1]:47616/#k3y");
    EXPECT_FALSE(Gibson::WithWebHost("http://192.168.50.250:47616/#k3y", "100.64.0.1"));
    EXPECT_FALSE(Gibson::WithWebHost("https://192.168.50.250:47616/#k3y", ""));
}

TEST(WebSignIn, WhatTheDesktopWritesIsReadBack)
    {
        const WebSignIn signIn{"https://192.168.50.250:47616 (also https://10.0.0.4:47616)", "1160-1917", "3B:29:E1", "https://192.168.50.250:47616/#k3y"};
        const std::string text = WebSignInText(signIn);
        EXPECT_EQ(text, "https://192.168.50.250:47616 (also https://10.0.0.4:47616)\nPIN 1160-1917\nCertificate SHA-256 3B:29:E1\n"
                        "Sign-in https://192.168.50.250:47616/#k3y\n");
        EXPECT_EQ(ParseWebSignIn(text), signIn);
        // An older Gibson wrote no link: there is no code to show.
        EXPECT_FALSE(ParseWebSignIn("https://192.168.50.250:47616\nPIN 1160-1917\nCertificate SHA-256 3B:29\n"));
        EXPECT_FALSE(ParseWebSignIn(""));
    }

    TEST(WebSignIn, TheCodeAsTextKeepsEveryModuleAndItsQuietZone)
    {
        const QrMatrix qr = MakeQr("https://192.168.50.250:47616/#k3y");
        const std::vector<std::string> lines = QrTextLines(qr);
        const int side = qr.size + 8;
        ASSERT_EQ(lines.size(), static_cast<size_t>((side + 1) / 2));
        // Read back: each character holds two rows, light drawn.
        const std::string full = "\u2588", top = "\u2580", bottom = "\u2584";
        for (size_t row = 0; row < lines.size(); ++row)
        {
            const std::string& line = lines[row];
            size_t at = 0;
            for (int x = -4; x < qr.size + 4; ++x)
            {
                bool upper = false;
                bool lower = false;
                if (line.compare(at, full.size(), full) == 0)
                {
                    upper = lower = true;
                    at += full.size();
                }
                else if (line.compare(at, top.size(), top) == 0)
                {
                    upper = true;
                    at += top.size();
                }
                else if (line.compare(at, bottom.size(), bottom) == 0)
                {
                    lower = true;
                    at += bottom.size();
                }
                else
                {
                    ASSERT_EQ(line[at], ' ');
                    ++at;
                }
                const int y = static_cast<int>(row) * 2 - 4;
                EXPECT_EQ(upper, !qr.At(x, y)) << x << "," << y;
                if (y + 1 < qr.size + 4)
                {
                    EXPECT_EQ(lower, !qr.At(x, y + 1)) << x << "," << y + 1;
                }
            }
            EXPECT_EQ(at, line.size());
        }
        EXPECT_TRUE(QrTextLines({}).empty());
    }
}
