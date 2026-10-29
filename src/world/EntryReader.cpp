#include "EntryReader.h"

#include "Thumbnails.h"

namespace Gibson
{
    namespace
    {
        // Folder "fullness" only needs a rough figure.
        constexpr int MaxChildCount = 100;

        std::string MimeType(GFileInfo* info)
        {
            const char* raw = g_file_info_get_content_type(info);
            g_autofree char* mime = raw ? g_content_type_get_mime_type(raw) : nullptr;
            return mime ? mime : "";
        }

        int CountChildren(GFile* directory, bool showHidden)
        {
            g_autoptr(GFileEnumerator) enumerator = g_file_enumerate_children(directory,
                G_FILE_ATTRIBUTE_STANDARD_NAME "," G_FILE_ATTRIBUTE_STANDARD_IS_HIDDEN "," G_FILE_ATTRIBUTE_STANDARD_IS_BACKUP,
                G_FILE_QUERY_INFO_NONE, nullptr, nullptr);
            if (enumerator == nullptr)
            {
                return 0;
            }
            int count = 0;
            while (count < MaxChildCount)
            {
                g_autoptr(GFileInfo) info = g_file_enumerator_next_file(enumerator, nullptr, nullptr);
                if (info == nullptr)
                {
                    break;
                }
                if (showHidden || (!g_file_info_get_is_hidden(info) && !g_file_info_get_is_backup(info)))
                {
                    ++count;
                }
            }
            return count;
        }
    }

    const char* const EntryReader::Attributes =
        G_FILE_ATTRIBUTE_STANDARD_NAME ","
        G_FILE_ATTRIBUTE_STANDARD_DISPLAY_NAME ","
        G_FILE_ATTRIBUTE_STANDARD_TYPE ","
        G_FILE_ATTRIBUTE_STANDARD_SIZE ","
        G_FILE_ATTRIBUTE_STANDARD_CONTENT_TYPE ","
        G_FILE_ATTRIBUTE_STANDARD_IS_HIDDEN ","
        G_FILE_ATTRIBUTE_STANDARD_IS_BACKUP ","
        G_FILE_ATTRIBUTE_TIME_MODIFIED ","
        G_FILE_ATTRIBUTE_THUMBNAIL_PATH ","
        G_FILE_ATTRIBUTE_THUMBNAIL_IS_VALID ","
        G_FILE_ATTRIBUTE_STANDARD_IS_SYMLINK ","
        G_FILE_ATTRIBUTE_STANDARD_SYMLINK_TARGET;

    void EntryReader::Fill(Entry& entry, GFileInfo* info, GFile* file, bool showHidden) const
    {
        g_autofree char* uri = g_file_get_uri(file);
        g_autoptr(GDateTime) modified = g_file_info_get_modification_date_time(info);
        entry.name = g_file_info_get_display_name(info);
        g_autofree char* sortKey = g_utf8_collate_key_for_filename(entry.name.c_str(), -1);
        entry.sortKey = sortKey;
        entry.uri = uri;
        const std::string mime = MimeType(info);
        entry.format = m_formats.Match({mime, entry.name, g_file_info_get_file_type(info) == G_FILE_TYPE_DIRECTORY});
        entry.size = static_cast<double>(g_file_info_get_size(info));
        entry.mtime = modified ? static_cast<double>(g_date_time_to_unix(modified)) : 0;
        if (g_file_info_get_is_symlink(info))
        {
            const char* target = g_file_info_get_symlink_target(info);
            entry.symlinkTarget = target ? target : "";
        }
        // Only what the format shows is fetched.
        const FormatTraits& traits = m_formats.Of(entry).traits;
        if (traits.role == Role::Container)
        {
            entry.childCount = CountChildren(file, showHidden);
        }
        if (traits.thumbnail)
        {
            entry.thumb = ThumbnailFor(info, file);
        }
        if (traits.appIcon)
        {
            FillAppIcon(entry, file);
        }
    }
}
