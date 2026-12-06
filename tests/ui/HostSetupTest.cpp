#include "sharing/HostSetup.h"

#include "TempDir.h"

#include <gtest/gtest.h>

#include <glib.h>
#include <glib/gstdio.h>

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
        EXPECT_EQ(FingerprintInStatus("name: gibson on vps1\nfingerprint: " + fingerprint + "\nssh port: 22\n"), fingerprint);
        EXPECT_EQ(FingerprintInStatus("fingerprint: short\n"), "");
        EXPECT_EQ(FingerprintInStatus(""), "");
    }

    TEST(HostSetup, APasswordIsTriedOnTheAccountTypedOrWhereCloudImagesLogIn)
    {
        EXPECT_EQ(PasswordAccounts({"root", "vps", 22}), (std::vector<std::string>{"root", "ubuntu", "debian"}));
        EXPECT_EQ(PasswordAccounts({"admin", "vps", 22}), (std::vector<std::string>{"admin"}));
    }

    TEST(HostSetup, OnlyAPublicKeyLineIsAKey)
    {
        EXPECT_EQ(PublicKeyOf("ssh-ed25519 AAAAC3NzaC1lZDI1NTE5AAAAIERq2a/+= me@laptop\n"), "ssh-ed25519 AAAAC3NzaC1lZDI1NTE5AAAAIERq2a/+=");
        EXPECT_EQ(PublicKeyOf("ecdsa-sha2-nistp256 AAAAE2VjZHNh"), "ecdsa-sha2-nistp256 AAAAE2VjZHNh");
        for (const char* line : {"", "ssh-ed25519", "rm -rf / AAAA", "ssh-ed25519 AAAA'$(id)'", "-----BEGIN OPENSSH PRIVATE KEY-----"})
        {
            EXPECT_EQ(PublicKeyOf(line), "") << line;
        }
    }

    TEST(HostSetup, TheKeyScriptAddsTheKeyOnceAndNeverShowsThePassword)
    {
        TestSupport::TempDir home;
        home.MakeFolder("bin");
        // No root here: a sudo that refuses, so the script says only KEY-OK.
        home.MakeFile("bin/sudo", "#!/bin/sh\nexit 1\n");
        g_chmod((home / "bin/sudo").c_str(), 0755);
        const std::string key = "ssh-ed25519 AAAAC3NzaC1lZDI1NTE5AAAAIGibsonTestKey";
        const std::string script = KeyInstallScript(key);
        const std::string run = "printf '%s\\n' 'pa ss$word' | HOME='" + home.Path() + "' PATH='" + home.Path() + "/bin:/usr/bin:/bin' sh -c \"$GIBSON_SCRIPT\"";
        for (int round = 0; round < 2; ++round)
        {
            g_autofree char* out = nullptr;
            int status = -1;
            const char* argv[] = {"sh", "-c", run.c_str(), nullptr};
            g_auto(GStrv) env = g_environ_setenv(g_get_environ(), "GIBSON_SCRIPT", script.c_str(), TRUE);
            ASSERT_TRUE(g_spawn_sync(nullptr, const_cast<char**>(argv), env, G_SPAWN_SEARCH_PATH, nullptr, nullptr, &out, nullptr, &status, nullptr));
            const std::string said = out ? out : "";
            EXPECT_NE(said.find("KEY-OK"), std::string::npos) << said;
            EXPECT_EQ(said.find("ROOT-KEY-OK"), std::string::npos) << said;
            EXPECT_EQ(said.find("pa ss"), std::string::npos) << said;
        }
        g_autofree char* keys = nullptr;
        ASSERT_TRUE(g_file_get_contents((home / ".ssh/authorized_keys").c_str(), &keys, nullptr, nullptr));
        EXPECT_EQ(std::string(keys), key + "\n");
    }

    TEST(HostSetup, APasswordLoginUsesOnlyThePassword)
    {
        const std::vector<std::string> argv = PasswordSshArgv({"root", "vps", 2222}, "ubuntu", "true");
        EXPECT_NE(std::find(argv.begin(), argv.end(), "PubkeyAuthentication=no"), argv.end());
        EXPECT_EQ(std::find(argv.begin(), argv.end(), "BatchMode=yes"), argv.end());
        const auto dashes = std::find(argv.begin(), argv.end(), "--");
        ASSERT_NE(dashes, argv.end());
        EXPECT_EQ(*(dashes + 1), "ubuntu@vps");
    }

    TEST(HostSetup, KnowsTheHostByTheNameKnownHostsUses)
    {
        EXPECT_EQ(KnownHostName(*ParseSshTarget("root@203.0.113.7")), "203.0.113.7");
        EXPECT_EQ(KnownHostName(*ParseSshTarget("ubuntu@vps.example.com:2222")), "[vps.example.com]:2222");
        EXPECT_EQ(KnownHostArgv(*ParseSshTarget("vps:2222")), (std::vector<std::string>{"ssh-keygen", "-F", "[vps]:2222"}));
        const auto scan = KeyscanArgv(*ParseSshTarget("vps:2222"));
        EXPECT_EQ(scan, (std::vector<std::string>{"ssh-keyscan", "-T", "10", "-p", "2222", "--", "vps"}));
    }

    TEST(HostSetup, HostKeysAreShownAsSshPrintsTheirFingerprints)
    {
        // ssh-keygen -lf printed SHA256:gedVmfXFyP+q65gCf/J9UVQjDFemqi7o3TrZgJ0DwV8 for this key.
        const std::string line = "[vps]:2222 ssh-ed25519 AAAAC3NzaC1lZDI1NTE5AAAAICIqtdDgBYgiqJ01yKmuA0SrCvpo+63Bjfd23FO4Y8rP";
        const auto keys = ParseKeyscan("# vps:2222 SSH-2.0-OpenSSH_9.6\n" + line + "\r\nnot a key\nvps ssh-rsa !!!\n\n");
        ASSERT_EQ(keys.size(), 1u);
        EXPECT_EQ(keys[0].type, "ssh-ed25519");
        EXPECT_EQ(keys[0].fingerprint, "SHA256:gedVmfXFyP+q65gCf/J9UVQjDFemqi7o3TrZgJ0DwV8");
        EXPECT_EQ(keys[0].line, line);
        EXPECT_TRUE(ParseKeyscan("").empty());
        EXPECT_TRUE(ParseKeyscan("one two").empty());
    }
}
