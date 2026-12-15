#include "SftpClient.h"

#include <glib.h>

#include <algorithm>
#include <cstring>

namespace Gibson
{
    namespace
    {
        constexpr uint8_t FxpInit = 1;
        constexpr uint8_t FxpVersion = 2;
        constexpr uint8_t FxpOpen = 3;
        constexpr uint8_t FxpClose = 4;
        constexpr uint8_t FxpRead = 5;
        constexpr uint8_t FxpOpendir = 11;
        constexpr uint8_t FxpReaddir = 12;
        constexpr uint8_t FxpStatus = 101;
        constexpr uint8_t FxpHandle = 102;
        constexpr uint8_t FxpData = 103;
        constexpr uint8_t FxpName = 104;

        constexpr uint32_t FxOk = 0;
        constexpr uint32_t FxEof = 1;

        constexpr uint32_t AttrSize = 0x00000001;
        constexpr uint32_t AttrUidGid = 0x00000002;
        constexpr uint32_t AttrPermissions = 0x00000004;
        constexpr uint32_t AttrAcModTime = 0x00000008;
        constexpr uint32_t AttrExtended = 0x80000000;

        constexpr uint32_t FxfRead = 0x00000001;
        constexpr uint32_t SFtpVersion = 3;
        constexpr uint32_t SIfDir = 0040000;
        constexpr uint32_t ReadChunk = 32 * 1024;
        constexpr size_t MaxPacketBytes = 1024 * 1024;

        void PutU32(std::string& out, uint32_t value)
        {
            out.push_back(static_cast<char>((value >> 24) & 0xff));
            out.push_back(static_cast<char>((value >> 16) & 0xff));
            out.push_back(static_cast<char>((value >> 8) & 0xff));
            out.push_back(static_cast<char>(value & 0xff));
        }

        void PutU64(std::string& out, uint64_t value)
        {
            PutU32(out, static_cast<uint32_t>(value >> 32));
            PutU32(out, static_cast<uint32_t>(value & 0xffffffffu));
        }

        void PutString(std::string& out, std::string_view text)
        {
            PutU32(out, static_cast<uint32_t>(text.size()));
            out.append(text);
        }

        bool TakeU32(std::string_view& in, uint32_t& value)
        {
            if (in.size() < 4)
            {
                return false;
            }
            value = (static_cast<uint32_t>(static_cast<unsigned char>(in[0])) << 24) |
                (static_cast<uint32_t>(static_cast<unsigned char>(in[1])) << 16) |
                (static_cast<uint32_t>(static_cast<unsigned char>(in[2])) << 8) |
                static_cast<uint32_t>(static_cast<unsigned char>(in[3]));
            in.remove_prefix(4);
            return true;
        }

        bool TakeU64(std::string_view& in, uint64_t& value)
        {
            uint32_t high = 0;
            uint32_t low = 0;
            if (!TakeU32(in, high) || !TakeU32(in, low))
            {
                return false;
            }
            value = (static_cast<uint64_t>(high) << 32) | low;
            return true;
        }

        bool TakeString(std::string_view& in, std::string& value)
        {
            uint32_t length = 0;
            if (!TakeU32(in, length) || in.size() < length)
            {
                return false;
            }
            value.assign(in.data(), length);
            in.remove_prefix(length);
            return true;
        }

        bool ReadAttrs(std::string_view& in, bool& directory, uint64_t& size, double& mtime)
        {
            directory = false;
            size = 0;
            mtime = 0;
            uint32_t flags = 0;
            if (!TakeU32(in, flags))
            {
                return false;
            }
            if (flags & AttrSize)
            {
                if (!TakeU64(in, size))
                {
                    return false;
                }
            }
            if (flags & AttrUidGid)
            {
                uint32_t uid = 0;
                uint32_t gid = 0;
                if (!TakeU32(in, uid) || !TakeU32(in, gid))
                {
                    return false;
                }
            }
            if (flags & AttrPermissions)
            {
                uint32_t mode = 0;
                if (!TakeU32(in, mode))
                {
                    return false;
                }
                directory = (mode & SIfDir) == SIfDir;
            }
            if (flags & AttrAcModTime)
            {
                uint32_t atime = 0;
                uint32_t mod = 0;
                if (!TakeU32(in, atime) || !TakeU32(in, mod))
                {
                    return false;
                }
                mtime = mod;
            }
            if (flags & AttrExtended)
            {
                uint32_t count = 0;
                if (!TakeU32(in, count))
                {
                    return false;
                }
                for (uint32_t i = 0; i < count; ++i)
                {
                    std::string key;
                    std::string val;
                    if (!TakeString(in, key) || !TakeString(in, val))
                    {
                        return false;
                    }
                }
            }
            return true;
        }

        class Session
        {
        public:
            Session(std::unique_ptr<SshTransport> transport, SshPeer peer)
                : m_transport{std::move(transport)}
                , m_peer{std::move(peer)}
            {
            }

            bool Handshake(std::string& error)
            {
                std::string init;
                init.push_back(static_cast<char>(FxpInit));
                PutU32(init, SFtpVersion);
                if (!SendPacket(init))
                {
                    error = Fail("cannot start SFTP");
                    return false;
                }
                std::string packet;
                if (!RecvPacket(packet) || packet.empty() || static_cast<uint8_t>(packet[0]) != FxpVersion)
                {
                    error = Fail("that computer did not start SFTP");
                    return false;
                }
                return true;
            }

            bool List(const std::string& path, std::vector<SftpEntry>& entries, std::string& error)
            {
                const uint32_t openId = NextId();
                std::string open;
                open.push_back(static_cast<char>(FxpOpendir));
                PutU32(open, openId);
                PutString(open, path);
                if (!SendPacket(open))
                {
                    error = Fail("cannot open the folder");
                    return false;
                }
                std::string handle;
                if (!ExpectHandle(openId, handle, error))
                {
                    return false;
                }
                while (entries.size() < static_cast<size_t>(MaxSftpListItems))
                {
                    const uint32_t readId = NextId();
                    std::string read;
                    read.push_back(static_cast<char>(FxpReaddir));
                    PutU32(read, readId);
                    PutString(read, handle);
                    if (!SendPacket(read))
                    {
                        error = Fail("cannot read the folder");
                        CloseHandle(handle);
                        return false;
                    }
                    std::string packet;
                    if (!RecvPacket(packet) || packet.empty())
                    {
                        error = Fail("cannot read the folder");
                        CloseHandle(handle);
                        return false;
                    }
                    const uint8_t type = static_cast<uint8_t>(packet[0]);
                    std::string_view body(packet.data() + 1, packet.size() - 1);
                    uint32_t id = 0;
                    if (!TakeU32(body, id) || id != readId)
                    {
                        error = Fail("bad SFTP reply");
                        CloseHandle(handle);
                        return false;
                    }
                    if (type == FxpStatus)
                    {
                        uint32_t code = 0;
                        if (!TakeU32(body, code))
                        {
                            error = Fail("bad SFTP reply");
                            CloseHandle(handle);
                            return false;
                        }
                        if (code == FxEof)
                        {
                            break;
                        }
                        std::string message;
                        TakeString(body, message);
                        error = message.empty() ? Fail("cannot list the folder") : message;
                        CloseHandle(handle);
                        return false;
                    }
                    if (type != FxpName)
                    {
                        error = Fail("bad SFTP reply");
                        CloseHandle(handle);
                        return false;
                    }
                    uint32_t count = 0;
                    if (!TakeU32(body, count))
                    {
                        error = Fail("bad SFTP reply");
                        CloseHandle(handle);
                        return false;
                    }
                    for (uint32_t i = 0; i < count && entries.size() < static_cast<size_t>(MaxSftpListItems); ++i)
                    {
                        std::string name;
                        std::string longname;
                        if (!TakeString(body, name) || !TakeString(body, longname))
                        {
                            error = Fail("bad SFTP reply");
                            CloseHandle(handle);
                            return false;
                        }
                        SftpEntry entry;
                        entry.name = std::move(name);
                        if (!ReadAttrs(body, entry.directory, entry.size, entry.mtime))
                        {
                            error = Fail("bad SFTP reply");
                            CloseHandle(handle);
                            return false;
                        }
                        if (entry.name == "." || entry.name == ".." || entry.name.empty() || entry.name.find('\0') != std::string::npos)
                        {
                            continue;
                        }
                        entries.push_back(std::move(entry));
                    }
                }
                CloseHandle(handle);
                std::sort(entries.begin(), entries.end(), [](const SftpEntry& a, const SftpEntry& b) {
                    if (a.directory != b.directory)
                    {
                        return a.directory && !b.directory;
                    }
                    return g_utf8_collate(a.name.c_str(), b.name.c_str()) < 0;
                });
                return true;
            }

            bool ReadFile(const std::string& path, std::string& bytes, std::string& error)
            {
                const uint32_t openId = NextId();
                std::string open;
                open.push_back(static_cast<char>(FxpOpen));
                PutU32(open, openId);
                PutString(open, path);
                PutU32(open, FxfRead);
                PutU32(open, 0); // empty attrs
                if (!SendPacket(open))
                {
                    error = Fail("cannot open the file");
                    return false;
                }
                std::string handle;
                if (!ExpectHandle(openId, handle, error))
                {
                    return false;
                }
                bytes.clear();
                uint64_t offset = 0;
                while (bytes.size() < MaxSftpDownloadBytes)
                {
                    const uint32_t readId = NextId();
                    const uint32_t want = static_cast<uint32_t>(
                        std::min<uint64_t>(ReadChunk, MaxSftpDownloadBytes - bytes.size()));
                    std::string read;
                    read.push_back(static_cast<char>(FxpRead));
                    PutU32(read, readId);
                    PutString(read, handle);
                    PutU64(read, offset);
                    PutU32(read, want);
                    if (!SendPacket(read))
                    {
                        error = Fail("cannot read the file");
                        CloseHandle(handle);
                        return false;
                    }
                    std::string packet;
                    if (!RecvPacket(packet) || packet.empty())
                    {
                        error = Fail("cannot read the file");
                        CloseHandle(handle);
                        return false;
                    }
                    const uint8_t type = static_cast<uint8_t>(packet[0]);
                    std::string_view body(packet.data() + 1, packet.size() - 1);
                    uint32_t id = 0;
                    if (!TakeU32(body, id) || id != readId)
                    {
                        error = Fail("bad SFTP reply");
                        CloseHandle(handle);
                        return false;
                    }
                    if (type == FxpStatus)
                    {
                        uint32_t code = 0;
                        if (!TakeU32(body, code))
                        {
                            error = Fail("bad SFTP reply");
                            CloseHandle(handle);
                            return false;
                        }
                        if (code == FxEof)
                        {
                            break;
                        }
                        std::string message;
                        TakeString(body, message);
                        error = message.empty() ? Fail("cannot read the file") : message;
                        CloseHandle(handle);
                        return false;
                    }
                    if (type != FxpData)
                    {
                        error = Fail("bad SFTP reply");
                        CloseHandle(handle);
                        return false;
                    }
                    std::string chunk;
                    if (!TakeString(body, chunk))
                    {
                        error = Fail("bad SFTP reply");
                        CloseHandle(handle);
                        return false;
                    }
                    if (chunk.empty())
                    {
                        break;
                    }
                    if (bytes.size() + chunk.size() > MaxSftpDownloadBytes)
                    {
                        error = "That file is larger than " + std::to_string(MaxSftpDownloadBytes / (1024 * 1024)) + " MiB.";
                        CloseHandle(handle);
                        return false;
                    }
                    bytes.append(chunk);
                    offset += chunk.size();
                }
                CloseHandle(handle);
                return true;
            }

        private:
            uint32_t NextId() { return ++m_id; }

            std::string Fail(const std::string& fallback)
            {
                if (!m_transport)
                {
                    return fallback;
                }
                const std::string said = DescribeSshFailure(m_transport->Diagnose(), m_peer);
                return said.empty() ? fallback : said;
            }

            bool SendPacket(const std::string& payload)
            {
                std::string frame;
                PutU32(frame, static_cast<uint32_t>(payload.size()));
                frame.append(payload);
                return m_transport && m_transport->Write(frame.data(), frame.size());
            }

            bool RecvPacket(std::string& payload)
            {
                payload.clear();
                unsigned char header[4];
                size_t got = 0;
                while (got < 4)
                {
                    const long n = m_transport->Read(reinterpret_cast<char*>(header) + got, 4 - got);
                    if (n <= 0)
                    {
                        return false;
                    }
                    got += static_cast<size_t>(n);
                }
                const uint32_t length = (static_cast<uint32_t>(header[0]) << 24) | (static_cast<uint32_t>(header[1]) << 16) |
                    (static_cast<uint32_t>(header[2]) << 8) | static_cast<uint32_t>(header[3]);
                if (length == 0 || length > MaxPacketBytes)
                {
                    return false;
                }
                payload.resize(length);
                got = 0;
                while (got < length)
                {
                    const long n = m_transport->Read(payload.data() + got, length - got);
                    if (n <= 0)
                    {
                        return false;
                    }
                    got += static_cast<size_t>(n);
                }
                return true;
            }

            bool ExpectHandle(uint32_t id, std::string& handle, std::string& error)
            {
                std::string packet;
                if (!RecvPacket(packet) || packet.empty())
                {
                    error = Fail("cannot open");
                    return false;
                }
                const uint8_t type = static_cast<uint8_t>(packet[0]);
                std::string_view body(packet.data() + 1, packet.size() - 1);
                uint32_t replyId = 0;
                if (!TakeU32(body, replyId) || replyId != id)
                {
                    error = Fail("bad SFTP reply");
                    return false;
                }
                if (type == FxpStatus)
                {
                    uint32_t code = 0;
                    TakeU32(body, code);
                    std::string message;
                    TakeString(body, message);
                    error = message.empty() ? Fail("cannot open") : message;
                    return false;
                }
                if (type != FxpHandle || !TakeString(body, handle))
                {
                    error = Fail("bad SFTP reply");
                    return false;
                }
                return true;
            }

            void CloseHandle(const std::string& handle)
            {
                const uint32_t id = NextId();
                std::string close;
                close.push_back(static_cast<char>(FxpClose));
                PutU32(close, id);
                PutString(close, handle);
                SendPacket(close);
                std::string packet;
                RecvPacket(packet);
            }

            std::unique_ptr<SshTransport> m_transport;
            SshPeer m_peer;
            uint32_t m_id{};
        };
    }

    bool NormalizeSftpPath(std::string_view path, std::string& out, std::string& error)
    {
        out.clear();
        if (path.find('\0') != std::string_view::npos)
        {
            error = "bad path";
            return false;
        }
        if (path.empty())
        {
            out = "/";
            return true;
        }
        if (path.front() != '/')
        {
            error = "path must be absolute";
            return false;
        }
        std::vector<std::string> parts;
        size_t start = 0;
        while (start < path.size())
        {
            if (path[start] == '/')
            {
                ++start;
                continue;
            }
            size_t end = path.find('/', start);
            if (end == std::string_view::npos)
            {
                end = path.size();
            }
            const std::string_view part = path.substr(start, end - start);
            if (part.empty() || part == ".")
            {
                start = end;
                continue;
            }
            if (part == "..")
            {
                error = "path may not climb";
                return false;
            }
            parts.emplace_back(part);
            start = end;
        }
        out = "/";
        for (size_t i = 0; i < parts.size(); ++i)
        {
            if (i > 0)
            {
                out += '/';
            }
            out += parts[i];
        }
        return true;
    }

    bool SftpList(const SshPeer& target, const std::string& path, std::vector<SftpEntry>& entries, std::string& error)
    {
        entries.clear();
        std::string normalized;
        if (!NormalizeSftpPath(path, normalized, error))
        {
            return false;
        }
        std::string dialError;
        auto transport = SshTransport::StartSftp(target, dialError);
        if (!transport)
        {
            error = dialError.empty() ? "cannot connect" : dialError;
            return false;
        }
        Session session(std::move(transport), target);
        if (!session.Handshake(error))
        {
            return false;
        }
        return session.List(normalized, entries, error);
    }

    bool SftpRead(const SshPeer& target, const std::string& path, std::string& bytes, std::string& error)
    {
        bytes.clear();
        std::string normalized;
        if (!NormalizeSftpPath(path, normalized, error))
        {
            return false;
        }
        if (normalized == "/")
        {
            error = "not a file";
            return false;
        }
        std::string dialError;
        auto transport = SshTransport::StartSftp(target, dialError);
        if (!transport)
        {
            error = dialError.empty() ? "cannot connect" : dialError;
            return false;
        }
        Session session(std::move(transport), target);
        if (!session.Handshake(error))
        {
            return false;
        }
        return session.ReadFile(normalized, bytes, error);
    }
}
