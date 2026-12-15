#include "FileActions.h"

#include "ContextMenu.h"
#include "FrameLoop.h"
#include "Menus.h"
#include "Navigator.h"
#include "Clipboard.h"
#include "NameDialog.h"
#include "Peer.h"
#include "ShareUri.h"
#include "Sharing.h"
#include "WorldActions.h"
#include "WorldEntries.h"
#include "WorldEntries.h"

#include <gio/gio.h>
#include <iostream>

namespace Gibson
{
    FileActions::FileActions(AppContext& app)
        : m_app{app}
    {
    }

    void FileActions::Activate(int index)
    {
        const auto& entries = m_app.scene.Entries();
        if (index < 0 || index >= static_cast<int>(entries.size()))
        {
            return;
        }
        const FormatTraits& traits = m_app.formats.TraitsOf(entries[index]);
        if (traits.AwaitsAssignment())
        {
            m_app.menuUri = entries[index].uri;
            const WindowPoint at = m_app.frames->ScreenPoint(m_app.scene.Anchor(index) + Vec3{0, 0.25f, 0});
            ShowContextMenu(m_app.window->Overlay(), at.x, at.y, EntryMenu(m_app.formats, entries[index], Place::World));
            return;
        }
        if (traits.OpensAsRoom())
        {
            m_app.navigator->Enter(index);
        }
        else
        {
            OpenEntry(entries[index].uri);
        }
    }

    void FileActions::OpenEntry(const std::string& uri)
    {
        if (IsRunUri(uri))
        {
            // A command on another computer's island or in its room.
            if (m_app.sharing)
            {
                m_app.sharing->RunShared(uri);
            }
            return;
        }
        const int index = m_app.scene.IndexOf(uri);
        const FormatTraits traits = index >= 0 ? m_app.formats.TraitsOf(m_app.scene.Entries()[index]) : FormatTraits{};
        if (traits.OpensAsRoom())
        {
            m_app.navigator->Enter(index);
            return;
        }
        if (traits.Runs())
        {
            m_app.worldActions->RunCommand(m_app.scene.Entries()[index].id);
            return;
        }
        if (uri == WorldUri)
        {
            return;
        }
        if (IsShareUri(uri))
        {
            // A file on another computer: fetched into the cache, then opened.
            if (m_app.sharing)
            {
                m_app.sharing->OpenRemote(uri);
            }
            return;
        }
        g_autoptr(GdkAppLaunchContext) context = gdk_display_get_app_launch_context(gdk_display_get_default());
        m_app.fs.fileOps.Open(uri, G_APP_LAUNCH_CONTEXT(context), [](const std::string& error) {
            if (!error.empty())
            {
                std::cerr << "open failed: " << error << std::endl;
            }
        });
    }

    void FileActions::TrashEntry(const std::string& uri)
    {
        if (IsShareUri(uri))
        {
            return;
        }
        const int index = m_app.scene.IndexOf(uri);
        if (index >= 0 && !m_app.scene.IsPadEntry(index))
        {
            return;
        }
        if (m_app.navigator->IsDoor(uri))
        {
            return;
        }
        m_app.fs.fileOps.Trash(uri, [this](const std::string& error) {
            if (!error.empty())
            {
                std::cerr << "trash failed: " << error << std::endl;
            }
            m_app.navigator->Refresh();
        });
    }

    void FileActions::RenameEntry(const std::string& uri)
    {
        if (IsShareUri(uri))
        {
            return;
        }
        const int index = m_app.scene.IndexOf(uri);
        if (index < 0 || !m_app.scene.IsPadEntry(index) || !m_app.formats.Draggable(m_app.scene.Entries()[index]))
        {
            return;
        }
        const Entry& entry = m_app.scene.Entries()[index];
        const bool folder = m_app.formats.IsFolder(entry);
        AskForName(m_app.window->Gtk(), folder ? "Rename Folder" : "Rename File", "_Rename", entry.name, !folder,
            [this, uri](std::optional<std::string> name) {
                if (!name)
                {
                    return;
                }
                m_app.fs.fileOps.Rename(uri, *name, [this](const std::string& error) {
                    if (!error.empty())
                    {
                        std::cerr << "rename failed: " << error << std::endl;
                    }
                    m_app.navigator->Refresh();
                });
            });
    }

    void FileActions::NewFolder()
    {
        if (m_app.navigator->InWorld() || IsShareUri(m_app.navigator->Stack().back().uri))
        {
            return;
        }
        AskForName(m_app.window->Gtk(), "New Folder", "_Create", "Untitled Folder", false, [this](std::optional<std::string> name) {
            if (!name)
            {
                return;
            }
            m_app.fs.fileOps.MakeDirectory(m_app.navigator->Stack().back().uri, *name, [this](const std::string& error) {
                if (!error.empty())
                {
                    std::cerr << "new folder failed: " << error << std::endl;
                }
                m_app.navigator->Refresh();
            });
        });
    }

    void FileActions::CopyPath(const std::string& uri)
    {
        const std::string target = uri.empty() ? m_app.navigator->Stack().back().uri : uri;
        if (IsShareUri(target))
        {
            return;
        }
        if (const WorldObject* object = m_app.worldActions->ObjectFor(target))
        {
            // A kind may copy its own text; a path falls through to the file's path.
            if (const auto text = m_app.world.Kinds().Of(*object).CopyText(*object))
            {
                if (!text->empty())
                {
                    CopyToClipboard(m_app.window->Area(), *text);
                }
                return;
            }
        }
        if (target == WorldUri)
        {
            return;
        }
        g_autoptr(GFile) file = g_file_new_for_uri(target.c_str());
        g_autofree char* path = g_file_get_path(file);
        CopyToClipboard(m_app.window->Area(), path ? path : target);
    }

    void FileActions::ShowInFiles(const std::string& uri, bool open)
    {
        const std::string target = uri.empty() ? m_app.navigator->Stack().back().uri : uri;
        if (target == WorldUri || g_str_has_prefix(target.c_str(), CommandScheme) || g_str_has_prefix(target.c_str(), UnassignedScheme))
        {
            return;
        }
        std::string show = target;
        if (IsShareUri(target))
        {
#ifdef _WIN32
            return;
#else
            // Another computer: the root of its filesystem in the file manager over SFTP.
            // This computer's own door stays a local folder (Open Shared Folder).
            const auto ref = ParseShareUri(target);
            const PeerView* peer = ref && m_app.sharing ? m_app.sharing->FindPeer(ref->fingerprint) : nullptr;
            if (peer == nullptr || peer->self || !peer->paired || !Reachable(*peer))
            {
                return;
            }
            show = SftpRootUri(peer->address, peer->port, peer->user);
            if (show.empty())
            {
                return;
            }
            open = true;
#endif
        }
        m_app.fs.fileOps.ShowInFileManager(show, open, [show](const std::string& error) {
            if (error.empty())
            {
                return;
            }
            if (g_str_has_prefix(show.c_str(), "sftp://"))
            {
                // FileManager1 missing or refusing: open the mount with the default handler.
                g_app_info_launch_default_for_uri_async(show.c_str(), nullptr, nullptr, nullptr, nullptr);
                return;
            }
            std::cerr << "show in files failed: " << error << std::endl;
        });
    }

    void FileActions::Register(ActionRegistry& actions)
    {
        actions.Add("open", [this](const std::string& uri) { OpenEntry(uri); });
        actions.Add("rename", [this](const std::string& uri) { RenameEntry(uri); });
        actions.Add("trash", [this](const std::string& uri) { TrashEntry(uri); });
        actions.Add("copy-path", [this](const std::string& uri) { CopyPath(uri); });
        actions.Add("new-folder", [this](const std::string&) { NewFolder(); });
        actions.Add("show-in-files", [this](const std::string& uri) {
            const int index = m_app.scene.IndexOf(uri);
            ShowInFiles(uri, index < 0 || m_app.formats.IsFolder(m_app.scene.Entries()[index]));
        });
    }
}
