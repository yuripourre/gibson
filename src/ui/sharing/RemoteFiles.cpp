#include "RemoteFiles.h"

#include "FormatNames.h"
#include "Names.h"
#include "ShareFiles.h"
#include "ShareUri.h"
#include "Untrusted.h"

#include <iostream>
#include <memory>

namespace Gibson
{
    RemoteFiles::RemoteFiles(AppContext& app, ShareHost& host, const PeerDirectory& peers, ShareNotifier& notifier)
        : m_app{app}
        , m_host{host}
        , m_peers{peers}
        , m_notifier{notifier}
    {
    }

    bool RemoteFiles::ListRemote(const std::string& uri, bool showHidden, int maxItems, DirectoryLister::Listed done)
    {
        const auto ref = ParseShareUri(uri);
        ShareService* service = m_host.Service();
        if (!ref)
        {
            return false;
        }
        if (service == nullptr)
        {
            done(nullptr, "Sharing is off");
            return true;
        }
        const std::string peerName = m_peers.NameOf(ref->fingerprint);
        service->List(ref->fingerprint, ref->path,
            [this, uri, showHidden, maxItems, peerName, fingerprint = ref->fingerprint, path = ref->path, done = std::move(done)](RemoteListing listing) {
                if (!listing.ok)
                {
                    done(nullptr, listing.error);
                    return;
                }
                auto result = std::make_shared<Listing>();
                result->uri = uri;
                result->name = path.empty() ? peerName : path.substr(path.rfind('/') == std::string::npos ? 0 : path.rfind('/') + 1);
                // What the computer shares to run comes first, at the top of its room.
                const PeerView* peer = path.empty() ? m_peers.Find(fingerprint) : nullptr;
                for (const PeerCommand& command : peer ? peer->commands : std::vector<PeerCommand>{})
                {
                    Entry& entry = result->entries.emplace_back();
                    entry.name = command.name.empty() ? command.command : command.name;
                    entry.sortKey = entry.name;
                    entry.uri = MakeRunUri(fingerprint, command.id);
                    entry.format = m_app.formats.ByName(FormatNames::Command);
                }
                for (const RemoteItem& item : listing.items)
                {
                    if (!ValidFileName(item.name) || (!showHidden && item.name.front() == '.'))
                    {
                        continue;
                    }
                    if (static_cast<int>(result->entries.size()) >= maxItems)
                    {
                        result->truncated = true;
                        break;
                    }
                    Entry& entry = result->entries.emplace_back();
                    entry.name = item.name;
                    g_autofree char* sortKey = g_utf8_collate_key_for_filename(entry.name.c_str(), -1);
                    entry.sortKey = sortKey;
                    entry.uri = MakeShareUri(fingerprint, path.empty() ? item.name : path + "/" + item.name);
                    entry.format = m_app.formats.Match({item.directory ? std::string() : GuessMime(item.name), item.name, item.directory});
                    entry.size = static_cast<double>(item.size);
                    entry.mtime = item.mtime;
                }
                done(std::move(result), {});
            });
        return true;
    }

    void RemoteFiles::OpenRemote(const std::string& uri)
    {
        const auto ref = ParseShareUri(uri);
        ShareService* service = m_host.Service();
        if (!ref || !service || ref->path.empty())
        {
            return;
        }
        const std::string name = ref->path.substr(ref->path.rfind('/') == std::string::npos ? 0 : ref->path.rfind('/') + 1);
        service->Fetch(ref->fingerprint, ref->path, [this, name, alive = m_host.Alive()](bool ok, const std::string& pathOrError) {
            if (alive.expired())
            {
                return;
            }
            if (!ok)
            {
                m_notifier.Note("Could not open " + SanitizeText(name, MaxNameBytes), SanitizeText(pathOrError, MaxNameBytes), {}, nullptr);
                return;
            }
            g_autoptr(GdkAppLaunchContext) context = gdk_display_get_app_launch_context(gdk_display_get_default());
            m_app.fs.fileOps.Open(PathUri(pathOrError), G_APP_LAUNCH_CONTEXT(context), [](const std::string& error) {
                if (!error.empty())
                {
                    std::cerr << "open failed: " << error << std::endl;
                }
            });
        });
    }

    void RemoteFiles::SaveToPublic(const std::string& uri)
    {
        const auto ref = ParseShareUri(uri);
        ShareService* service = m_host.Service();
        if (!ref || !service || ref->path.empty())
        {
            return;
        }
        const std::string name = ref->path.substr(ref->path.rfind('/') == std::string::npos ? 0 : ref->path.rfind('/') + 1);
        const std::string folder = service->ShareFolder();
        service->Fetch(ref->fingerprint, ref->path,
            [this, name, folder, fingerprint = ref->fingerprint, alive = m_host.Alive()](bool ok, const std::string& pathOrError) {
            if (alive.expired())
            {
                return;
            }
            if (!ok)
            {
                m_notifier.Note("Could not save " + SanitizeText(name, MaxNameBytes), SanitizeText(pathOrError, MaxNameBytes), {}, nullptr);
                return;
            }
            const std::string target = UniqueName(name, [&](const std::string& candidate) {
                g_autofree char* path = g_build_filename(folder.c_str(), candidate.c_str(), nullptr);
                return g_file_test(path, G_FILE_TEST_EXISTS);
            });
            g_autofree char* destination = g_build_filename(folder.c_str(), target.c_str(), nullptr);
            g_autoptr(GFile) from = g_file_new_for_path(pathOrError.c_str());
            g_autoptr(GFile) to = g_file_new_for_path(destination);
            g_autoptr(GError) error = nullptr;
            if (g_file_copy(from, to, G_FILE_COPY_NONE, nullptr, nullptr, nullptr, &error))
            {
                // Still from that computer, wherever it is kept: never launched as a program.
                MarkFromAnotherComputer(destination, fingerprint);
                m_notifier.Note("Saved " + SanitizeText(target, MaxNameBytes), "It is in your shared folder.", {}, nullptr);
            }
            else
            {
                m_notifier.Note("Could not save " + SanitizeText(name, MaxNameBytes), error->message, {}, nullptr);
            }
        });
    }

    void RemoteFiles::SendTo(const std::string& uri, const std::vector<std::string>& items)
    {
        const auto ref = ParseShareUri(uri);
        ShareService* service = m_host.Service();
        std::vector<std::string> paths = FilePaths(items);
        if (!ref || !service || paths.empty() || m_host.IsSelf(ref->fingerprint))
        {
            return;
        }
        const std::string name = m_peers.NameOf(ref->fingerprint);
        const std::string fingerprint = ref->fingerprint;
        // Drops to one computer line up in the service; the notes of the drops
        // in a line are one summary when the line empties.
        service->Send(fingerprint, std::move(paths), [this, name, fingerprint, alive = m_host.Alive()](const SendProgress& progress) {
            if (alive.expired() || !progress.finished)
            {
                return;
            }
            if (!progress.ok && m_sendErrors[fingerprint].empty())
            {
                m_sendErrors[fingerprint] = SanitizeText(progress.error, MaxNameBytes);
            }
            if (!progress.queueDone)
            {
                return;
            }
            const std::string shown = SanitizeText(name, MaxPeerNameBytes);
            const std::string error = m_sendErrors[fingerprint];
            m_sendErrors.erase(fingerprint);
            const std::string files = std::to_string(progress.queueFiles) + (progress.queueFiles == 1 ? " file" : " files");
            if (progress.queueFailures == 0)
            {
                m_notifier.Note("Sent to " + shown, files + " arrived.", {}, nullptr);
            }
            else
            {
                m_notifier.Note("Could not send everything to " + shown, error + (progress.queueFiles > 0 ? " (" + files + " did arrive.)" : std::string()), {}, nullptr);
            }
        });
    }

    void RemoteFiles::Register(ActionRegistry& actions)
    {
        actions.Add("save-to-public", [this](const std::string& uri) { SaveToPublic(uri); });
    }
}
