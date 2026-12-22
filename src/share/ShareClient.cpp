// What this machine asks of another one: pairing, listing a folder,
// downloading a file and sending files and folders.

#include "ShareService.h"

#include "Names.h"
#include "ShareClock.h"
#include "Show.h"

#include <gio/gio.h>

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

        // Why a connection failed, as ssh or the other end said it.
        std::string Unconnected(const std::string& error)
        {
            return error.empty() ? "Could not connect." : error;
        }
        // The same words as stopping a job from its figure.
        constexpr const char* StoppedHere = "Stopped by that computer's user.";
    }

    void ShareService::Pair(const std::string& fingerprint, std::function<void(const PairProgress&)> progress)
    {
        std::string address;
        uint16_t port = 0;
        if (!m_running || !m_table.Where(fingerprint, address, port))
        {
            progress({true, false, Unreachable});
            return;
        }
        const std::string user = m_table.UserOf(fingerprint);
        m_pool.Spawn([this, fingerprint, address, port, user, progress = std::move(progress)] {
            // Logging in is the whole of it: if ssh lets this computer in, it is trusted.
            std::string error;
            TrackedChannel channel = m_client.Connect(address, port, fingerprint, error, user);
            Fields reply;
            if (!channel || !BulkClient::Exchange(*channel, {"HELLO"}, reply))
            {
                const std::string why = channel ? std::string("It did not answer as Gibson.") : (error.empty() ? std::string(Unreachable) : error);
                m_pool.Post([progress, why] { progress({true, false, why}); });
                return;
            }
            channel.Reset();
            const std::string name = SanitizeText(reply.size() > 1 ? reply[1] : "", MaxPeerNameBytes);
            const std::string account = !user.empty() ? user : (reply.size() > 2 && ValidSshAccount(reply[2]) ? reply[2] : std::string());
            m_book.Pair(fingerprint, name, address, Now(), account, port);
            m_pool.Post([this, fingerprint, name, progress] {
                OnPaired(fingerprint, name);
                progress({true, true, {}});
            });
        });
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
                fail(Unconnected(error));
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
                fail(Unconnected(error));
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
                finish(false, Unconnected(error));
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
                finish(false, Unconnected(error));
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
                error = Unconnected(error);
            }
            m_pool.Post([done, stream, error] { done(stream, error); });
        });
    }

    namespace
    {
        // Sends one file after SHOW was accepted: its name, its size, then its bytes.
        bool SendShowFile(Channel& channel, const std::string& path, std::string& error)
        {
            g_autoptr(GFile) file = g_file_new_for_path(path.c_str());
            g_autoptr(GFileInfo) info = g_file_query_info(file, G_FILE_ATTRIBUTE_STANDARD_SIZE "," G_FILE_ATTRIBUTE_STANDARD_TYPE,
                G_FILE_QUERY_INFO_NOFOLLOW_SYMLINKS, nullptr, nullptr);
            if (info == nullptr || g_file_info_get_file_type(info) != G_FILE_TYPE_REGULAR)
            {
                error = "Could not read the file.";
                return false;
            }
            const uint64_t size = g_file_info_get_size(info);
            if (size == 0 || size > MaxShowFileBytes)
            {
                error = size == 0 ? "A file is empty." : "A file is too large.";
                return false;
            }
            g_autofree char* name = g_path_get_basename(path.c_str());
            if (!ValidFileName(name) || !channel.WriteFrame({name, std::to_string(size)}))
            {
                error = "The connection broke while sending.";
                return false;
            }
            g_autoptr(GFileInputStream) input = g_file_read(file, nullptr, nullptr);
            if (input == nullptr)
            {
                error = "Could not read the file.";
                return false;
            }
            std::vector<char> buffer(ChunkBytes);
            uint64_t left = size;
            while (left > 0)
            {
                const gsize want = static_cast<gsize>(std::min<uint64_t>(left, buffer.size()));
                gsize got = 0;
                g_autoptr(GError) readError = nullptr;
                if (!g_input_stream_read_all(G_INPUT_STREAM(input), buffer.data(), want, &got, nullptr, &readError) || got != want ||
                    !channel.WriteAll(buffer.data(), static_cast<size_t>(got)))
                {
                    error = "The connection broke while sending.";
                    return false;
                }
                left -= got;
            }
            return true;
        }
    }

    void ShareService::Show(const std::string& fingerprint, std::vector<std::string> paths, std::function<void(bool, const std::string&)> done)
    {
        std::string address;
        uint16_t port = 0;
        if (!m_running || !m_table.Paired(fingerprint) || !m_table.Where(fingerprint, address, port))
        {
            done(false, Unreachable);
            return;
        }
        paths = ShowWithSidecars(paths);
        if (paths.empty())
        {
            done(false, ShowNothing);
            return;
        }
        m_pool.Spawn([this, fingerprint, paths = std::move(paths), address, port, done = std::move(done)] {
            auto finish = [this, done](bool ok, const std::string& error) { m_pool.Post([done, ok, error] { done(ok, error); }); };
            std::string error;
            TrackedChannel channel = m_client.Connect(address, port, fingerprint, error);
            if (!channel)
            {
                finish(false, Unconnected(error));
                return;
            }
            Fields reply;
            if (!BulkClient::Exchange(*channel, {"SHOW", std::to_string(paths.size())}, reply))
            {
                finish(false, BulkClient::ReasonOf(reply, "Could not show."));
                return;
            }
            for (const std::string& path : paths)
            {
                if (m_pool.Stopping() || !SendShowFile(*channel, path, error))
                {
                    finish(false, error.empty() ? "The connection broke while sending." : error);
                    return;
                }
            }
            Fields doneReply;
            if (!channel->ReadFrame(doneReply) || doneReply.empty() || doneReply[0] != "OK")
            {
                finish(false, BulkClient::ReasonOf(doneReply, "Could not show."));
                return;
            }
            finish(true, "");
        });
    }

    void ShareService::CancelJob(const std::string& fingerprint, const std::string& id, std::function<void(bool, const std::string&)> done)
    {
        if (!ValidGenJobId(id))
        {
            done(false, "That job cannot be cancelled.");
            return;
        }
        if (fingerprint == m_identity.Fingerprint())
        {
            m_pool.Spawn([this, id, done = std::move(done)] {
                std::string error;
                const bool ok = m_jobs.Cancel(id, StoppedHere, error).has_value();
                const std::string why = error;
                m_pool.Post([done, ok, why] { done(ok, why); });
            });
            return;
        }
        std::string address;
        uint16_t port = 0;
        if (!m_running || !m_table.Paired(fingerprint) || !m_table.Where(fingerprint, address, port))
        {
            done(false, Unreachable);
            return;
        }
        m_pool.Spawn([this, fingerprint, id, address, port, done = std::move(done)] {
            auto finish = [this, done](bool ok, const std::string& error) { m_pool.Post([done, ok, error] { done(ok, error); }); };
            std::string error;
            TrackedChannel channel = m_client.Connect(address, port, fingerprint, error);
            if (!channel)
            {
                finish(false, Unconnected(error));
                return;
            }
            const bool ok = CancelGenJob(*channel, id, error).has_value();
            finish(ok, error);
        });
    }

    void ShareService::StopShow(const std::string& fingerprint, std::function<void(bool, const std::string&)> done)
    {
        std::string address;
        uint16_t port = 0;
        if (!m_running || !m_table.Paired(fingerprint) || !m_table.Where(fingerprint, address, port))
        {
            done(false, Unreachable);
            return;
        }
        m_pool.Spawn([this, fingerprint, address, port, done = std::move(done)] {
            auto finish = [this, done](bool ok, const std::string& error) { m_pool.Post([done, ok, error] { done(ok, error); }); };
            std::string error;
            TrackedChannel channel = m_client.Connect(address, port, fingerprint, error);
            Fields reply;
            if (!channel || !BulkClient::Exchange(*channel, {"SHOWSTOP"}, reply))
            {
                finish(false, channel ? BulkClient::ReasonOf(reply, ShowStopNone) : Unconnected(error));
                return;
            }
            finish(true, "");
        });
    }

    void ShareService::ControlShow(const std::string& fingerprint, const std::string& command, std::function<void(bool, const std::string&)> done)
    {
        std::string address;
        uint16_t port = 0;
        if (!m_running || !m_table.Paired(fingerprint) || !m_table.Where(fingerprint, address, port))
        {
            done(false, Unreachable);
            return;
        }
        m_pool.Spawn([this, fingerprint, command, address, port, done = std::move(done)] {
            auto finish = [this, done](bool ok, const std::string& error) { m_pool.Post([done, ok, error] { done(ok, error); }); };
            std::string error;
            TrackedChannel channel = m_client.Connect(address, port, fingerprint, error);
            Fields reply;
            if (!channel || !BulkClient::Exchange(*channel, {"SHOWCTL", command}, reply))
            {
                finish(false, channel ? BulkClient::ReasonOf(reply, ShowCannotControl) : Unconnected(error));
                return;
            }
            finish(true, "");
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
