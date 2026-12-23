#include "WebServer.h"

#include "WebCertificate.h"
#include "MainLoop.h"

#include <glib/gstdio.h>
#include <gtest/gtest.h>

#include <fcntl.h>

#include <atomic>
#include <thread>
#include <vector>

namespace Gibson
{
    namespace
    {
        constexpr int WaitMs = 15000;

        struct Reply
        {
            int status{};
            std::string headers;
            std::string body;
        };

        // curl against the server, off the main thread so its loop keeps accepting.
        Reply Curl(const std::vector<std::string>& args)
        {
            g_autofree char* headerFile = g_build_filename(g_get_tmp_dir(), "gibson-web-test-headers", nullptr);
            std::vector<std::string> all{"curl", "-s", "-k", "--max-time", "10", "-D", headerFile, "-o", "-", "-w", "\n%{http_code}"};
            all.insert(all.end(), args.begin(), args.end());
            std::vector<char*> argv;
            for (std::string& arg : all)
            {
                argv.push_back(arg.data());
            }
            argv.push_back(nullptr);
            std::atomic<bool> finished{false};
            g_autofree char* out = nullptr;
            std::thread worker([&] {
                g_spawn_sync(nullptr, argv.data(), nullptr, G_SPAWN_SEARCH_PATH, nullptr, nullptr, &out, nullptr, nullptr, nullptr);
                finished = true;
            });
            TestSupport::RunUntil([&] { return finished.load(); }, WaitMs);
            worker.join();
            Reply reply;
            const std::string text = out ? out : "";
            const size_t cut = text.rfind('\n');
            reply.body = cut == std::string::npos ? text : text.substr(0, cut);
            reply.status = cut == std::string::npos ? 0 : std::atoi(text.c_str() + cut + 1);
            g_autofree char* headers = nullptr;
            if (g_file_get_contents(headerFile, &headers, nullptr, nullptr))
            {
                reply.headers = headers;
            }
            g_remove(headerFile);
            return reply;
        }

        struct Served
        {
            WebAuth auth{"12345678"};
            WebServer server{auth};
            uint16_t port{};
            std::string base;

            Served()
            {
                std::string certPem, keyPem;
                EXPECT_TRUE(WebCertificate::Generate(certPem, keyPem));
                const std::string both = certPem + keyPem;
                GTlsCertificate* certificate = g_tls_certificate_new_from_pem(both.c_str(), static_cast<gssize>(both.size()), nullptr);
                server.SetCertificate(certificate);
                g_clear_object(&certificate);
                port = server.Start(0);
                base = "127.0.0.1:" + std::to_string(port);
            }
        };
    }

    TEST(WebServer, OnlyBrowsersOnALocalNetworkAreServed)
    {
        for (const char* local : {"127.0.0.1", "10.1.2.3", "172.16.0.9", "172.31.255.1", "192.168.1.20", "169.254.3.4", "100.101.102.103",
                 "::1", "fe80::1", "fd12:3456::1", "::ffff:192.168.1.20"})
        {
            EXPECT_TRUE(OnLocalNetwork(local)) << local;
        }
        for (const char* global : {"8.8.8.8", "172.32.0.1", "100.128.0.1", "93.184.216.34", "2001:db8::1", "2a00:1450::1",
                 "::ffff:8.8.8.8", "?", ""})
        {
            EXPECT_FALSE(OnLocalNetwork(global)) << global;
        }
    }

    TEST(WebServer, RefusesToServeWithoutACertificate)
    {
        WebAuth auth;
        WebServer server{auth};
        EXPECT_EQ(server.Start(0), 0);
    }

    TEST(WebServer, ServesThePageOverHttpsWithFramingAndSniffingOff)
    {
        Served served;
        ASSERT_NE(served.port, 0);
        const Reply page = Curl({"https://" + served.base + "/"});
        EXPECT_EQ(page.status, 200);
        EXPECT_NE(page.body.find("<html"), std::string::npos);
        EXPECT_NE(page.headers.find("X-Frame-Options: DENY"), std::string::npos);
        EXPECT_NE(page.headers.find("frame-ancestors 'none'"), std::string::npos);
        EXPECT_NE(page.headers.find("X-Content-Type-Options: nosniff"), std::string::npos);
    }

    TEST(WebServer, SendsPlainHttpToTheHttpsAddressAndNothingElse)
    {
        Served served;
        ASSERT_NE(served.port, 0);
        const Reply plain = Curl({"http://" + served.base + "/api/sessions"});
        EXPECT_EQ(plain.status, 301);
        EXPECT_NE(plain.headers.find("Location: https://" + served.base + "/\r\n"), std::string::npos) << plain.headers;
        // A Host that could inject a header is not echoed back.
        const Reply odd = Curl({"-H", "Host: evil.example/\"x", "http://" + served.base + "/"});
        EXPECT_EQ(odd.status, 400);
        // Logging in over plain http is impossible: the PIN never reaches a handler.
        const Reply login = Curl({"--data", "pin=12345678", "http://" + served.base + "/api/login"});
        EXPECT_EQ(login.status, 301);
        EXPECT_EQ(login.headers.find("Set-Cookie"), std::string::npos);
    }

    TEST(WebServer, LogsInOverHttpsWithASecureHostCookieAndChecksTheOrigin)
    {
        Served served;
        ASSERT_NE(served.port, 0);
        const std::string https = "https://" + served.base;
        EXPECT_EQ(Curl({"--data", "pin=00000000", https + "/api/login"}).status, 401);
        const Reply ok = Curl({"--data", "pin=1234-5678", https + "/api/login"});
        EXPECT_EQ(ok.status, 200);
        EXPECT_NE(ok.headers.find("Set-Cookie: __Host-gibson_web="), std::string::npos) << ok.headers;
        EXPECT_NE(ok.headers.find("; Secure; HttpOnly; SameSite=Strict; Max-Age="), std::string::npos) << ok.headers;

        // Another site's page, or the page's own origin over plain http, is turned away.
        EXPECT_EQ(Curl({"-H", "Origin: https://evil.example", "--data", "pin=12345678", https + "/api/login"}).status, 400);
        EXPECT_EQ(Curl({"-H", "Origin: http://" + served.base, "--data", "pin=12345678", https + "/api/login"}).status, 400);
        EXPECT_EQ(Curl({"-H", "Origin: " + https, "--data", "pin=12345678", https + "/api/login"}).status, 200);
        // Without the cookie nothing is listed.
        EXPECT_EQ(Curl({https + "/api/sessions"}).status, 401);
        EXPECT_EQ(Curl({https + "/api/peers"}).status, 401);
    }

    TEST(WebServer, ServesPublishedPeersOnceLoggedIn)
    {
        Served served;
        ASSERT_NE(served.port, 0);
        const std::string https = "https://" + served.base;
        g_autofree char* cookieFile = g_build_filename(g_get_tmp_dir(), "gibson-web-test-cookies", nullptr);
        EXPECT_EQ(Curl({"--data", "pin=1234-5678", "-c", cookieFile, https + "/api/login"}).status, 200);
        const Reply empty = Curl({"-b", cookieFile, https + "/api/peers"});
        EXPECT_EQ(empty.status, 200);
        EXPECT_EQ(empty.body, "{\"peers\":[]}");
        served.server.SetPeersJson("{\"peers\":[{\"name\":\"studio\"}]}");
        const Reply board = Curl({"-b", cookieFile, https + "/api/peers"});
        EXPECT_EQ(board.status, 200);
        EXPECT_EQ(board.body, "{\"peers\":[{\"name\":\"studio\"}]}");
        g_remove(cookieFile);
    }

    TEST(WebServer, OffersNoWayToRunOrTypeAnything)
    {
        Served served;
        ASSERT_NE(served.port, 0);
        const std::string https = "https://" + served.base;
        g_autofree char* cookieFile = g_build_filename(g_get_tmp_dir(), "gibson-web-readonly-cookies", nullptr);
        EXPECT_EQ(Curl({"--data", "pin=1234-5678", "-c", cookieFile, https + "/api/login"}).status, 200);
        EXPECT_EQ(Curl({"-b", cookieFile, "-H", "Origin: " + https, "-X", "POST", https + "/api/new-session"}).status, 400);
        EXPECT_EQ(Curl({"-b", cookieFile, "-H", "Origin: " + https, "-H", "Upgrade: websocket", "-H", "Sec-WebSocket-Key: dGhlIHNhbXBsZSBub25jZQ==",
                          https + "/ws?session=gibson-cmd-1"})
                      .status,
            404);
        // A session's output is for the signed in, and only ours may be named.
        EXPECT_EQ(Curl({https + "/api/session?name=gibson-cmd-1"}).status, 401);
        EXPECT_EQ(Curl({"-b", cookieFile, https + "/api/session?name=mine"}).status, 400);
        g_remove(cookieFile);
    }

    TEST(WebServer, ServesTheSharedFolderOnceLoggedIn)
    {
        Served served;
        ASSERT_NE(served.port, 0);
        const std::string https = "https://" + served.base;
        EXPECT_EQ(Curl({https + "/api/files?path="}).status, 401);
        EXPECT_EQ(Curl({https + "/api/file?path=notes.txt"}).status, 401);

        g_autofree char* cookieFile = g_build_filename(g_get_tmp_dir(), "gibson-web-files-cookies", nullptr);
        EXPECT_EQ(Curl({"--data", "pin=1234-5678", "-c", cookieFile, https + "/api/login"}).status, 200);
        // No folder yet: 404.
        EXPECT_EQ(Curl({"-b", cookieFile, https + "/api/files?path="}).status, 404);

        g_autofree char* folder = g_dir_make_tmp("gibson-web-share-XXXXXX", nullptr);
        g_autofree char* file = g_build_filename(folder, "notes.txt", nullptr);
        // Larger than one piece of the download.
        const std::string content(200000, 'x');
        ASSERT_TRUE(g_file_set_contents(file, content.c_str(), static_cast<gssize>(content.size()), nullptr));
        served.server.SetFiles(
            [](const std::string& path, std::string& json, std::string&) {
                json = "{\"path\":\"\",\"entries\":[]}";
                return path.empty();
            },
            [&](const std::string& path, uint64_t& size, std::string&) {
                size = content.size();
                return path == "notes.txt" || path == "Icon.SVG" ? open(file, O_RDONLY) : -1;
            });
        EXPECT_EQ(Curl({"-b", cookieFile, https + "/api/files?path="}).status, 200);
        EXPECT_EQ(Curl({"-b", cookieFile, https + "/api/files?path=no"}).status, 404);
        const Reply got = Curl({"-b", cookieFile, https + "/api/file?path=notes.txt"});
        EXPECT_EQ(got.status, 200);
        EXPECT_EQ(got.body, content);
        EXPECT_NE(got.headers.find("filename=\"notes.txt\""), std::string::npos) << got.headers;
        EXPECT_EQ(Curl({"-b", cookieFile, https + "/api/file?path=other"}).status, 404);
        const Reply image = Curl({"-b", cookieFile, https + "/api/file?path=Icon.SVG"});
        EXPECT_NE(image.headers.find("Content-Type: image/svg+xml"), std::string::npos) << image.headers;
        EXPECT_NE(image.headers.find("Content-Disposition: attachment"), std::string::npos) << image.headers;
        g_remove(file);
        g_rmdir(folder);
        g_remove(cookieFile);
    }
}
