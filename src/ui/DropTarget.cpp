#include "DropTarget.h"

#include "Show.h"
#include "sharing/ShareFiles.h"

#include <gio/gio.h>

namespace Gibson
{
    DropDecision DecideDrop(const PeerView* door, const std::string& roomFingerprint, bool onScreen)
    {
        if (onScreen)
        {
            if (door == nullptr)
            {
                return {DropKind::Refused, {}, true};
            }
            const bool takes = !door->self && door->paired && Reachable(*door);
            return {takes ? DropKind::Show : DropKind::Refused, door->fingerprint, true};
        }
        if (door)
        {
            const bool takes = !door->self && door->paired && Reachable(*door);
            return {takes ? DropKind::Door : DropKind::Refused, door->fingerprint};
        }
        if (!roomFingerprint.empty())
        {
            return {DropKind::Room, roomFingerprint};
        }
        return {};
    }

    std::string DropHint(const PeerView& peer, bool accepted, int count)
    {
        if (accepted)
        {
            if (count <= 0)
            {
                return "Drop to send";
            }
            return "Send " + std::to_string(count) + (count == 1 ? " file" : " files");
        }
        if (peer.self)
        {
            return "Already here";
        }
        if (!peer.paired)
        {
            return "Pair first";
        }
        return "Cannot send now";
    }

    std::string ShowHint(const PeerView& peer, bool accepted, int count, bool media)
    {
        if (accepted)
        {
            if (count <= 0)
            {
                return "Drop to show";
            }
            return "Show " + std::to_string(count) + (count == 1 ? " file" : " files");
        }
        if (!media)
        {
            return "Images and videos";
        }
        if (peer.self)
        {
            return "Already here";
        }
        if (!peer.paired)
        {
            return "Pair first";
        }
        return "Cannot show now";
    }

    bool ShowableDrop(const std::vector<std::string>& items)
    {
        if (items.empty())
        {
            return true;
        }
        const std::vector<std::string> paths = FilePaths(items);
        if (paths.size() != items.size())
        {
            return false;
        }
        bool playable = false;
        for (const std::string& path : paths)
        {
            if (g_file_test(path.c_str(), G_FILE_TEST_IS_REGULAR) == 0)
            {
                return false;
            }
            if (IsShowSubtitle(path))
            {
                continue;
            }
            if (!IsShowMime(GuessMime(path)))
            {
                return false;
            }
            playable = true;
        }
        return playable;
    }
}
