#include "Channel.h"

#include "Names.h"

#include <algorithm>
#include <chrono>
#include <condition_variable>
#include <cstring>
#include <set>
#include <thread>

namespace Gibson
{
    namespace
    {
        constexpr int WatchdogTickMs = 500;
        constexpr size_t MaxAddressChars = 64;
        constexpr const char* ViaVerb = "VIA";
        constexpr const char* IdVerb = "ID";

        // Ends the connections whose reads and writes wait too long. The timeouts
        // are in Channel's own words, so the same rules hold whatever carries the bytes.
        class Watchdog
        {
        public:
            static Watchdog& Instance()
            {
                static Watchdog watchdog;
                return watchdog;
            }

            void Add(Channel* channel)
            {
                std::lock_guard lock(m_mutex);
                m_channels.insert(channel);
                if (!m_thread.joinable())
                {
                    m_thread = std::thread([this] { Run(); });
                }
            }

            void Remove(Channel* channel)
            {
                std::lock_guard lock(m_mutex);
                m_channels.erase(channel);
            }

        private:
            Watchdog() = default;
            ~Watchdog()
            {
                {
                    std::lock_guard lock(m_mutex);
                    m_stop = true;
                }
                m_wake.notify_all();
                if (m_thread.joinable())
                {
                    m_thread.join();
                }
            }

            void Run()
            {
                std::unique_lock lock(m_mutex);
                while (!m_stop)
                {
                    m_wake.wait_for(lock, std::chrono::milliseconds(WatchdogTickMs));
                    const int64_t now = g_get_monotonic_time();
                    for (Channel* channel : m_channels)
                    {
                        if (channel->Expired(now))
                        {
                            channel->Close();
                        }
                    }
                }
            }

            std::mutex m_mutex;
            std::condition_variable m_wake;
            std::set<Channel*> m_channels;
            bool m_stop{};
            std::thread m_thread;
        };

        // An address as the bridge reports it: text an IP address is made of, and nothing else.
        std::string SafeAddress(const std::string& text)
        {
            if (text.empty() || text.size() > MaxAddressChars)
            {
                return {};
            }
            for (const char c : text)
            {
                const bool ok = (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F') || c == '.' || c == ':';
                if (!ok)
                {
                    return {};
                }
            }
            return text;
        }
    }

    Channel::Channel(std::unique_ptr<Transport> transport, std::string peerFingerprint, std::string peerAddress)
        : m_transport{std::move(transport)}
        , m_peer{std::move(peerFingerprint)}
        , m_address{std::move(peerAddress)}
    {
        Watchdog::Instance().Add(this);
    }

    Channel::~Channel()
    {
        Watchdog::Instance().Remove(this);
        Close();
    }

    bool Channel::Expired(int64_t nowUs) const
    {
        const int64_t since = m_busySince;
        if (since == 0)
        {
            return false;
        }
        const int64_t deadline = m_readDeadline;
        if (deadline != 0 && nowUs > deadline)
        {
            return true;
        }
        const int timeout = m_timeout;
        return timeout > 0 && nowUs - since > static_cast<int64_t>(timeout) * G_USEC_PER_SEC;
    }

    void Channel::SetTimeout(int seconds)
    {
        m_timeout = seconds;
    }

    void Channel::SetIdleForever()
    {
        SetTimeout(0);
    }

    void Channel::Close()
    {
        if (m_closed.exchange(true))
        {
            return;
        }
        // Shutting it down wakes a read blocked in another thread.
        m_transport->Shutdown();
    }

    bool Channel::ReadExactly(char* buffer, size_t length)
    {
        size_t got = 0;
        while (got < length)
        {
            if (m_closed)
            {
                return false;
            }
            const int64_t deadline = m_readDeadline;
            if (deadline != 0 && g_get_monotonic_time() > deadline)
            {
                return false;
            }
            m_busySince = g_get_monotonic_time();
            const long piece = m_transport->Read(buffer + got, length - got);
            m_busySince = 0;
            if (piece <= 0)
            {
                return false;
            }
            got += static_cast<size_t>(piece);
        }
        return !m_closed;
    }

    bool Channel::WriteAll(const char* data, size_t length)
    {
        std::lock_guard lock(m_write);
        if (m_closed)
        {
            return false;
        }
        m_busySince = g_get_monotonic_time();
        const bool ok = m_transport->Write(data, length);
        m_busySince = 0;
        return ok;
    }

    bool Channel::ReadFrame(Fields& fields)
    {
        unsigned char header[4];
        if (!ReadExactly(reinterpret_cast<char*>(header), sizeof(header)))
        {
            return false;
        }
        const std::optional<size_t> length = FrameLength(header);
        if (!length)
        {
            return false;
        }
        std::string payload(*length, '\0');
        if (*length > 0 && !ReadExactly(payload.data(), *length))
        {
            return false;
        }
        if (static_cast<size_t>(std::count(payload.begin(), payload.end(), '\n')) >= MaxFrameFields)
        {
            return false;
        }
        fields = ParseFields(payload);
        return true;
    }

    bool Channel::WriteFrame(const Fields& fields)
    {
        const std::string frame = EncodeFrame(fields);
        return WriteAll(frame.data(), frame.size());
    }

    Fields Channel::Hello(const Identity& identity)
    {
        return {IdVerb, identity.Fingerprint(), SanitizeText(identity.Name(), MaxPeerNameBytes), ValidSshAccount(identity.User()) ? identity.User() : std::string()};
    }

    // The name and account the other end gave, when it gave them (an older frame has the id alone).
    void Channel::Learn(const Fields& hello)
    {
        m_name = hello.size() > 2 ? SanitizeText(hello[2], MaxPeerNameBytes) : std::string();
        m_user = hello.size() > 3 && ValidSshAccount(hello[3]) ? hello[3] : std::string();
    }

    std::unique_ptr<Channel> Channel::Accept(std::unique_ptr<Transport> transport, const Identity& identity)
    {
        // The channel exists from the start so its timeouts hold during the handshake.
        std::unique_ptr<Channel> channel(new Channel(std::move(transport), {}, {}));
        channel->SetTimeout(HandshakeTimeoutSeconds);
        Fields via, hello;
        if (!channel->ReadFrame(via) || via.size() != 2 || via[0] != ViaVerb)
        {
            return nullptr;
        }
        if (!channel->ReadFrame(hello) || hello.size() < 2 || hello.size() > 4 || hello[0] != IdVerb || !ValidFingerprint(hello[1]))
        {
            return nullptr;
        }
        if (!channel->WriteFrame(Hello(identity)))
        {
            return nullptr;
        }
        channel->m_peer = hello[1];
        channel->Learn(hello);
        channel->m_address = SafeAddress(via[1]);
        channel->SetTimeout(IdleTimeoutSeconds);
        return channel;
    }

    std::unique_ptr<Channel> Channel::Connect(const std::string& address, uint16_t port, const std::string& user, const Identity& identity,
        const std::string& expected, std::string& error)
    {
        return Dial(address, port, user, identity, expected, true, error);
    }

    std::unique_ptr<Channel> Channel::ConnectUnpinned(const std::string& address, uint16_t port, const std::string& user, const Identity& identity,
        std::string& error)
    {
        return Dial(address, port, user, identity, {}, false, error);
    }

    std::unique_ptr<Channel> Channel::Dial(const std::string& address, uint16_t port, const std::string& user, const Identity& identity,
        const std::string& expected, bool pinned, std::string& error)
    {
        const SshPeer target{address, port, user};
        std::unique_ptr<SshTransport> ssh = SshTransport::Start(target, error);
        if (!ssh)
        {
            return nullptr;
        }
        SshTransport* raw = ssh.get();
        std::unique_ptr<Channel> channel(new Channel(std::move(ssh), {}, address));
        // ssh has the connect timeout of its own; this is for a login that never answers.
        channel->SetTimeout(HandshakeTimeoutSeconds * 2);
        Fields reply;
        if (!channel->WriteFrame(Hello(identity)) || !channel->ReadFrame(reply) || reply.size() < 2 || reply.size() > 4 || reply[0] != IdVerb ||
            !ValidFingerprint(reply[1]))
        {
            error = DescribeSshFailure(raw->Diagnose(), target);
            return nullptr;
        }
        if (pinned && reply[1] != expected)
        {
            error = "a different computer answers at " + address;
            return nullptr;
        }
        channel->m_peer = reply[1];
        channel->Learn(reply);
        channel->SetTimeout(IdleTimeoutSeconds);
        return channel;
    }
}
