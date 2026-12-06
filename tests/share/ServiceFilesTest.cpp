#include "ServiceFixture.h"

namespace Gibson
{
    TEST(Service, PairedMachinesBrowseDownloadAndSend)
    {
        PairedPair pair;
        pair.b.home.MakeFile("share/hello.txt", "hello world");
        pair.b.home.MakeFolder("share/docs");
        pair.b.home.MakeFile("share/.hidden", "no");
        ASSERT_TRUE(pair.Pair());

        RemoteListing listing;
        bool listed = false;
        pair.a.service->List(pair.b.service->Fingerprint(), "", [&](RemoteListing result) {
            listing = std::move(result);
            listed = true;
        });
        ASSERT_EVENTUALLY([&] { return listed; });
        ASSERT_TRUE(listing.ok) << listing.error;
        std::vector<std::string> names;
        for (const RemoteItem& item : listing.items)
        {
            names.push_back(item.name);
        }
        std::sort(names.begin(), names.end());
        EXPECT_EQ(names, (std::vector<std::string>{"docs", "hello.txt"}));

        std::string path;
        bool fetched = false, fetchOk = false;
        pair.a.service->Fetch(pair.b.service->Fingerprint(), "hello.txt", [&](bool ok, const std::string& result) {
            fetched = true;
            fetchOk = ok;
            path = result;
        });
        ASSERT_EVENTUALLY([&] { return fetched; });
        ASSERT_TRUE(fetchOk) << path;
        g_autofree char* contents = nullptr;
        ASSERT_TRUE(g_file_get_contents(path.c_str(), &contents, nullptr, nullptr));
        EXPECT_STREQ(contents, "hello world");

        // The traversal an attacker would try is refused before it leaves.
        bool escaped = false, escapeOk = true;
        pair.a.service->Fetch(pair.b.service->Fingerprint(), "../../etc/passwd", [&](bool ok, const std::string&) {
            escaped = true;
            escapeOk = ok;
        });
        EXPECT_TRUE(escaped);
        EXPECT_FALSE(escapeOk);

        // Send a file and a folder into b's Received/<a's name>.
        pair.a.home.MakeFile("one.txt", "1");
        pair.a.home.MakeFolder("trip/day1");
        pair.a.home.MakeFile("trip/day1/p.txt", "photo");
        SendProgress last;
        pair.a.service->Send(pair.b.service->Fingerprint(), {pair.a.home / "one.txt", pair.a.home / "trip"},
            [&](const SendProgress& progress) { last = progress; });
        ASSERT_EVENTUALLY([&] { return last.finished; });
        ASSERT_TRUE(last.ok) << last.error;
        const std::string sender = ShareFs::SafeFolderName(pair.a.service->SelfName(), pair.a.service->Fingerprint());
        EXPECT_TRUE(g_file_test((pair.b.home / ("share/Received/" + sender + "/one.txt")).c_str(), G_FILE_TEST_IS_REGULAR));
        EXPECT_TRUE(g_file_test((pair.b.home / ("share/Received/" + sender + "/trip/day1/p.txt")).c_str(), G_FILE_TEST_IS_REGULAR));
        ASSERT_EVENTUALLY([&] { return !pair.b.receivedFrom.empty(); });
        EXPECT_NE(pair.b.receivedFrom[0].find(":2"), std::string::npos);

        // What was received is not served back to others.
        bool listedAgain = false;
        RemoteListing again;
        pair.a.service->List(pair.b.service->Fingerprint(), "", [&](RemoteListing result) {
            again = std::move(result);
            listedAgain = true;
        });
        ASSERT_EVENTUALLY([&] { return listedAgain; });
        for (const RemoteItem& item : again.items)
        {
            EXPECT_NE(item.name, ReceivedFolder);
        }
    }

    TEST(Service, DropsToOneComputerLineUpAndEndWithOneSummary)
    {
        PairedPair pair;
        ASSERT_TRUE(pair.Pair());
        constexpr size_t BigBytes = 48 * 1024 * 1024;
        pair.a.home.MakeFile("big.bin", std::string(BigBytes, 'x'));
        pair.a.home.MakeFile("small1.txt", "1");
        pair.a.home.MakeFile("small2.txt", "2");

        std::vector<std::string> order;
        std::vector<SendProgress> finished;
        auto record = [&](const std::string& name) {
            return [&, name](const SendProgress& progress) {
                if (progress.finished)
                {
                    order.push_back(name);
                    finished.push_back(progress);
                }
            };
        };
        const std::string target = pair.b.service->Fingerprint();
        pair.a.service->Send(target, {pair.a.home / "big.bin"}, record("big"));
        pair.a.service->Send(target, {pair.a.home / "small1.txt"}, record("small1"));
        pair.a.service->Send(target, {pair.a.home / "small2.txt"}, record("small2"));

        // While the big one moves, the door says two drops wait and counts every file.
        bool sawQueue = false;
        ASSERT_TRUE(TestSupport::RunUntil(
            [&] {
                const PeerView* other = pair.a.Other();
                sawQueue = sawQueue || (other && other->queued > 0 && other->filesTotal >= 2);
                return finished.size() == 3;
            },
            WaitMs * 4));
        EXPECT_TRUE(sawQueue);
        EXPECT_EQ(order, (std::vector<std::string>{"big", "small1", "small2"}));
        for (const SendProgress& progress : finished)
        {
            EXPECT_TRUE(progress.ok) << progress.error;
        }
        EXPECT_FALSE(finished[0].queueDone);
        EXPECT_FALSE(finished[1].queueDone);
        EXPECT_TRUE(finished[2].queueDone);
        EXPECT_EQ(finished[2].queueFiles, 3);
        EXPECT_EQ(finished[2].queueFailures, 0);
        const std::string sender = ShareFs::SafeFolderName(pair.a.service->SelfName(), pair.a.service->Fingerprint());
        EXPECT_TRUE(g_file_test((pair.b.home / ("share/Received/" + sender + "/small2.txt")).c_str(), G_FILE_TEST_IS_REGULAR));
        // The door goes quiet once the line is empty.
        ASSERT_EVENTUALLY([&] { return pair.a.Other() && pair.a.Other()->progress < 0 && pair.a.Other()->queued == 0; });
    }

    TEST(Service, ADropWithNothingToSendDoesNotDisturbTheLine)
    {
        PairedPair pair;
        ASSERT_TRUE(pair.Pair());
        pair.a.home.MakeFile("ok.txt", "fine");
        pair.a.home.MakeFile(".dot", "skipped");
        std::vector<SendProgress> finished;
        const std::string target = pair.b.service->Fingerprint();
        pair.a.service->Send(target, {pair.a.home / "ok.txt"}, [&](const SendProgress& p) { finished.push_back(p); });
        pair.a.service->Send(target, {pair.a.home / ".dot"}, [&](const SendProgress& p) { finished.push_back(p); });
        ASSERT_EVENTUALLY([&] { return finished.size() == 2; });
        const auto good = std::find_if(finished.begin(), finished.end(), [](const SendProgress& p) { return p.ok; });
        const auto bad = std::find_if(finished.begin(), finished.end(), [](const SendProgress& p) { return !p.ok; });
        ASSERT_NE(good, finished.end());
        ASSERT_NE(bad, finished.end());
        EXPECT_NE(bad->error.find("Nothing to send"), std::string::npos);
    }

    TEST(Service, WhenTheOtherComputerSaysGoodbyeTheLineStopsAndEmpties)
    {
        PairedPair pair;
        ASSERT_TRUE(pair.Pair());
        constexpr size_t BigBytes = 96 * 1024 * 1024;
        pair.a.home.MakeFile("big.bin", std::string(BigBytes, 'y'));
        pair.a.home.MakeFile("next.txt", "n");
        std::vector<SendProgress> finished;
        const std::string target = pair.b.service->Fingerprint();
        pair.a.service->Send(target, {pair.a.home / "big.bin"}, [&](const SendProgress& p) { finished.push_back(p); });
        pair.a.service->Send(target, {pair.a.home / "next.txt"}, [&](const SendProgress& p) { finished.push_back(p); });
        ASSERT_EVENTUALLY([&] { return pair.a.Other() && pair.a.Other()->progress >= 0; });
        pair.b.service->SayGoodbye(false);
        ASSERT_TRUE(TestSupport::RunUntil([&] { return finished.size() == 2; }, WaitMs * 2));
        EXPECT_TRUE(finished.back().queueDone);
        ASSERT_EVENTUALLY([&] { return !pair.a.Other() || pair.a.Other()->progress < 0; });
    }

    namespace
    {
        constexpr const char* UpdateContents = "pretend this is a source archive";

        // Sends `contents` as an update from a to b and waits for the answer.
        bool SendUpdateFromA(PairedPair& pair, const std::string& contents, std::string& error)
        {
            pair.a.home.MakeFile("update.tar.gz", contents);
            bool finished = false, ok = false;
            pair.a.service->SendUpdate(pair.b.service->Fingerprint(), pair.a.home / "update.tar.gz", [&](bool sent, const std::string& why) {
                finished = true;
                ok = sent;
                error = why;
            });
            return TestSupport::RunUntil([&] { return finished; }, WaitMs) && ok;
        }
    }

    TEST(Service, APairedComputerCanSendAnUpdateThatWaitsForApproval)
    {
        PairedPair pair;
        ASSERT_TRUE(pair.Pair());
        std::string error;
        ASSERT_TRUE(SendUpdateFromA(pair, UpdateContents, error)) << error;
        ASSERT_EVENTUALLY([&] { return !pair.b.updates.empty(); });
        // "<name>:<archive>:ask", the archive one of its own in the private folder.
        const std::string prefix = pair.b.Other()->name + ":" + (pair.b.home / "update/incoming-");
        ASSERT_EQ(pair.b.updates[0].rfind(prefix, 0), 0u) << pair.b.updates[0];
        ASSERT_TRUE(g_str_has_suffix(pair.b.updates[0].c_str(), ".tar.gz:ask")) << pair.b.updates[0];
        const std::string archive = pair.b.updates[0].substr(pair.b.Other()->name.size() + 1,
            pair.b.updates[0].size() - pair.b.Other()->name.size() - 1 - std::string(":ask").size());
        g_autofree char* contents = nullptr;
        ASSERT_TRUE(g_file_get_contents(archive.c_str(), &contents, nullptr, nullptr));
        EXPECT_STREQ(contents, UpdateContents);
    }

    TEST(Service, AnUpdateIsNotAskedAboutWhenThePolicyIsAuto)
    {
        PairedPair pair(UpdatePolicy::Auto);
        ASSERT_TRUE(pair.Pair());
        std::string error;
        ASSERT_TRUE(SendUpdateFromA(pair, UpdateContents, error)) << error;
        ASSERT_EVENTUALLY([&] { return !pair.b.updates.empty(); });
        EXPECT_NE(pair.b.updates[0].find(":auto"), std::string::npos);
    }

    TEST(Service, AComputerThatRefusesUpdatesSaysSoAndKeepsNothing)
    {
        PairedPair pair(UpdatePolicy::Off);
        ASSERT_TRUE(pair.Pair());
        std::string error;
        EXPECT_FALSE(SendUpdateFromA(pair, UpdateContents, error));
        EXPECT_NE(error.find("off"), std::string::npos);
        TestSupport::RunUntil([] { return false; }, 300);
        EXPECT_TRUE(pair.b.updates.empty());
        g_autoptr(GDir) dir = g_dir_open((pair.b.home / "update").c_str(), 0, nullptr);
        while (const char* name = dir ? g_dir_read_name(dir) : nullptr)
        {
            EXPECT_FALSE(g_str_has_prefix(name, "incoming")) << name;
        }
    }

    TEST(Service, AStrangerCannotSendAnUpdate)
    {
        Machine a, b;
        ASSERT_TRUE(a.service->Start());
        ASSERT_TRUE(b.service->Start());
        ASSERT_EVENTUALLY([&] { return a.Other() && b.Other(); });
        a.home.MakeFile("update.tar.gz", UpdateContents);
        bool finished = false, ok = true;
        a.service->SendUpdate(b.service->Fingerprint(), a.home / "update.tar.gz", [&](bool sent, const std::string&) {
            finished = true;
            ok = sent;
        });
        ASSERT_EVENTUALLY([&] { return finished; });
        EXPECT_FALSE(ok);
        EXPECT_TRUE(b.updates.empty());
    }
}
