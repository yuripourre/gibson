#include "ShareUri.h"

#include <gtest/gtest.h>

namespace Gibson
{
    namespace
    {
        const std::string Print(64, 'a');
    }

    TEST(ShareUri, RoundTripsNamesWithSpacesAndSlashLikeCharacters)
    {
        const std::string uri = MakeShareUri(Print, "Photos/summer trip/a b#1.jpg");
        const auto ref = ParseShareUri(uri);
        ASSERT_TRUE(ref);
        EXPECT_EQ(ref->fingerprint, Print);
        EXPECT_EQ(ref->path, "Photos/summer trip/a b#1.jpg");
        EXPECT_EQ(uri.find(' '), std::string::npos);
    }

    TEST(ShareUri, TheTopHasAnEmptyPath)
    {
        EXPECT_EQ(ParseShareUri(MakeShareUri(Print, {}))->path, "");
        EXPECT_EQ(ParseShareUri("gibson://" + Print)->path, "");
    }

    TEST(ShareUri, RefusesBadFingerprintsAndClimbingPaths)
    {
        EXPECT_FALSE(ParseShareUri("gibson://nothex/a"));
        EXPECT_FALSE(ParseShareUri("gibson://" + Print + "/../etc"));
        EXPECT_FALSE(ParseShareUri("gibson://" + Print + "/a/%2e%2e/b"));
        EXPECT_FALSE(ParseShareUri("gibson://" + Print + "/a/%2F/b"));
        EXPECT_FALSE(ParseShareUri("file:///tmp"));
        EXPECT_FALSE(IsShareUri("gibson:world"));
    }

    TEST(ShareUri, ChildAndParent)
    {
        const std::string top = MakeShareUri(Print, {});
        const std::string folder = ShareChildUri(top, "Docs");
        const std::string file = ShareChildUri(folder, "a b.txt");
        EXPECT_EQ(ParseShareUri(file)->path, "Docs/a b.txt");
        EXPECT_EQ(ShareParentUri(file), folder);
        EXPECT_EQ(ShareParentUri(folder), top);
        EXPECT_EQ(ShareParentUri(top), top);
    }

    TEST(RunUri, NamesACommandOnAComputer)
    {
        const std::string uri = MakeRunUri(Print, "12");
        EXPECT_TRUE(IsRunUri(uri));
        EXPECT_FALSE(IsShareUri(uri));
        const auto ref = ParseRunUri(uri);
        ASSERT_TRUE(ref);
        EXPECT_EQ(ref->fingerprint, Print);
        EXPECT_EQ(ref->id, "12");
    }

    TEST(RunUri, RefusesWhatIsNotACommandOfAComputer)
    {
        EXPECT_FALSE(ParseRunUri("gibson-run://nothex/1"));
        EXPECT_FALSE(ParseRunUri("gibson-run://" + Print));
        EXPECT_FALSE(ParseRunUri("gibson-run://" + Print + "/a b"));
        EXPECT_FALSE(ParseRunUri("gibson-run://" + Print + "/../x"));
        EXPECT_FALSE(ParseRunUri(MakeShareUri(Print, "1")));
    }

    TEST(WorkerUri, NamesAWorkerOfAComputer)
    {
        const auto ref = ParseWorkerUri("gibson-worker://" + Print + "/tm-2.1");
        ASSERT_TRUE(ref);
        EXPECT_EQ(ref->fingerprint, Print);
        EXPECT_EQ(ref->worker, "tm-2.1");
        EXPECT_TRUE(IsWorkerUri("gibson-worker://" + Print + "/run"));
        EXPECT_FALSE(ParseWorkerUri("gibson-worker://nothex/run"));
        EXPECT_FALSE(ParseWorkerUri("gibson-worker://" + Print));
        EXPECT_FALSE(ParseWorkerUri("gibson-worker://" + Print + "/a b"));
        EXPECT_FALSE(ParseWorkerUri("gibson-worker://" + Print + "/../x"));
        EXPECT_FALSE(ParseWorkerUri(MakeRunUri(Print, "1")));
        // A figure of its: one job, or a free slot.
        const auto job = ParseWorkerUri("gibson-worker://" + Print + "/run/attached-3");
        ASSERT_TRUE(job);
        EXPECT_EQ(job->worker, "run");
        EXPECT_EQ(job->figure, "attached-3");
        EXPECT_TRUE(ref->figure.empty());
        EXPECT_FALSE(ParseWorkerUri("gibson-worker://" + Print + "/run/"));
        EXPECT_FALSE(ParseWorkerUri("gibson-worker://" + Print + "/run/a/b"));
        EXPECT_FALSE(ParseWorkerUri("gibson-worker://" + Print + "/run/Free1"));
    }

    TEST(JobUri, NamesOneDetachedJob)
    {
        const std::string uri = MakeJobUri(Print, "abcdef12");
        EXPECT_TRUE(IsJobUri(uri));
        const auto ref = ParseJobUri(uri);
        ASSERT_TRUE(ref);
        EXPECT_EQ(ref->fingerprint, Print);
        EXPECT_EQ(ref->id, "abcdef12");
        EXPECT_FALSE(ParseJobUri(MakeJobUri(Print, "short")));
        EXPECT_FALSE(ParseJobUri(MakeJobUri(Print, "Has-Upper")));
        EXPECT_FALSE(IsJobUri("gibson-worker://" + Print + "/run"));
    }

    TEST(ShowUri, NamesOneComputersScreen)
    {
        const std::string uri = MakeShowUri(Print);
        EXPECT_TRUE(IsShowUri(uri));
        EXPECT_EQ(ParseShowUri(uri), Print);
        EXPECT_FALSE(IsShareUri(uri));
        EXPECT_FALSE(ParseShowUri("gibson-show://nothex"));
        EXPECT_FALSE(ParseShowUri(MakeShareUri(Print, {})));
        EXPECT_FALSE(IsShowUri("gibson://" + Print));
    }

    TEST(SftpRootUri, OpensTheComputersRootInTheFileManager)
    {
        EXPECT_EQ(SftpRootUri("192.0.2.10", 22, "yuri"), "sftp://yuri@192.0.2.10/");
        EXPECT_EQ(SftpRootUri("studio.local", 2222, "yuri"), "sftp://yuri@studio.local:2222/");
        EXPECT_EQ(SftpRootUri("2001:db8::1", 22, "yuri"), "sftp://yuri@[2001:db8::1]/");
        EXPECT_EQ(SftpRootUri("192.0.2.10", 22, {}), "sftp://192.0.2.10/");
        EXPECT_TRUE(SftpRootUri("", 22, "yuri").empty());
        EXPECT_TRUE(SftpRootUri("192.0.2.10", 0, "yuri").empty());
        EXPECT_TRUE(SftpRootUri("-bad", 22, "yuri").empty());
        EXPECT_TRUE(SftpRootUri("192.0.2.10", 22, "-root").empty());
    }
}
