// What this machine asks of another one: pairing, listing a folder,
// downloading a file and sending files and folders.

#include "ShareService.h"

#include "Names.h"

#include <dirent.h>
#include <fcntl.h>
#include <sys/stat.h>
#include <sys/statvfs.h>
#include <unistd.h>

#include <algorithm>
#include <chrono>
#include <iostream>
#include <thread>

namespace Gibson
{
    namespace
    {
        constexpr int PairReplyExtraSeconds = 15;
        constexpr double ProgressMinGapSeconds = 0.1;
        constexpr float ProgressMinStep = 0.01f;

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

        struct SendOp
        {
            bool makeFolder{};
            std::string folder;
            std::string name;
            std::string path;
            uint64_t size{};
        };

        struct SendPlan
        {
            std::vector<SendOp> ops;
            uint64_t bytes{};
            int files{};
            int skipped{};
        };

        void PlanPath(const std::string& path, const std::string& folder, int depth, SendPlan& plan)
        {
            struct stat info;
            g_autofree char* base = g_path_get_basename(path.c_str());
            const std::string name = base;
            if (lstat(path.c_str(), &info) != 0 || !ValidFileName(name) || plan.files >= MaxFilesPerSend)
            {
                ++plan.skipped;
                return;
            }
            if (S_ISREG(info.st_mode))
            {
                plan.ops.push_back({false, folder, name, path, static_cast<uint64_t>(info.st_size)});
                plan.bytes += static_cast<uint64_t>(info.st_size);
                ++plan.files;
            }
            else if (S_ISDIR(info.st_mode) && depth < MaxFolderDepth)
            {
                plan.ops.push_back({true, folder, name, path, 0});
                const std::string inside = folder.empty() ? name : folder + "/" + name;
                if (DIR* dir = opendir(path.c_str()))
                {
                    std::vector<std::string> children;
                    while (const dirent* entry = readdir(dir))
                    {
                        const std::string child = entry->d_name;
                        if (child != "." && child != "..")
                        {
                            children.push_back(child);
                        }
                    }
                    closedir(dir);
                    std::sort(children.begin(), children.end());
                    for (const std::string& child : children)
                    {
                        PlanPath(path + "/" + child, inside, depth + 1, plan);
                    }
                }
            }
            else
            {
                // Links, devices and the like are not sent.
                ++plan.skipped;
            }
        }
    }

    void ShareService::Spawn(std::function<void()> work)
    {
        {
            std::lock_guard lock(m_workMutex);
            ++m_workers;
        }
        std::thread([this, work = std::move(work)] {
            work();
            std::lock_guard lock(m_workMutex);
            --m_workers;
            m_workDone.notify_all();
        }).detach();
    }

    void ShareService::Pair(const std::string& fingerprint, std::function<void(const PairProgress&)> progress)
    {
        std::string address;
        uint16_t port = 0;
        if (!m_running || !m_table.Where(fingerprint, address, port))
        {
            progress({"", true, false, "That computer cannot be reached."});
            return;
        }
        Spawn([this, fingerprint, address, port, progress] {
            std::string error;
            std::unique_ptr<Channel> channel(Channel::Connect(address, port, m_identity, fingerprint, error));
            if (!channel)
            {
                Post([progress] { progress({"", true, false, "Could not connect."}); });
                return;
            }
            TrackChannel(channel.get(), true);
            const std::string code = PairingCode(m_identity.Fingerprint(), fingerprint);
            Post([progress, code] { progress({code, false, false, ""}); });
            channel->SetTimeout(PairPromptSeconds + PairReplyExtraSeconds);
            Fields reply;
            const bool answered = channel->WriteFrame({"PAIR", m_selfName}) && channel->ReadFrame(reply) && !reply.empty();
            TrackChannel(channel.get(), false);
            if (answered && reply[0] == "OK")
            {
                const std::string name = SanitizeText(reply.size() > 1 ? reply[1] : "", MaxPeerNameBytes);
                AddPaired(fingerprint, name, address);
                Post([this, fingerprint, name, progress, code] {
                    m_table.MarkPaired(fingerprint, name, Now());
                    Publish();
                    DialTick();
                    progress({code, true, true, ""});
                });
                return;
            }
            const std::string why = answered && reply.size() > 1 ? reply[1] : "no answer";
            const std::string text = why == "declined" ? "The other computer declined." : why == "busy" ? "The other computer is busy. Try again in a minute." : "Pairing failed (" + why + ").";
            Post([progress, code, text] { progress({code, true, false, text}); });
        });
    }

    void ShareService::List(const std::string& fingerprint, const std::string& relative, std::function<void(RemoteListing)> done)
    {
        std::string address;
        uint16_t port = 0;
        if (!m_running || !ValidRelativePath(relative) || !m_table.Paired(fingerprint) || !m_table.Where(fingerprint, address, port))
        {
            done({false, "That computer cannot be reached.", {}});
            return;
        }
        Spawn([this, fingerprint, relative, address, port, done] {
            RemoteListing listing;
            std::string error;
            std::unique_ptr<Channel> channel(Channel::Connect(address, port, m_identity, fingerprint, error));
            Fields reply;
            if (channel)
            {
                TrackChannel(channel.get(), true);
                if (channel->WriteFrame({"LIST", relative}) && channel->ReadFrame(reply) && !reply.empty() && reply[0] == "OK")
                {
                    listing.ok = true;
                    for (size_t i = 2; i + 4 <= reply.size() && listing.items.size() < static_cast<size_t>(MaxListItems); i += 4)
                    {
                        if (!ValidFileName(reply[i]) || (reply[i + 1] != "d" && reply[i + 1] != "f"))
                        {
                            continue;
                        }
                        listing.items.push_back({reply[i], reply[i + 1] == "d", Number(reply[i + 2]), static_cast<double>(Number(reply[i + 3]))});
                    }
                }
                else
                {
                    error = reply.size() > 1 ? reply[1] : "no answer";
                }
                TrackChannel(channel.get(), false);
            }
            listing.error = listing.ok ? "" : error;
            Post([done, listing = std::move(listing)]() mutable { done(std::move(listing)); });
        });
    }

    void ShareService::Fetch(const std::string& fingerprint, const std::string& relative, std::function<void(bool, const std::string&)> done)
    {
        std::string address;
        uint16_t port = 0;
        if (!m_running || relative.empty() || !ValidRelativePath(relative) || !m_table.Paired(fingerprint) ||
            !m_table.Where(fingerprint, address, port))
        {
            done(false, "That computer cannot be reached.");
            return;
        }
        Spawn([this, fingerprint, relative, address, port, done] {
            auto fail = [this, done](const std::string& why) {
                Post([done, why] { done(false, why); });
            };
            std::string error;
            std::unique_ptr<Channel> channel(Channel::Connect(address, port, m_identity, fingerprint, error));
            if (!channel)
            {
                fail("Could not connect.");
                return;
            }
            TrackChannel(channel.get(), true);
            struct Untrack
            {
                ShareService* self;
                Channel* channel;
                ~Untrack() { self->TrackChannel(channel, false); }
            } untrack{this, channel.get()};

            Fields reply;
            if (!channel->WriteFrame({"GET", relative}) || !channel->ReadFrame(reply) || reply.size() < 2 || reply[0] != "OK")
            {
                fail(reply.size() > 1 ? reply[1] : "no answer");
                return;
            }
            const uint64_t size = Number(reply[1]);
            struct statvfs space;
            if (size > MaxCacheBytes || m_cacheBytes + size > MaxCacheBytes ||
                (statvfs(m_settings.cacheFolder.c_str(), &space) == 0 &&
                    (size > static_cast<uint64_t>(space.f_bavail) * space.f_frsize ||
                        static_cast<uint64_t>(space.f_bavail) * space.f_frsize - size < FreeSpaceReserve)))
            {
                // The stream is out of step: just end it.
                fail("Not enough room to download that here.");
                return;
            }
            const std::string name = relative.substr(relative.rfind('/') == std::string::npos ? 0 : relative.rfind('/') + 1);
            char token[32];
            std::snprintf(token, sizeof(token), "%08x%08x", g_random_int(), g_random_int());
            const std::string folder = m_settings.cacheFolder + "/" + ShortFingerprint(fingerprint) + "-" + token;
            g_mkdir_with_parents(folder.c_str(), 0700);
            const std::string path = folder + "/" + name;
            const int fd = open(path.c_str(), O_WRONLY | O_CREAT | O_EXCL | O_NOFOLLOW | O_CLOEXEC, 0600);
            if (fd < 0)
            {
                fail("Cannot write the download.");
                return;
            }
            std::vector<char> buffer(ChunkBytes);
            uint64_t left = size;
            bool ok = true;
            while (ok && left > 0)
            {
                const size_t want = static_cast<size_t>(std::min<uint64_t>(left, buffer.size()));
                ok = channel->ReadExactly(buffer.data(), want) && write(fd, buffer.data(), want) == static_cast<ssize_t>(want);
                left -= want;
            }
            close(fd);
            if (!ok)
            {
                unlink(path.c_str());
                fail("The download was cut short.");
                return;
            }
            m_cacheBytes += size;
            Post([done, path] { done(true, path); });
        });
    }

    void ShareService::Send(const std::string& fingerprint, std::vector<std::string> paths, std::function<void(const SendProgress&)> progress)
    {
        std::string address;
        uint16_t port = 0;
        if (!m_running || !m_table.Paired(fingerprint) || !m_table.Where(fingerprint, address, port))
        {
            SendProgress failed;
            failed.finished = true;
            failed.error = "That computer cannot be reached.";
            progress(failed);
            return;
        }
        Spawn([this, fingerprint, paths = std::move(paths), address, port, progress] {
            auto finish = [this, fingerprint, progress](bool ok, const std::string& why, int done, int total) {
                Post([this, fingerprint, progress, ok, why, done, total] {
                    m_progress.erase(fingerprint);
                    Publish();
                    SendProgress last;
                    last.fraction = ok ? 1.0f : 0.0f;
                    last.filesDone = done;
                    last.filesTotal = total;
                    last.finished = true;
                    last.ok = ok;
                    last.error = why;
                    progress(last);
                });
            };
            SendPlan plan;
            for (const std::string& path : paths)
            {
                PlanPath(path, "", 0, plan);
            }
            if (plan.ops.empty())
            {
                finish(false, "Nothing to send (names starting with a dot, links and special files are skipped).", 0, 0);
                return;
            }
            std::string error;
            std::unique_ptr<Channel> channel(Channel::Connect(address, port, m_identity, fingerprint, error));
            if (!channel)
            {
                finish(false, "Could not connect.", 0, plan.files);
                return;
            }
            TrackChannel(channel.get(), true);
            struct Untrack
            {
                ShareService* self;
                Channel* channel;
                ~Untrack() { self->TrackChannel(channel, false); }
            } untrack{this, channel.get()};

            uint64_t sentBytes = 0;
            int sentFiles = 0;
            double lastPost = 0;
            float lastFraction = -1;
            std::vector<char> buffer(ChunkBytes);
            auto report = [&](const std::string& current, bool force) {
                const float fraction = plan.bytes > 0 ? static_cast<float>(static_cast<double>(sentBytes) / static_cast<double>(plan.bytes))
                                                       : static_cast<float>(sentFiles) / static_cast<float>(std::max(1, plan.files));
                const double now = Now();
                if (!force && (now - lastPost < ProgressMinGapSeconds || fraction - lastFraction < ProgressMinStep))
                {
                    return;
                }
                lastPost = now;
                lastFraction = fraction;
                const int files = sentFiles, total = plan.files;
                Post([this, fingerprint, progress, fraction, current, files, total] {
                    m_progress[fingerprint] = {fraction, current};
                    Publish();
                    SendProgress now;
                    now.fraction = fraction;
                    now.current = current;
                    now.filesDone = files;
                    now.filesTotal = total;
                    progress(now);
                });
            };

            for (const SendOp& op : plan.ops)
            {
                Fields reply;
                if (op.makeFolder)
                {
                    if (!channel->WriteFrame({"MKDIR", op.folder, op.name}) || !channel->ReadFrame(reply) || reply.empty() || reply[0] != "OK")
                    {
                        finish(false, reply.size() > 1 ? reply[1] : "The other computer stopped answering.", sentFiles, plan.files);
                        return;
                    }
                    continue;
                }
                report(op.name, true);
                const int fd = open(op.path.c_str(), O_RDONLY | O_NOFOLLOW | O_CLOEXEC);
                struct stat info;
                if (fd < 0 || fstat(fd, &info) != 0 || !S_ISREG(info.st_mode) || static_cast<uint64_t>(info.st_size) != op.size)
                {
                    if (fd >= 0)
                    {
                        close(fd);
                    }
                    // Changed since it was planned: leave it out, keep going.
                    sentBytes += op.size;
                    continue;
                }
                if (!channel->WriteFrame({"PUT", op.folder, op.name, std::to_string(op.size)}) || !channel->ReadFrame(reply) || reply.empty() ||
                    reply[0] != "OK")
                {
                    close(fd);
                    finish(false, reply.size() > 1 ? reply[1] : "The other computer stopped answering.", sentFiles, plan.files);
                    return;
                }
                uint64_t left = op.size;
                bool ok = true;
                while (ok && left > 0)
                {
                    const ssize_t got = read(fd, buffer.data(), std::min<uint64_t>(left, buffer.size()));
                    if (got <= 0)
                    {
                        ok = false;
                        break;
                    }
                    ok = channel->WriteAll(buffer.data(), static_cast<size_t>(got));
                    left -= static_cast<uint64_t>(got);
                    sentBytes += static_cast<uint64_t>(got);
                    report(op.name, false);
                }
                close(fd);
                if (!ok || !channel->ReadFrame(reply) || reply.empty() || reply[0] != "OK")
                {
                    finish(false, reply.size() > 1 ? reply[1] : "The transfer was cut short.", sentFiles, plan.files);
                    return;
                }
                ++sentFiles;
            }
            finish(true, plan.skipped > 0 ? std::to_string(plan.skipped) + " items were skipped" : "", sentFiles, plan.files);
        });
    }
}
