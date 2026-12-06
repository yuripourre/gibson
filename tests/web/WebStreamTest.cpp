#include "WebStream.h"

#include "WebCertificate.h"

#include <gtest/gtest.h>
#include <sys/socket.h>
#include <unistd.h>

#include <chrono>
#include <thread>

namespace Gibson
{
    namespace
    {
        // A connected pair of socket connections, as the server's listener would hand one over.
        struct Pair
        {
            GSocketConnection* server{};
            GSocketConnection* client{};

            Pair()
            {
                int fds[2];
                EXPECT_EQ(socketpair(AF_UNIX, SOCK_STREAM, 0, fds), 0);
                GSocket* a = g_socket_new_from_fd(fds[0], nullptr);
                GSocket* b = g_socket_new_from_fd(fds[1], nullptr);
                server = g_socket_connection_factory_create_connection(a);
                client = g_socket_connection_factory_create_connection(b);
                g_object_unref(a);
                g_object_unref(b);
            }
            ~Pair()
            {
                g_clear_object(&server);
                g_clear_object(&client);
            }
        };

        GTlsCertificate* MakeCertificate()
        {
            std::string certPem, keyPem;
            EXPECT_TRUE(WebCertificate::Generate(certPem, keyPem));
            const std::string both = certPem + keyPem;
            return g_tls_certificate_new_from_pem(both.c_str(), static_cast<gssize>(both.size()), nullptr);
        }

        gboolean AcceptAny(GTlsConnection*, GTlsCertificate*, GTlsCertificateFlags, gpointer)
        {
            return TRUE;
        }

        // A browser's side: TLS over `connection`, trusting the certificate as a user would.
        GIOStream* ClientHandshake(GSocketConnection* connection)
        {
            GIOStream* tls = g_tls_client_connection_new(G_IO_STREAM(connection), nullptr, nullptr);
            if (tls == nullptr)
            {
                return nullptr;
            }
            g_signal_connect(tls, "accept-certificate", G_CALLBACK(AcceptAny), nullptr);
            if (!g_tls_connection_handshake(G_TLS_CONNECTION(tls), nullptr, nullptr))
            {
                g_object_unref(tls);
                return nullptr;
            }
            return tls;
        }

        std::string ClientRead(GIOStream* tls, size_t want)
        {
            std::string out(want, '\0');
            gsize got = 0;
            g_input_stream_read_all(g_io_stream_get_input_stream(tls), out.data(), want, &got, nullptr, nullptr);
            out.resize(got);
            return out;
        }
    }

    TEST(WebStream, ShakesHandsAndCarriesBytesBothWays)
    {
        GTlsCertificate* certificate = MakeCertificate();
        ASSERT_NE(certificate, nullptr);
        Pair pair;
        GIOStream* client = nullptr;
        std::thread browser([&] { client = ClientHandshake(pair.client); });
        auto stream = WebStream::Accept(pair.server, certificate, 5000, 5000);
        browser.join();
        ASSERT_NE(stream, nullptr);
        ASSERT_NE(client, nullptr);

        const std::string hello = "GET / HTTP/1.1\r\nHost: pc:47616\r\n\r\n";
        gsize written = 0;
        ASSERT_TRUE(g_output_stream_write_all(g_io_stream_get_output_stream(client), hello.data(), hello.size(), &written, nullptr, nullptr));
        std::string received;
        for (int i = 0; i < 50 && received.size() < hello.size(); ++i)
        {
            stream->ReceiveSome(received, 100);
        }
        EXPECT_EQ(received, hello);
        EXPECT_FALSE(stream->Closed());

        const std::string answer(100000, 'x');
        EXPECT_TRUE(stream->SendAll(answer));
        EXPECT_EQ(ClientRead(client, answer.size()), answer);

        // Nothing waiting: it gives up after the timeout, still open.
        std::string nothing;
        EXPECT_FALSE(stream->ReceiveSome(nothing, 50));
        EXPECT_FALSE(stream->Closed());

        g_io_stream_close(client, nullptr, nullptr);
        for (int i = 0; i < 50 && !stream->Closed(); ++i)
        {
            stream->ReceiveSome(nothing, 100);
        }
        EXPECT_TRUE(stream->Closed());
        EXPECT_FALSE(stream->SendAll("late"));
        g_object_unref(client);
        g_object_unref(certificate);
    }

    TEST(WebStream, GivesUpOnAHandshakeThatNeverComes)
    {
        GTlsCertificate* certificate = MakeCertificate();
        ASSERT_NE(certificate, nullptr);
        Pair pair;
        // One byte of a handshake record, then silence: a client holding the thread.
        const char start = static_cast<char>(TlsHandshakeByte);
        ASSERT_EQ(write(g_socket_get_fd(g_socket_connection_get_socket(pair.client)), &start, 1), 1);
        const auto began = std::chrono::steady_clock::now();
        const auto stream = WebStream::Accept(pair.server, certificate, 300, 5000);
        const auto took = std::chrono::steady_clock::now() - began;
        EXPECT_EQ(stream, nullptr);
        EXPECT_LT(took, std::chrono::seconds(3));
        g_object_unref(certificate);
    }

    TEST(WebStream, RefusesPlainTextAsAHandshake)
    {
        GTlsCertificate* certificate = MakeCertificate();
        ASSERT_NE(certificate, nullptr);
        Pair pair;
        const std::string plain = "GET / HTTP/1.1\r\nHost: pc\r\n\r\n";
        ASSERT_EQ(write(g_socket_get_fd(g_socket_connection_get_socket(pair.client)), plain.data(), plain.size()),
            static_cast<ssize_t>(plain.size()));
        EXPECT_EQ(WebStream::Accept(pair.server, certificate, 2000, 2000), nullptr);
        EXPECT_EQ(WebStream::Accept(pair.server, nullptr, 2000, 2000), nullptr);
        g_object_unref(certificate);
    }
}
