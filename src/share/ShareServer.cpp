// What this machine does when another one connects: pairing, the control
// connection, and answering listing, download and upload requests.

#include "ShareService.h"

#include "Names.h"

#include <fcntl.h>
#include <unistd.h>

#include <algorithm>
#include <chrono>
#include <iostream>

namespace Gibson
{
    namespace
    {
        constexpr int PromptPollMs = 250;

        double Now()
        {
            return static_cast<double>(g_get_real_time()) / 1e6;
        }

        uint64_t Number(const std::string& text)
        {
            char* end = nullptr;
            const unsigned long long value = std::strtoull(text.c_str(), &end, 10);
            return end == text.c_str() || *end != '\0' ? 0 : value;
        }
    }

    struct ShareService::PendingPair
    {
        std::mutex mutex;
        std::condition_variable answered;
        int answer{-1};
    };

    void ShareService::HandleConnection(Channel& channel, const std::string& address)
    {
        TrackChannel(&channel, true);
        struct Untrack
        {
            ShareService* self;
            Channel* channel;
            ~Untrack() { self->TrackChannel(channel, false); }
        } untrack{this, &channel};

        Fields first;
        if (!channel.ReadFrame(first) || first.empty())
        {
            return;
        }
        const std::string peer = channel.PeerFingerprint();
        if (peer == m_identity.Fingerprint())
        {
            return;
        }
        const std::string& verb = first[0];
        if (verb == "HELLO")
        {
            channel.WriteFrame({"OK", m_selfName});
        }
        else if (verb == "PAIR")
        {
            HandlePair(channel, first, address);
        }
        else if (!Paired(peer))
        {
            channel.WriteFrame({"ERR", "not paired"});
        }
        else if (verb == "CONTROL")
        {
            if (channel.WriteFrame({"OK"}))
            {
                RunControl(channel, false);
            }
        }
        else
        {
            HandleBulk(channel, std::move(first));
        }
    }

    void ShareService::HandlePair(Channel& channel, const Fields& request, const std::string& address)
    {
        const std::string peer = channel.PeerFingerprint();
        const std::string name = SanitizeText(request.size() > 1 ? request[1] : "", MaxPeerNameBytes);
        if (Paired(peer))
        {
            // Already trusted (they forgot us): nothing to ask.
            AddPaired(peer, name, address);
            channel.WriteFrame({"OK", m_selfName});
            return;
        }
        {
            std::lock_guard lock(m_bookMutex);
            if (m_book.IsBlocked(peer))
            {
                channel.WriteFrame({"ERR", "refused"});
                return;
            }
        }
        {
            // One prompt at a time, a few a minute, none for one just declined.
            std::lock_guard lock(m_promptMutex);
            const double now = Now();
            while (!m_promptTimes.empty() && now - m_promptTimes.front() > 60)
            {
                m_promptTimes.pop_front();
            }
            const auto cooldown = m_cooldown.find(peer);
            if (m_promptPending || static_cast<int>(m_promptTimes.size()) >= MaxPromptsPerMinute ||
                (cooldown != m_cooldown.end() && cooldown->second > now))
            {
                channel.WriteFrame({"ERR", "busy"});
                return;
            }
            m_promptPending = true;
            m_promptTimes.push_back(now);
        }

        auto pending = std::make_shared<PendingPair>();
        const std::string code = PairingCode(m_identity.Fingerprint(), peer);
        Post([this, pending, peer, name, code] {
            if (!m_callbacks.askPairing)
            {
                std::lock_guard lock(pending->mutex);
                pending->answer = 0;
                pending->answered.notify_all();
                return;
            }
            m_callbacks.askPairing({peer, name, code}, [pending](bool accept) {
                std::lock_guard lock(pending->mutex);
                if (pending->answer < 0)
                {
                    pending->answer = accept ? 1 : 0;
                    pending->answered.notify_all();
                }
            });
        });
        bool accepted = false;
        {
            std::unique_lock lock(pending->mutex);
            const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(PairPromptSeconds);
            while (pending->answer < 0 && !m_stopping && std::chrono::steady_clock::now() < deadline)
            {
                pending->answered.wait_for(lock, std::chrono::milliseconds(PromptPollMs));
            }
            accepted = pending->answer == 1;
            // An unanswered prompt counts as declined, for later answers too.
            if (pending->answer < 0)
            {
                pending->answer = 0;
            }
        }
        {
            std::lock_guard lock(m_promptMutex);
            m_promptPending = false;
            if (!accepted)
            {
                m_cooldown[peer] = Now() + DeclineCooldownSeconds;
            }
        }
        if (!accepted)
        {
            channel.WriteFrame({"ERR", "declined"});
            return;
        }
        AddPaired(peer, name, address);
        Post([this, peer, name] {
            m_table.MarkPaired(peer, name, Now());
            Publish();
            DialTick();
        });
        channel.WriteFrame({"OK", m_selfName});
    }

    void ShareService::HandleBulk(Channel& channel, Fields request)
    {
        const std::string peer = channel.PeerFingerprint();
        int received = 0;
        std::string sender;
        do
        {
            if (!Paired(peer))
            {
                channel.WriteFrame({"ERR", "not paired"});
                break;
            }
            if (request.empty())
            {
                continue;
            }
            const std::string& verb = request[0];
            std::string error;
            if (verb == "LIST" && request.size() == 2)
            {
                std::vector<ShareItem> items;
                if (!m_fs.List(request[1], MaxListItems, items, error))
                {
                    channel.WriteFrame({"ERR", error});
                    continue;
                }
                Fields reply{"OK", std::to_string(m_generation.load())};
                for (const ShareItem& item : items)
                {
                    reply.push_back(item.name);
                    reply.push_back(item.directory ? "d" : "f");
                    reply.push_back(std::to_string(item.size));
                    reply.push_back(std::to_string(static_cast<long long>(item.mtime)));
                }
                if (!channel.WriteFrame(reply))
                {
                    break;
                }
            }
            else if (verb == "GET" && request.size() == 2)
            {
                uint64_t size = 0;
                const int fd = m_fs.OpenRead(request[1], size, error);
                if (fd < 0)
                {
                    channel.WriteFrame({"ERR", error});
                    continue;
                }
                bool ok = channel.WriteFrame({"OK", std::to_string(size)});
                std::vector<char> buffer(ChunkBytes);
                uint64_t left = size;
                while (ok && left > 0)
                {
                    const ssize_t got = read(fd, buffer.data(), std::min<uint64_t>(left, buffer.size()));
                    if (got <= 0)
                    {
                        // The file shrank under us: the promised length cannot be kept.
                        ok = false;
                        break;
                    }
                    ok = channel.WriteAll(buffer.data(), static_cast<size_t>(got));
                    left -= static_cast<uint64_t>(got);
                }
                close(fd);
                if (!ok)
                {
                    break;
                }
            }
            else if (verb == "MKDIR" && request.size() == 3)
            {
                if (sender.empty())
                {
                    sender = ShareFs::SafeFolderName(PairedName(peer), peer);
                }
                if (!m_fs.MakeReceivedFolder(sender, request[1], request[2], error))
                {
                    channel.WriteFrame({"ERR", error});
                    continue;
                }
                if (!channel.WriteFrame({"OK"}))
                {
                    break;
                }
            }
            else if (verb == "PUT" && request.size() == 4)
            {
                if (sender.empty())
                {
                    sender = ShareFs::SafeFolderName(PairedName(peer), peer);
                }
                const uint64_t size = Number(request[3]);
                if (received >= MaxFilesPerSend)
                {
                    channel.WriteFrame({"ERR", "too many files"});
                    break;
                }
                ShareFs::Writer writer;
                if (!m_fs.BeginReceive(sender, request[1], request[2], size, peer, writer, error))
                {
                    channel.WriteFrame({"ERR", error});
                    continue;
                }
                if (!channel.WriteFrame({"OK"}))
                {
                    break;
                }
                std::vector<char> buffer(ChunkBytes);
                uint64_t left = size;
                bool ok = true;
                while (ok && left > 0)
                {
                    const size_t want = static_cast<size_t>(std::min<uint64_t>(left, buffer.size()));
                    ok = channel.ReadExactly(buffer.data(), want) && writer.Write(buffer.data(), want);
                    left -= want;
                }
                std::string finalName;
                if (!ok || !writer.Commit(finalName))
                {
                    // The stream is out of step now; end the connection.
                    channel.WriteFrame({"ERR", "write failed"});
                    break;
                }
                ++received;
                if (!channel.WriteFrame({"OK", finalName}))
                {
                    break;
                }
            }
            else
            {
                channel.WriteFrame({"ERR", "unknown request"});
            }
        } while (!m_stopping && channel.ReadFrame(request));

        if (received > 0)
        {
            BumpGenerationFromWorker();
            const std::string folder = m_settings.shareFolder + "/" + ReceivedFolder + "/" + sender;
            const std::string name = PairedName(peer);
            Post([this, name, received, folder] {
                if (m_callbacks.received)
                {
                    m_callbacks.received(name, received, folder);
                }
            });
        }
    }
}
