#include "sharing/HostSetup.h"

#include <gtest/gtest.h>

#include <algorithm>

namespace Gibson
{
    TEST(HostSetup, AnSshAddressIsAUserAHostAndAPort)
    {
        EXPECT_EQ(ParseSshTarget("root@203.0.113.7"), (SshTarget{"root", "203.0.113.7", 22}));
        EXPECT_EQ(ParseSshTarget(" 203.0.113.7 "), (SshTarget{"root", "203.0.113.7", 22}));
        EXPECT_EQ(ParseSshTarget("ubuntu@vps.example.com:2222"), (SshTarget{"ubuntu", "vps.example.com", 2222}));
        EXPECT_EQ(ParseSshTarget("ubuntu@vps.example.com:2222")->Text(), "ubuntu@vps.example.com:2222");
        EXPECT_EQ(ParseSshTarget("vps")->Text(), "root@vps");
    }

    TEST(HostSetup, NothingSshWouldTakeAsAnOptionOrACommand)
    {
        for (const char* text : {"", "@host", "root@", "-oProxyCommand=x", "root@-host", "root@host:", "root@host:99999", "root@host;rm",
                 "root@ho st", "a b@host", "root@host:22:22", "$(id)@host"})
        {
            EXPECT_FALSE(ParseSshTarget(text)) << text;
        }
    }

    TEST(HostSetup, AnAccountIsAPlainUserName)
    {
        EXPECT_TRUE(ValidAccount("gibson"));
        EXPECT_TRUE(ValidAccount("_svc-1"));
        EXPECT_FALSE(ValidAccount(""));
        EXPECT_FALSE(ValidAccount("Gibson"));
        EXPECT_FALSE(ValidAccount("-x"));
        EXPECT_FALSE(ValidAccount("a b"));
    }

    TEST(HostSetup, TheInstallerSaysEachStepThenWhoItIs)
    {
        const InstallLine step = ParseInstallLine("STEP 3/6 Preparing the gibson account\n");
        EXPECT_EQ(step.kind, InstallLine::Kind::Step);
        EXPECT_EQ(step.step, 3);
        EXPECT_EQ(step.total, 6);
        EXPECT_EQ(step.text, "Preparing the gibson account");

        const std::string fingerprint(64, 'a');
        const InstallLine done = ParseInstallLine("DONE " + fingerprint + " gibson on vps1");
        EXPECT_EQ(done.kind, InstallLine::Kind::Done);
        EXPECT_EQ(done.fingerprint, fingerprint);
        EXPECT_EQ(done.name, "gibson on vps1");

        const InstallLine failed = ParseInstallLine("FAILED Cannot log in.");
        EXPECT_EQ(failed.kind, InstallLine::Kind::Failed);
        EXPECT_EQ(failed.text, "Cannot log in.");
        EXPECT_FALSE(ParseInstallLine("FAILED").text.empty());

        EXPECT_EQ(ParseInstallLine("STEP 7/6 too far").kind, InstallLine::Kind::Other);
        EXPECT_EQ(ParseInstallLine("DONE notafingerprint x").kind, InstallLine::Kind::Other);
        EXPECT_EQ(ParseInstallLine("==> something").kind, InstallLine::Kind::Other);
    }

    TEST(HostSetup, SshNeverAsksAndKeepsTheHostApartFromOptions)
    {
        const SshTarget target{"root", "vps", 2222};
        const std::vector<std::string> argv = SshArgv(target, "gibson", HeadlessCommand("status"));
        EXPECT_EQ(argv.front(), "ssh");
        EXPECT_NE(std::find(argv.begin(), argv.end(), "BatchMode=yes"), argv.end());
        const auto dashes = std::find(argv.begin(), argv.end(), "--");
        ASSERT_NE(dashes, argv.end());
        EXPECT_EQ(*(dashes + 1), "gibson@vps");
        EXPECT_NE(argv.back().find("gibson-headless status"), std::string::npos);
        EXPECT_NE(std::find(argv.begin(), argv.end(), "2222"), argv.end());

        const std::vector<std::string> install = InstallerArgv("/s/vps-install.sh", target, "gibson", "/src", "/l.log");
        EXPECT_EQ(install.back(), "root@vps:2222");
        EXPECT_NE(std::find(install.begin(), install.end(), "--progress"), install.end());
    }

    TEST(HostSetup, TheFingerprintComesFromTheStatus)
    {
        const std::string fingerprint(64, 'b');
        EXPECT_EQ(FingerprintInStatus("name: gibson on vps1\nfingerprint: " + fingerprint + "\nport: 41795\n"), fingerprint);
        EXPECT_EQ(FingerprintInStatus("fingerprint: short\n"), "");
        EXPECT_EQ(FingerprintInStatus(""), "");
    }
}
