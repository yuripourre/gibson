#include "WebHost.h"

#include "LocalApi.h"
#include "SftpClient.h"
#include "WebAuth.h"
#include "WebCertificate.h"
#include "WebPeers.h"
#include "WebServer.h"
#include "Wire.h"

#include <arpa/inet.h>
#include <fcntl.h>
#include <glib/gstdio.h>
#include <ifaddrs.h>
#include <net/if.h>
#include <sys/stat.h>
#include <unistd.h>

#include <iostream>

namespace Gibson
{
    namespace
    {
        // Beside the certificate.
        std::string AuthPath()
        {
            g_autofree char* path = g_build_filename(g_get_user_data_dir(), "gibson", "web-identity", "auth", nullptr);
            return path;
        }

        // The addresses of this computer other computers can reach.
        std::vector<std::string> LanAddresses()
        {
            std::vector<std::string> found;
            ifaddrs* list = nullptr;
            if (getifaddrs(&list) != 0)
            {
                return found;
            }
            for (const ifaddrs* item = list; item; item = item->ifa_next)
            {
                if (!item->ifa_addr || item->ifa_addr->sa_family != AF_INET || (item->ifa_flags & IFF_LOOPBACK) || !(item->ifa_flags & IFF_UP))
                {
                    continue;
                }
                char text[INET_ADDRSTRLEN];
                inet_ntop(AF_INET, &reinterpret_cast<const sockaddr_in*>(item->ifa_addr)->sin_addr, text, sizeof text);
                found.push_back(text);
            }
            freeifaddrs(list);
            return found;
        }

        // "ab12cd…" as browsers show a certificate's SHA-256: "AB:12:CD:…".
        std::string BrowserFingerprint(const std::string& hex)
        {
            std::string out;
            for (size_t i = 0; i + 1 < hex.size(); i += 2)
            {
                out += (out.empty() ? "" : ":") + std::string{static_cast<char>(g_ascii_toupper(hex[i])), static_cast<char>(g_ascii_toupper(hex[i + 1]))};
            }
            return out;
        }

        WebPeerJob JobFrom(const PeerGenJob& job)
        {
            WebPeerJob item;
            item.id = job.id;
            item.label = job.label;
            item.running = job.running;
            item.progress = job.progress;
            item.message = job.message;
            item.elapsed = job.elapsed;
            item.worker = job.worker;
            item.gpu = job.gpu;
            item.lines = job.lines;
            return item;
        }

        std::vector<WebPeerInfo> BoardFrom(const std::vector<PeerView>& views)
        {
            std::vector<WebPeerInfo> board;
            for (const PeerView& peer : views)
            {
                if (!peer.self && !peer.paired)
                {
                    continue;
                }
                WebPeerInfo info;
                info.fingerprint = peer.fingerprint;
                info.name = peer.name;
                info.state = PeerStateText(peer);
                info.self = peer.self;
                info.statsKnown = peer.stats.known;
                if (peer.stats.known)
                {
                    info.cpuPercent = peer.stats.cpuPercent;
                    info.cores = peer.stats.cores;
                    info.memUsed = peer.stats.memUsed;
                    info.memTotal = peer.stats.memTotal;
                    for (const VideoMemory& gpu : peer.stats.gpus)
                    {
                        info.gpus.push_back({gpu.name, gpu.used, gpu.total, gpu.shared});
                    }
                    for (const PeerDisk& disk : peer.stats.disks)
                    {
                        info.disks.push_back({disk.name, disk.used, disk.total});
                    }
                }
                info.jobsLimit = peer.gen.limit;
                info.gpuSlots = peer.gen.gpuSlots;
                for (const PeerGenJob* job : RunningGenJobs(peer))
                {
                    info.jobs.push_back(JobFrom(*job));
                }
                for (const PeerQueuedJob& waiting : peer.gen.line)
                {
                    info.waiting.push_back({waiting.id, waiting.label, waiting.gpu, waiting.core});
                }
                board.push_back(std::move(info));
            }
            return board;
        }
    }

    WebHost::WebHost() = default;

    WebHost::~WebHost()
    {
        // The file stays: whoever serves next writes its own, and Stop removes it.
        if (m_server)
        {
            m_server->Stop();
        }
    }

    void WebHost::Forget()
    {
        g_remove(AuthPath().c_str());
    }

    bool WebHost::Available()
    {
        g_autofree char* tmux = g_find_program_in_path("tmux");
        return tmux != nullptr;
    }

    uint16_t WebHost::Port() const
    {
        return m_server ? m_server->Port() : 0;
    }

    void WebHost::SetPeers(const std::vector<PeerView>& peers)
    {
        m_lastPeers = peers;
        RefreshDials(peers);
        if (m_server)
        {
            m_server->SetPeersJson(WebPeersJson(BoardFrom(peers)));
        }
    }

    void WebHost::RefreshDials(const std::vector<PeerView>& peers)
    {
        std::map<std::string, PeerDial> dials;
        for (const PeerView& peer : peers)
        {
            if (peer.self || !peer.paired || !Reachable(peer) || peer.address.empty() || peer.port == 0 || !ValidDialAddress(peer.address))
            {
                continue;
            }
            if (!peer.user.empty() && !ValidSshAccount(peer.user))
            {
                continue;
            }
            dials[peer.fingerprint] = PeerDial{peer.address, peer.port, peer.user, peer.name};
        }
        std::lock_guard lock(m_dialsMutex);
        m_dials = std::move(dials);
    }

    void WebHost::InstallFileBrowse()
    {
        if (!m_server)
        {
            return;
        }
        m_server->SetFileBrowse(
            [this](const std::string& fingerprint, const std::string& path, std::string& json, std::string& error) {
                PeerDial dial;
                {
                    std::lock_guard lock(m_dialsMutex);
                    const auto it = m_dials.find(fingerprint);
                    if (it == m_dials.end())
                    {
                        error = "not found";
                        return false;
                    }
                    dial = it->second;
                }
                std::vector<SftpEntry> entries;
                if (!SftpList({dial.address, dial.port, dial.user}, path, entries, error))
                {
                    return false;
                }
                std::string normalized;
                std::string pathError;
                if (!NormalizeSftpPath(path, normalized, pathError))
                {
                    error = pathError;
                    return false;
                }
                std::string list;
                for (const SftpEntry& entry : entries)
                {
                    list += (list.empty() ? "" : ",");
                    list += "{\"name\":" + JsonString(entry.name);
                    list += ",\"directory\":" + std::string(entry.directory ? "true" : "false");
                    list += ",\"size\":" + std::to_string(entry.size);
                    list += ",\"mtime\":" + std::to_string(static_cast<long long>(entry.mtime));
                    list += "}";
                }
                json = "{\"path\":" + JsonString(normalized) + ",\"name\":" + JsonString(dial.name) + ",\"entries\":[" + list + "]}";
                return true;
            },
            [this](const std::string& fingerprint, const std::string& path, std::string& bytes, std::string& filename, std::string& error) {
                PeerDial dial;
                {
                    std::lock_guard lock(m_dialsMutex);
                    const auto it = m_dials.find(fingerprint);
                    if (it == m_dials.end())
                    {
                        error = "not found";
                        return false;
                    }
                    dial = it->second;
                }
                if (!SftpRead({dial.address, dial.port, dial.user}, path, bytes, error))
                {
                    return false;
                }
                std::string normalized;
                std::string pathError;
                if (!NormalizeSftpPath(path, normalized, pathError))
                {
                    error = pathError;
                    return false;
                }
                const size_t slash = normalized.rfind('/');
                filename = slash == std::string::npos || slash + 1 >= normalized.size() ? "file" : normalized.substr(slash + 1);
                return true;
            });
    }

    bool WebHost::Start(uint16_t port, WebWindowFeed* windows)
    {
        if (Port() != 0)
        {
            return true;
        }
        // The page's own certificate, made once, so a browser that accepted it keeps accepting it
        // after a restart.
        g_autofree char* identityFolder = g_build_filename(g_get_user_data_dir(), "gibson", "web-identity", nullptr);
        WebCertificate identity;
        if (!identity.LoadOrCreate(identityFolder))
        {
            std::cerr << "web terminals: cannot make or read the certificate in " << identityFolder << std::endl;
            return false;
        }
        m_auth = std::make_unique<WebAuth>();
        if (!m_auth->Persist(AuthPath()))
        {
            std::cerr << "web terminals: cannot keep the PIN in " << AuthPath() << "; it changes at the next start" << std::endl;
        }
        m_server = std::make_unique<WebServer>(*m_auth);
        m_server->SetCertificate(identity.Certificate());
        if (windows)
        {
            m_server->SetWindowFeed(windows);
        }
        InstallFileBrowse();
        const uint16_t listening = m_server->Start(port);
        if (listening == 0)
        {
            m_server.reset();
            m_auth.reset();
            return false;
        }
        // The peers may have been listed already, before this was on.
        SetPeers(std::vector<PeerView>(m_lastPeers));

        std::string where;
        for (const std::string& address : LanAddresses())
        {
            where += (where.empty() ? "" : "  ") + std::string("https://") + address + ":" + std::to_string(listening);
        }
        if (where.empty())
        {
            where = "https://" + std::string(g_get_host_name()) + ":" + std::to_string(listening);
        }
        // The first address, and the key after a # that the page reads and removes:
        // unlike the PIN, it still logs in while someone is guessing PINs.
        m_signIn = {where, m_auth->PinText(), BrowserFingerprint(identity.Fingerprint()), where.substr(0, where.find(' ')) + "/#" + m_auth->Key()};
        std::cout << "web terminals: open " << where << " and enter the PIN " << m_signIn.pin << " (certificate SHA-256 " << m_signIn.fingerprint << ")"
                  << std::endl;

        // Kept where only this user can read it, with the sign-in link for the QR code shown
        // without a window (gibson-desktop --web-qr, the top bar).
        g_autofree char* folder = g_build_filename(g_get_user_runtime_dir(), "gibson", nullptr);
        g_mkdir_with_parents(folder, 0700);
        const std::string file = WebSignInPath();
        const int fd = open(file.c_str(), O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0600);
        if (fd >= 0)
        {
            const std::string text = WebSignInText(m_signIn);
            const bool written = write(fd, text.data(), text.size()) == static_cast<ssize_t>(text.size());
            close(fd);
            if (!written)
            {
                g_remove(file.c_str());
            }
        }
        chmod(file.c_str(), 0600);
        return true;
    }

    void WebHost::Stop()
    {
        if (!m_server)
        {
            return;
        }
        m_server->Stop();
        m_server.reset();
        m_auth.reset();
        m_signIn = {};
        g_remove(WebSignInPath().c_str());
    }
}
