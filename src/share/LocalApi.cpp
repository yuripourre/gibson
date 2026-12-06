#include "LocalApi.h"

#include "Names.h"
#include "Wire.h"

#include <glib.h>
#include <glib/gstdio.h>

#ifndef _WIN32
#include <poll.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/un.h>
#include <unistd.h>

#include "PosixPort.h"
#endif

#include <cerrno>
#include <cstdio>
#include <map>
#include <variant>

namespace Gibson
{
    namespace
    {
        constexpr const char* SocketFolder = "gibson";
        constexpr const char* SocketName = "api.sock";
        constexpr const char* ShareSocketName = "share.sock";
        constexpr const char* PeersRequest = "PEERS";
#ifndef _WIN32
        constexpr mode_t PrivateSocketMode = 0600;
        constexpr mode_t PrivateFolderMode = 0700;
        constexpr int ListenBacklog = 4;
#endif
        constexpr int PollMs = 200;
        // A client gets this long to say what it wants, and to take the answer.
        constexpr int RequestTimeoutMs = 2000;
        constexpr int AnswerTimeoutMs = 5000;
        constexpr size_t MaxRequestBytes = 64;
        constexpr size_t MaxAnswerBytes = 1024 * 1024;
        constexpr size_t ReadBytes = 4096;
        constexpr int MaxPort = 65535;
        constexpr unsigned MaxLatinControl = 0x20;
        constexpr int HexBase = 16;

#ifndef _WIN32
        bool MakeAddress(const std::string& path, sockaddr_un& address)
        {
            address = {};
            address.sun_family = AF_UNIX;
            if (path.size() >= sizeof(address.sun_path))
            {
                return false;
            }
            std::copy(path.begin(), path.end(), address.sun_path);
            return true;
        }
#endif

        class FlatJson
        {
        public:
            explicit FlatJson(std::string_view text)
                : m_text{text}
            {
            }

            std::optional<std::map<std::string, JsonValue>> Object()
            {
                std::map<std::string, JsonValue> object;
                if (!Take('{'))
                {
                    return std::nullopt;
                }
                if (Take('}'))
                {
                    return End() ? std::optional{object} : std::nullopt;
                }
                do
                {
                    std::string key;
                    JsonValue value;
                    if (!String(key) || !Take(':') || !Value(value))
                    {
                        return std::nullopt;
                    }
                    object[key] = std::move(value);
                } while (Take(','));
                if (!Take('}') || !End())
                {
                    return std::nullopt;
                }
                return object;
            }

        private:
            void Space()
            {
                while (m_at < m_text.size() && (m_text[m_at] == ' ' || m_text[m_at] == '\t' || m_text[m_at] == '\r' || m_text[m_at] == '\n'))
                {
                    ++m_at;
                }
            }

            bool Take(char c)
            {
                Space();
                if (m_at < m_text.size() && m_text[m_at] == c)
                {
                    ++m_at;
                    return true;
                }
                return false;
            }

            bool End()
            {
                Space();
                return m_at == m_text.size();
            }

            bool Word(std::string_view word)
            {
                if (m_text.substr(m_at, word.size()) == word)
                {
                    m_at += word.size();
                    return true;
                }
                return false;
            }

            bool Value(JsonValue& value)
            {
                Space();
                if (m_at >= m_text.size())
                {
                    return false;
                }
                const char c = m_text[m_at];
                if (c == '"')
                {
                    std::string text;
                    if (!String(text))
                    {
                        return false;
                    }
                    value = std::move(text);
                    return true;
                }
                if (Word("true") || Word("false"))
                {
                    value = c == 't';
                    return true;
                }
                const size_t start = m_at;
                while (m_at < m_text.size() && (g_ascii_isdigit(m_text[m_at]) || m_text[m_at] == '-' || m_text[m_at] == '.' ||
                                                   m_text[m_at] == 'e' || m_text[m_at] == 'E' || m_text[m_at] == '+'))
                {
                    ++m_at;
                }
                if (m_at == start)
                {
                    return false;
                }
                const std::string number(m_text.substr(start, m_at - start));
                char* end = nullptr;
                value = g_ascii_strtod(number.c_str(), &end);
                return end != nullptr && *end == '\0';
            }

            bool Hex4(unsigned& code)
            {
                if (m_at + 4 > m_text.size())
                {
                    return false;
                }
                code = 0;
                for (int i = 0; i < 4; ++i)
                {
                    const int digit = g_ascii_xdigit_value(m_text[m_at++]);
                    if (digit < 0)
                    {
                        return false;
                    }
                    code = code * HexBase + static_cast<unsigned>(digit);
                }
                return true;
            }

            bool String(std::string& out)
            {
                if (!Take('"'))
                {
                    return false;
                }
                while (m_at < m_text.size())
                {
                    const char c = m_text[m_at++];
                    if (c == '"')
                    {
                        return true;
                    }
                    if (c != '\\')
                    {
                        out += c;
                        continue;
                    }
                    if (m_at >= m_text.size())
                    {
                        return false;
                    }
                    const char escaped = m_text[m_at++];
                    switch (escaped)
                    {
                    case '"':
                    case '\\':
                    case '/':
                        out += escaped;
                        break;
                    case 'b':
                        out += '\b';
                        break;
                    case 'f':
                        out += '\f';
                        break;
                    case 'n':
                        out += '\n';
                        break;
                    case 'r':
                        out += '\r';
                        break;
                    case 't':
                        out += '\t';
                        break;
                    case 'u':
                    {
                        unsigned code = 0;
                        if (!Hex4(code))
                        {
                            return false;
                        }
                        // A surrogate pair is one character in two escapes.
                        if (code >= 0xD800 && code <= 0xDBFF)
                        {
                            unsigned low = 0;
                            if (!Word("\\u") || !Hex4(low) || low < 0xDC00 || low > 0xDFFF)
                            {
                                return false;
                            }
                            code = 0x10000 + ((code - 0xD800) << 10) + (low - 0xDC00);
                        }
                        char utf8[8];
                        const int length = g_unichar_to_utf8(code, utf8);
                        out.append(utf8, static_cast<size_t>(length));
                        break;
                    }
                    default:
                        return false;
                    }
                }
                return false;
            }

            std::string_view m_text;
            size_t m_at{};
        };
    }

    std::optional<std::map<std::string, JsonValue>> ParseFlatJson(std::string_view text)
    {
        return FlatJson(text).Object();
    }

    std::vector<ApiPeer> ApiPeersOf(const std::vector<PeerView>& views)
    {
        std::vector<ApiPeer> peers;
        for (const PeerView& view : views)
        {
            if (view.self || !view.paired)
            {
                continue;
            }
            peers.push_back({view.name, view.fingerprint, view.state == PeerState::Online, view.address, view.address.empty() ? uint16_t{0} : view.port, view.user});
        }
        return peers;
    }

    std::string JsonString(std::string_view text)
    {
        std::string out = "\"";
        for (const char c : text)
        {
            const unsigned char byte = static_cast<unsigned char>(c);
            if (c == '"' || c == '\\')
            {
                out += '\\';
                out += c;
            }
            else if (byte < MaxLatinControl)
            {
                char escaped[8];
                std::snprintf(escaped, sizeof(escaped), "\\u%04x", byte);
                out += escaped;
            }
            else
            {
                out += c;
            }
        }
        return out + "\"";
    }

    std::string EncodeApiPeer(const ApiPeer& peer)
    {
        return "{\"name\":" + JsonString(SanitizeText(peer.name, MaxPeerNameBytes)) + ",\"fingerprint\":" + JsonString(peer.fingerprint) +
               ",\"online\":" + (peer.online ? "true" : "false") + ",\"address\":" + JsonString(peer.address) +
               ",\"port\":" + std::to_string(peer.port) + ",\"user\":" + JsonString(peer.user) + "}";
    }

    std::optional<ApiPeer> ParseApiPeer(std::string_view line)
    {
        const auto object = ParseFlatJson(line);
        if (!object)
        {
            return std::nullopt;
        }
        auto text = [&](const char* key) -> const std::string* {
            const auto found = object->find(key);
            return found != object->end() ? std::get_if<std::string>(&found->second) : nullptr;
        };
        const std::string* name = text("name");
        const std::string* fingerprint = text("fingerprint");
        const std::string* address = text("address");
        const auto online = object->find("online");
        const auto port = object->find("port");
        if (!name || !fingerprint || !ValidFingerprint(*fingerprint) || !address || online == object->end() ||
            !std::holds_alternative<bool>(online->second) || port == object->end() || !std::holds_alternative<double>(port->second))
        {
            return std::nullopt;
        }
        const double number = std::get<double>(port->second);
        if (number < 0 || number > MaxPort || number != static_cast<double>(static_cast<int>(number)))
        {
            return std::nullopt;
        }
        const std::string* user = text("user");
        return ApiPeer{*name, *fingerprint, std::get<bool>(online->second), *address, static_cast<uint16_t>(number), user ? *user : std::string()};
    }

    std::optional<std::string> AnswerApi(std::string_view request, const std::vector<ApiPeer>& peers)
    {
        if (request != PeersRequest)
        {
            return std::nullopt;
        }
        std::string answer;
        for (const ApiPeer& peer : peers)
        {
            answer += EncodeApiPeer(peer) + "\n";
        }
        return answer + "\n";
    }

    std::string ShareSocketPath()
    {
        g_autofree char* path = g_build_filename(g_get_user_runtime_dir(), SocketFolder, ShareSocketName, nullptr);
        return path;
    }

    std::string ApiSocketPath()
    {
        g_autofree char* path = g_build_filename(g_get_user_runtime_dir(), SocketFolder, SocketName, nullptr);
        return path;
    }

#ifndef _WIN32
    int ListenPrivate(const std::string& path)
    {
        sockaddr_un address{};
        if (!MakeAddress(path, address))
        {
            return -1;
        }
        g_autofree char* folder = g_path_get_dirname(path.c_str());
        g_mkdir_with_parents(folder, PrivateFolderMode);
        unlink(path.c_str());
        const int fd = SocketCloseOnExec(AF_UNIX, SOCK_STREAM, 0);
        if (fd < 0)
        {
            return -1;
        }
        // Private from the moment it exists.
        const mode_t before = umask(~PrivateSocketMode & 0777);
        const int bound = bind(fd, reinterpret_cast<sockaddr*>(&address), sizeof(address));
        umask(before);
        if (bound != 0 || listen(fd, ListenBacklog) != 0)
        {
            close(fd);
            return -1;
        }
        chmod(path.c_str(), PrivateSocketMode);
        return fd;
    }

    int ConnectLocal(const std::string& path)
    {
        sockaddr_un address{};
        if (!MakeAddress(path, address))
        {
            return -1;
        }
        const int fd = SocketCloseOnExec(AF_UNIX, SOCK_STREAM, 0);
        if (fd >= 0 && connect(fd, reinterpret_cast<sockaddr*>(&address), sizeof(address)) != 0)
        {
            close(fd);
            return -1;
        }
        return fd;
    }

    bool FromThisUser(int fd)
    {
        return PeerIsThisUser(fd);
    }

    bool SendAllFd(int fd, std::string_view bytes)
    {
        size_t done = 0;
        while (done < bytes.size())
        {
            const ssize_t put = send(fd, bytes.data() + done, bytes.size() - done, MSG_NOSIGNAL);
            if (put < 0 && errno == EINTR)
            {
                continue;
            }
            if (put <= 0)
            {
                return false;
            }
            done += static_cast<size_t>(put);
        }
        return true;
    }

    int WaitLocal(int fd, int timeoutMs)
    {
        pollfd wait{fd, POLLIN, 0};
        return poll(&wait, 1, timeoutMs);
    }

    int AcceptLocal(int listener)
    {
        return AcceptCloseOnExec(listener);
    }

    int ReadLocal(int fd, char* buffer, size_t length)
    {
        return static_cast<int>(read(fd, buffer, length));
    }

    void CloseLocal(int fd)
    {
        if (fd >= 0)
        {
            close(fd);
        }
    }

    void ShutdownLocal(int fd)
    {
        shutdown(fd, SHUT_RDWR);
    }

    void UnlinkLocal(const std::string& path)
    {
        unlink(path.c_str());
    }
#endif

    bool LocalApi::Start(const std::string& path, PeersSource peers)
    {
        Stop();
        m_listener = ListenPrivate(path);
        if (m_listener < 0)
        {
            return false;
        }
        m_path = path;
        m_peers = std::move(peers);
        m_stop = false;
        m_thread = std::thread([this] { Serve(); });
        return true;
    }

    void LocalApi::Stop()
    {
        m_stop = true;
        if (m_thread.joinable())
        {
            m_thread.join();
        }
        if (m_listener >= 0)
        {
            CloseLocal(m_listener);
            m_listener = -1;
            UnlinkLocal(m_path);
        }
    }

    void LocalApi::Serve()
    {
        while (!m_stop)
        {
            if (WaitLocal(m_listener, PollMs) <= 0)
            {
                continue;
            }
            const int fd = AcceptLocal(m_listener);
            if (fd < 0)
            {
                continue;
            }
            // One client at a time is plenty: each takes a moment.
            if (FromThisUser(fd))
            {
                Answer(fd);
            }
            if (fd != m_listener)
            {
                CloseLocal(fd);
            }
        }
    }

    void LocalApi::Answer(int fd) const
    {
        std::string request;
        char buffer[MaxRequestBytes];
        for (int waited = 0; waited < RequestTimeoutMs && request.find('\n') == std::string::npos && request.size() <= MaxRequestBytes;
             waited += PollMs)
        {
            if (WaitLocal(fd, PollMs) <= 0)
            {
                continue;
            }
            const int got = ReadLocal(fd, buffer, sizeof(buffer));
            if (got <= 0)
            {
                return;
            }
            request.append(buffer, static_cast<size_t>(got));
        }
        const size_t newline = request.find('\n');
        if (newline == std::string::npos)
        {
            return;
        }
        const std::optional<std::vector<ApiPeer>> peers = m_peers ? m_peers() : std::nullopt;
        const std::optional<std::string> answer = peers ? AnswerApi(std::string_view(request).substr(0, newline), *peers) : std::nullopt;
        if (answer)
        {
            // A client that stops reading does not hold the socket up for long.
#ifndef _WIN32
            timeval timeout{AnswerTimeoutMs / 1000, 0};
            setsockopt(fd, SOL_SOCKET, SO_SNDTIMEO, &timeout, sizeof(timeout));
#endif
            SendAllFd(fd, *answer);
        }
    }

    bool AskPeers(const std::string& path, std::vector<ApiPeer>& peers, std::string& error)
    {
        peers.clear();
        const int fd = ConnectLocal(path);
        if (fd < 0)
        {
            error = "Gibson is not running (or not sharing): nothing answers on " + path + ".";
            return false;
        }
        std::string answer;
        bool ended = false;
        if (SendAllFd(fd, std::string(PeersRequest) + "\n"))
        {
            char buffer[ReadBytes];
            while (!ended && answer.size() <= MaxAnswerBytes)
            {
                if (WaitLocal(fd, AnswerTimeoutMs) <= 0)
                {
                    break;
                }
                const int got = ReadLocal(fd, buffer, sizeof(buffer));
                if (got <= 0)
                {
                    break;
                }
                answer.append(buffer, static_cast<size_t>(got));
                // The answer ends with an empty line.
                ended = answer == "\n" || (answer.size() >= 2 && answer.compare(answer.size() - 2, 2, "\n\n") == 0);
            }
        }
        CloseLocal(fd);
        if (!ended)
        {
            error = "Gibson did not answer on " + path + ".";
            return false;
        }
        size_t start = 0;
        while (start < answer.size())
        {
            const size_t newline = answer.find('\n', start);
            const std::string_view line = std::string_view(answer).substr(start, newline - start);
            start = newline + 1;
            if (line.empty())
            {
                break;
            }
            if (const std::optional<ApiPeer> peer = ParseApiPeer(line))
            {
                peers.push_back(*peer);
            }
        }
        return true;
    }
}
