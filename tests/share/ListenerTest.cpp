#include "Listener.h"

#include "TempDir.h"

#include <gtest/gtest.h>

#include <sys/stat.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <unistd.h>

#include <atomic>
#include <chrono>
#include <thread>

namespace Gibson
{
    namespace
    {
        int ConnectTo(const std::string& path)
        {
            const int fd = socket(AF_UNIX, SOCK_STREAM, 0);
            sockaddr_un address{};
            address.sun_family = AF_UNIX;
            std::snprintf(address.sun_path, sizeof(address.sun_path), "%s", path.c_str());
            if (connect(fd, reinterpret_cast<sockaddr*>(&address), sizeof(address)) != 0)
            {
                close(fd);
                return -1;
            }
            return fd;
        }
    }

    TEST(Listener, ListensOnAPrivateSocketAndRemovesItWhenStopped)
    {
        TestSupport::TempDir folder;
        Identity identity;
        ASSERT_TRUE(identity.LoadOrCreate(folder / "id"));
        Listener listener;
        const std::string path = folder / "share.sock";
        ASSERT_TRUE(listener.Start(identity, [](Channel&, const std::string&) {}, path));
        struct stat info{};
        ASSERT_EQ(stat(path.c_str(), &info), 0);
        EXPECT_EQ(info.st_mode & 0777, 0600u);
        listener.Stop();
        EXPECT_NE(stat(path.c_str(), &info), 0);
    }

    TEST(Listener, CannotStartWhereTheSocketCannotBeMade)
    {
        TestSupport::TempDir folder;
        Identity identity;
        ASSERT_TRUE(identity.LoadOrCreate(folder / "id"));
        Listener listener;
        EXPECT_FALSE(listener.Start(identity, [](Channel&, const std::string&) {}, "/nonexistent-folder/deeper/share.sock"));
    }

    TEST(Listener, ASilentConnectionDoesNotReachTheHandlerAndDoesNotBlockStop)
    {
        TestSupport::TempDir folder;
        Identity identity;
        ASSERT_TRUE(identity.LoadOrCreate(folder / "id"));
        std::atomic<int> handled{0};
        Listener listener;
        const std::string path = folder / "share.sock";
        ASSERT_TRUE(listener.Start(identity, [&](Channel&, const std::string&) { ++handled; }, path));
        const int fd = ConnectTo(path);
        ASSERT_GE(fd, 0);
        std::this_thread::sleep_for(std::chrono::milliseconds(200));
        const auto start = std::chrono::steady_clock::now();
        listener.Stop();
        close(fd);
        EXPECT_EQ(handled, 0);
        // Stop() shuts the connections that are mid-way, so it does not wait for their deadlines.
        EXPECT_LT(std::chrono::steady_clock::now() - start, std::chrono::seconds(2));
    }

    TEST(Listener, StopTwiceAndDestroyingAStoppedListenerAreFine)
    {
        TestSupport::TempDir folder;
        Identity identity;
        ASSERT_TRUE(identity.LoadOrCreate(folder / "id"));
        Listener listener;
        ASSERT_TRUE(listener.Start(identity, [](Channel&, const std::string&) {}, folder / "share.sock"));
        listener.Stop();
        listener.Stop();
    }
}
