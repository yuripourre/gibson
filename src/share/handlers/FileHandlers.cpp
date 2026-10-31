#include "handlers/FileHandlers.h"

#include "SendPlan.h"
#include "ShareClock.h"
#include "ShareTypes.h"

#include <unistd.h>

#include <algorithm>

namespace Gibson
{
    namespace
    {
        BulkNext Written(bool ok)
        {
            return ok ? BulkNext::Continue : BulkNext::End;
        }
    }

    BulkNext ListHandler::Handle(BulkSession& session, const Fields& request)
    {
        std::vector<ShareItem> items;
        std::string error;
        if (!session.services.fs.List(request[1], MaxListItems, items, error))
        {
            session.channel.WriteFrame({"ERR", error});
            return BulkNext::Continue;
        }
        Fields reply{"OK", std::to_string(session.services.folder.Generation())};
        for (const ShareItem& item : items)
        {
            reply.push_back(item.name);
            reply.push_back(item.directory ? "d" : "f");
            reply.push_back(std::to_string(item.size));
            reply.push_back(std::to_string(static_cast<long long>(item.mtime)));
        }
        return Written(session.channel.WriteFrame(reply));
    }

    BulkNext GetHandler::Handle(BulkSession& session, const Fields& request)
    {
        uint64_t size = 0;
        std::string error;
        const int fd = session.services.fs.OpenRead(request[1], size, error);
        if (fd < 0)
        {
            session.channel.WriteFrame({"ERR", error});
            return BulkNext::Continue;
        }
        Channel& channel = session.channel;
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
        return Written(ok);
    }

    BulkNext MkdirHandler::Handle(BulkSession& session, const Fields& request)
    {
        std::string error;
        if (!session.services.fs.MakeReceivedFolder(session.Sender(), request[1], request[2], error))
        {
            session.channel.WriteFrame({"ERR", error});
            return BulkNext::Continue;
        }
        return Written(session.channel.WriteFrame({"OK"}));
    }

    BulkNext PutHandler::Handle(BulkSession& session, const Fields& request)
    {
        Channel& channel = session.channel;
        const uint64_t size = Number(request[3]);
        if (session.received >= MaxFilesPerSend)
        {
            channel.WriteFrame({"ERR", "too many files"});
            return BulkNext::End;
        }
        ShareFs::Writer writer;
        std::string error;
        if (!session.services.fs.BeginReceive(session.Sender(), request[1], request[2], size, session.peer, writer, error))
        {
            channel.WriteFrame({"ERR", error});
            return BulkNext::Continue;
        }
        if (!channel.WriteFrame({"OK"}))
        {
            return BulkNext::End;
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
            return BulkNext::End;
        }
        ++session.received;
        return Written(channel.WriteFrame({"OK", finalName}));
    }
}
