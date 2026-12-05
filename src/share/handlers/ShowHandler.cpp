#include "handlers/ShowHandler.h"

#include "Names.h"
#include "ShareClock.h"
#include "Show.h"

#include <gio/gio.h>

#include <algorithm>

namespace Gibson
{
    namespace
    {
        constexpr const char* ShowNotMedia = "Images and videos.";
        constexpr const char* ShowBadName = "Bad file name.";
        constexpr const char* ShowTooBig = "A file is too large.";
        constexpr const char* ShowEmpty = "A file is empty.";
        constexpr const char* ShowWriteFailed = "Could not store the file.";
        constexpr const char* ShowBroke = "The connection broke while sending.";

        std::string MimeOf(const std::string& name)
        {
            gboolean uncertain = FALSE;
            g_autofree char* type = g_content_type_guess(name.c_str(), nullptr, 0, &uncertain);
            g_autofree char* mime = type != nullptr ? g_content_type_get_mime_type(type) : nullptr;
            return mime != nullptr ? mime : std::string();
        }

        // Reads `size` bytes. Writes them to `out` when it is set; otherwise throws them away.
        bool TakeBytes(Channel& channel, uint64_t size, GOutputStream* out)
        {
            std::vector<char> buffer(ChunkBytes);
            uint64_t left = size;
            while (left > 0)
            {
                const size_t want = static_cast<size_t>(std::min<uint64_t>(left, buffer.size()));
                if (!channel.ReadExactly(buffer.data(), want))
                {
                    return false;
                }
                if (out != nullptr)
                {
                    gsize written = 0;
                    g_autoptr(GError) error = nullptr;
                    if (!g_output_stream_write_all(out, buffer.data(), want, &written, nullptr, &error))
                    {
                        return false;
                    }
                }
                left -= want;
            }
            return true;
        }

        std::string SummaryOf(const std::vector<std::string>& names)
        {
            if (names.size() == 1)
            {
                return names.front();
            }
            return std::to_string(names.size()) + " files";
        }
    }

    BulkNext ShowHandler::Handle(BulkSession& session, const Fields& request)
    {
        Channel& channel = session.channel;
        ShowStage* stage = session.services.show;
        const uint64_t count = Number(request[1]);
        if (stage == nullptr)
        {
            channel.WriteFrame({"ERR", ShowNoDisplay});
            return BulkNext::Continue;
        }
        if (const auto problem = ShowRequestError(count, HasShowDisplay(), FindShowPlayer()))
        {
            channel.WriteFrame({"ERR", *problem});
            return BulkNext::Continue;
        }
        if (!channel.WriteFrame({"OK"}))
        {
            return BulkNext::End;
        }
        // The player that is up lets go of its files before they are replaced.
        stage->StopPlayer();
        const std::string folder = ShowFolder(session.Sender());
        if (!PrepareShowFolder(folder))
        {
            channel.WriteFrame({"ERR", ShowWriteFailed});
            return BulkNext::End;
        }

        std::vector<std::string> paths;
        std::vector<std::string> names;
        bool imagesOnly = true;
        std::string error;
        for (uint64_t index = 0; index < count; ++index)
        {
            Fields header;
            if (!channel.ReadFrame(header) || header.size() != 2)
            {
                channel.WriteFrame({"ERR", ShowBroke});
                return BulkNext::End;
            }
            const std::string& name = header[0];
            const uint64_t size = Number(header[1]);
            // Too big to throw away: closing is the only way off a stream that long.
            if (size > MaxShowFileBytes)
            {
                channel.WriteFrame({"ERR", ShowTooBig});
                return BulkNext::End;
            }
            const std::string mime = MimeOf(name);
            std::string problem;
            if (!ValidFileName(name))
            {
                problem = ShowBadName;
            }
            else if (!IsShowMime(mime) && !IsShowSubtitle(name))
            {
                problem = ShowNotMedia;
            }
            else if (size == 0)
            {
                problem = ShowEmpty;
            }
            GOutputStream* out = nullptr;
            g_autoptr(GFileOutputStream) created = nullptr;
            g_autofree char* path = nullptr;
            if (problem.empty() && error.empty())
            {
                path = g_build_filename(folder.c_str(), name.c_str(), nullptr);
                g_autoptr(GFile) file = g_file_new_for_path(path);
                g_autoptr(GError) createError = nullptr;
                created = g_file_create(file, G_FILE_CREATE_PRIVATE, nullptr, &createError);
                if (created == nullptr)
                {
                    problem = ShowWriteFailed;
                }
                else
                {
                    out = G_OUTPUT_STREAM(created);
                }
            }
            if (!TakeBytes(channel, size, out))
            {
                channel.WriteFrame({"ERR", !problem.empty() ? problem : !error.empty() ? error : ShowBroke});
                return BulkNext::End;
            }
            if (out != nullptr && !g_output_stream_close(out, nullptr, nullptr))
            {
                problem = ShowWriteFailed;
            }
            if (error.empty())
            {
                error = problem;
            }
            if (out != nullptr && problem.empty())
            {
                paths.emplace_back(path);
                if (!IsShowSubtitle(name))
                {
                    names.push_back(name);
                    imagesOnly = imagesOnly && mime.starts_with("image/");
                }
            }
        }
        if (!error.empty())
        {
            channel.WriteFrame({"ERR", error});
            return BulkNext::Continue;
        }
        if (names.empty())
        {
            channel.WriteFrame({"ERR", ShowNothing});
            return BulkNext::Continue;
        }
        const std::string played = stage->Play(session.peer, paths, imagesOnly, SummaryOf(names));
        if (!played.empty())
        {
            channel.WriteFrame({"ERR", played});
            return BulkNext::Continue;
        }
        return channel.WriteFrame({"OK"}) ? BulkNext::Continue : BulkNext::End;
    }

    BulkNext ShowStopHandler::Handle(BulkSession& session, const Fields&)
    {
        Channel& channel = session.channel;
        ShowStage* stage = session.services.show;
        if (stage == nullptr)
        {
            channel.WriteFrame({"ERR", ShowStopNone});
            return BulkNext::Continue;
        }
        const std::string result = stage->Stop(session.peer);
        if (!result.empty())
        {
            channel.WriteFrame({"ERR", result});
            return BulkNext::Continue;
        }
        return channel.WriteFrame({"OK"}) ? BulkNext::Continue : BulkNext::End;
    }

    BulkNext ShowControlHandler::Handle(BulkSession& session, const Fields& request)
    {
        Channel& channel = session.channel;
        ShowStage* stage = session.services.show;
        if (stage == nullptr)
        {
            channel.WriteFrame({"ERR", ShowStopNone});
            return BulkNext::Continue;
        }
        const std::string result = stage->Control(session.peer, request[1]);
        if (!result.empty())
        {
            channel.WriteFrame({"ERR", result});
            return BulkNext::Continue;
        }
        return channel.WriteFrame({"OK"}) ? BulkNext::Continue : BulkNext::End;
    }
}
