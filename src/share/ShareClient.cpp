// What this machine asks of another one: pairing, listing a folder,
// downloading a file and sending files and folders.

#include "ShareService.h"

#include "Names.h"
#include "ShareClock.h"

#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>
#ifdef _WIN32
#include "WinPort.h"
#endif

#include <algorithm>

namespace Gibson
{
    namespace
    {
        constexpr const char* Unreachable = "That computer cannot be reached.";
    }

    void ShareService::Pair(const std::string& fingerprint, std::function<void(const PairProgress&)> progress)
    {
        std::string address;
        uint16_t port = 0;
        if (!m_running || !m_table.Where(fingerprint, address, port))
        {
            progress({"", true, false, Unreachable, {}});
            return;
        }
        m_pairing.Ask(fingerprint, address, port, std::move(progress));
    }

    void ShareService::List(const std::string& fingerprint, const std::string& relative, std::function<void(RemoteListing)> done)
    {
        std::string address;
        uint16_t port = 0;
        if (!m_running || !ValidRelativePath(relative) || !m_table.Paired(fingerprint) || !m_table.Where(fingerprint, address, port))
        {
            done({false, Unreachable, {}});
            return;
        }
        m_pool.Spawn([this, fingerprint, relative, address, port, done] {
            RemoteListing listing;
            std::string error;
            if (TrackedChannel channel = m_client.Connect(address, port, fingerprint, error))
            {
                Fields reply;
                if (BulkClient::Exchange(*channel, {"LIST", relative}, reply))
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
                    error = BulkClient::ReasonOf(reply);
                }
            }
            listing.error = listing.ok ? "" : error;
            m_pool.Post([done, listing = std::move(listing)]() mutable { done(std::move(listing)); });
        });
    }

    void ShareService::Fetch(const std::string& fingerprint, const std::string& relative, std::function<void(bool, const std::string&)> done)
    {
        std::string address;
        uint16_t port = 0;
        if (!m_running || relative.empty() || !ValidRelativePath(relative) || !m_table.Paired(fingerprint) ||
            !m_table.Where(fingerprint, address, port))
        {
            done(false, Unreachable);
            return;
        }
        m_pool.Spawn([this, fingerprint, relative, address, port, done] {
            auto fail = [this, done](const std::string& why) {
                m_pool.Post([done, why] { done(false, why); });
            };
            std::string error;
            TrackedChannel channel = m_client.Connect(address, port, fingerprint, error);
            if (!channel)
            {
                fail("Could not connect.");
                return;
            }
            Fields reply;
            if (!channel->WriteFrame({"GET", relative}) || !channel->ReadFrame(reply) || reply.size() < 2 || reply[0] != "OK")
            {
                fail(BulkClient::ReasonOf(reply));
                return;
            }
            // When it does not fit, the stream is out of step: the channel just ends.
            std::string pathOrError;
            if (!m_cache.Store(*channel, fingerprint, relative, Number(reply[1]), pathOrError))
            {
                fail(pathOrError);
                return;
            }
            m_pool.Post([done, pathOrError] { done(true, pathOrError); });
        });
    }

    void ShareService::FetchPrismMesh(const std::string& fingerprint, const std::string& key,
        std::function<void(bool ok, std::vector<uint8_t> mesh, const std::string& error)> done)
    {
        std::string address;
        uint16_t port = 0;
        if (!m_running || !ValidMeshKey(key) || !m_table.Paired(fingerprint) || !m_table.Where(fingerprint, address, port))
        {
            done(false, {}, Unreachable);
            return;
        }
        m_pool.Spawn([this, fingerprint, key, address, port, done] {
            auto fail = [this, done](const std::string& why) {
                m_pool.Post([done, why] { done(false, {}, why); });
            };
            std::string error;
            TrackedChannel channel = m_client.Connect(address, port, fingerprint, error);
            if (!channel)
            {
                fail("Could not connect.");
                return;
            }
            Fields reply;
            if (!channel->WriteFrame({"PRISMMESH", key}) || !channel->ReadFrame(reply) || reply.size() < 2 || reply[0] != "OK")
            {
                fail(BulkClient::ReasonOf(reply));
                return;
            }
            const uint64_t size = Number(reply[1]);
            if (size == 0 || size > MaxPrismMeshBytes)
            {
                fail("That model is too big for a prism.");
                return;
            }
            std::vector<uint8_t> mesh(static_cast<size_t>(size));
            if (!channel->ReadExactly(reinterpret_cast<char*>(mesh.data()), mesh.size()))
            {
                fail("The model did not arrive whole.");
                return;
            }
            if (Sha256Hex(std::string_view(reinterpret_cast<const char*>(mesh.data()), mesh.size())) != key)
            {
                fail("The model did not arrive whole.");
                return;
            }
            m_pool.Post([done, mesh = std::move(mesh)]() mutable { done(true, std::move(mesh), {}); });
        });
    }

    void ShareService::SetPeerPrism(const std::string& fingerprint, const std::string& key, std::vector<uint8_t> mesh,
        std::function<void(bool ok, const std::string& error)> done)
    {
        std::string address;
        uint16_t port = 0;
        const bool clearing = key.empty() && mesh.empty();
        if (!m_running || (!clearing && (!ValidMeshKey(key) || mesh.empty() || mesh.size() > MaxPrismMeshBytes)) || !m_table.Paired(fingerprint) ||
            !m_table.Where(fingerprint, address, port))
        {
            done(false, Unreachable);
            return;
        }
        m_pool.Spawn([this, fingerprint, key, mesh = std::move(mesh), clearing, address, port, done] {
            auto finish = [this, done](bool ok, const std::string& why) {
                m_pool.Post([done, ok, why] { done(ok, why); });
            };
            std::string error;
            TrackedChannel channel = m_client.Connect(address, port, fingerprint, error);
            if (!channel)
            {
                finish(false, "Could not connect.");
                return;
            }
            Fields reply;
            if (clearing)
            {
                const bool ok = channel->WriteFrame({"SETPRISM"}) && channel->ReadFrame(reply) && !reply.empty() && reply[0] == "OK";
                finish(ok, ok ? std::string{} : BulkClient::ReasonOf(reply));
                return;
            }
            if (!channel->WriteFrame({"SETPRISM", key, std::to_string(mesh.size())}) || !channel->ReadFrame(reply) || reply.empty() || reply[0] != "OK")
            {
                finish(false, BulkClient::ReasonOf(reply));
                return;
            }
            reply.clear();
            const bool ok = channel->WriteAll(reinterpret_cast<const char*>(mesh.data()), mesh.size()) && channel->ReadFrame(reply) && !reply.empty() &&
                reply[0] == "OK";
            finish(ok, ok ? std::string{} : BulkClient::ReasonOf(reply));
        });
    }

    void ShareService::Send(const std::string& fingerprint, std::vector<std::string> paths, std::function<void(const SendProgress&)> progress)
    {
        std::string address;
        uint16_t port = 0;
        if (!m_running || paths.empty() || !m_table.Paired(fingerprint) || !m_table.Where(fingerprint, address, port))
        {
            SendProgress failed;
            failed.finished = true;
            failed.queueDone = true;
            failed.queueFailures = 1;
            failed.error = Unreachable;
            progress(failed);
            return;
        }
        m_sends.Send(fingerprint, address, port, std::move(paths), std::move(progress));
    }

    void ShareService::SendUpdate(const std::string& fingerprint, const std::string& archive, std::function<void(bool, const std::string&)> done)
    {
        std::string address;
        uint16_t port = 0;
        if (!m_running || !m_table.Paired(fingerprint) || !m_table.Where(fingerprint, address, port))
        {
            done(false, Unreachable);
            return;
        }
        m_pool.Spawn([this, fingerprint, archive, address, port, done] {
            auto finish = [this, done](bool ok, const std::string& why) {
                m_pool.Post([done, ok, why] { done(ok, why); });
            };
            const int fd = open(archive.c_str(), O_RDONLY | O_NOFOLLOW | O_CLOEXEC);
            struct stat info{};
            if (fd < 0 || fstat(fd, &info) != 0 || !S_ISREG(info.st_mode))
            {
                if (fd >= 0)
                {
                    close(fd);
                }
                finish(false, "Could not read the update.");
                return;
            }
            const uint64_t size = static_cast<uint64_t>(info.st_size);
            std::string error;
            TrackedChannel channel = m_client.Connect(address, port, fingerprint, error);
            if (!channel)
            {
                close(fd);
                finish(false, "Could not connect.");
                return;
            }
            Fields reply;
            if (!BulkClient::Exchange(*channel, {"UPDATE", std::to_string(size)}, reply))
            {
                close(fd);
                finish(false, BulkClient::ReasonOf(reply));
                return;
            }
            std::vector<char> buffer(ChunkBytes);
            uint64_t left = size;
            bool ok = true;
            while (ok && left > 0 && !m_pool.Stopping())
            {
                const ssize_t got = read(fd, buffer.data(), std::min<uint64_t>(left, buffer.size()));
                ok = got > 0 && channel->WriteAll(buffer.data(), static_cast<size_t>(got));
                left -= ok ? static_cast<uint64_t>(got) : 0;
            }
            close(fd);
            Fields done_reply;
            if (!ok || left > 0 || !channel->ReadFrame(done_reply) || done_reply.empty() || done_reply[0] != "OK")
            {
                finish(false, ok && left == 0 ? BulkClient::ReasonOf(done_reply) : "The connection broke while sending.");
                return;
            }
            finish(true, "");
        });
    }

    void ShareService::OpenExec(const std::string& fingerprint, ExecRequest request,
        std::function<void(std::shared_ptr<ExecStream>, const std::string&)> done)
    {
        std::string address;
        uint16_t port = 0;
        if (!m_running || !m_table.Paired(fingerprint) || !m_table.Where(fingerprint, address, port))
        {
            done(nullptr, Unreachable);
            return;
        }
        m_pool.Spawn([this, fingerprint, request = std::move(request), address, port, done] {
            std::string error;
            std::shared_ptr<ExecStream> stream;
            if (TrackedChannel channel = m_client.Connect(address, port, fingerprint, error))
            {
                Fields reply;
                if (BulkClient::Exchange(*channel, EncodeExecRequest(request), reply))
                {
                    stream = std::make_shared<ExecStream>(std::move(channel));
                }
                else
                {
                    error = BulkClient::ReasonOf(reply, "Could not start the command.");
                }
            }
            else
            {
                error = "Could not connect.";
            }
            m_pool.Post([done, stream, error] { done(stream, error); });
        });
    }

    void ShareService::RefreshCommands(const std::string& fingerprint)
    {
        std::string address;
        uint16_t port = 0;
        if (!m_running || !m_table.Paired(fingerprint) || !m_table.Where(fingerprint, address, port))
        {
            return;
        }
        m_pool.Spawn([this, fingerprint, address, port] {
            if (m_pool.Stopping())
            {
                return;
            }
            std::string error;
            TrackedChannel channel = m_client.Connect(address, port, fingerprint, error);
            Fields reply;
            if (!channel || m_pool.Stopping() || !BulkClient::Exchange(*channel, {"CMDS"}, reply))
            {
                return;
            }
            std::vector<PeerCommand> commands = ParseCommandList(reply);
            m_pool.Post([this, fingerprint, commands = std::move(commands)]() mutable {
                if (!m_table.Paired(fingerprint) || m_peerCommands[fingerprint] == commands)
                {
                    return;
                }
                m_peerCommands[fingerprint] = std::move(commands);
                Publish();
            });
        });
    }
}
