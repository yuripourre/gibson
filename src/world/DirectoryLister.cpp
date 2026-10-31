#include "DirectoryLister.h"

namespace Gibson
{
    namespace
    {
        struct ListJob
        {
            std::string uri;
            bool showHidden;
            int maxItems;
            DirectoryLister::Listed done;
            const EntryReader* reader;
        };

        void ListInThread(GTask* task, gpointer, gpointer data, GCancellable* cancellable)
        {
            auto* job = static_cast<ListJob*>(data);
            g_autoptr(GFile) directory = g_file_new_for_uri(job->uri.c_str());
            g_autoptr(GError) error = nullptr;

            g_autoptr(GFileInfo) directoryInfo = g_file_query_info(directory, G_FILE_ATTRIBUTE_STANDARD_DISPLAY_NAME,
                G_FILE_QUERY_INFO_NONE, cancellable, &error);
            if (directoryInfo == nullptr)
            {
                g_task_return_error(task, g_steal_pointer(&error));
                return;
            }

            g_autoptr(GFileEnumerator) enumerator = g_file_enumerate_children(directory, EntryReader::Attributes,
                G_FILE_QUERY_INFO_NONE, cancellable, &error);
            if (enumerator == nullptr)
            {
                g_task_return_error(task, g_steal_pointer(&error));
                return;
            }

            auto* listing = new Listing;
            listing->uri = job->uri;
            listing->name = g_file_info_get_display_name(directoryInfo);
            while (true)
            {
                g_autoptr(GFileInfo) info = g_file_enumerator_next_file(enumerator, cancellable, nullptr);
                if (info == nullptr)
                {
                    break;
                }
                if (!job->showHidden && (g_file_info_get_is_hidden(info) || g_file_info_get_is_backup(info)))
                {
                    continue;
                }
                if (static_cast<int>(listing->entries.size()) >= job->maxItems)
                {
                    listing->truncated = true;
                    break;
                }

                g_autoptr(GFile) child = g_file_get_child(directory, g_file_info_get_name(info));
                job->reader->Fill(listing->entries.emplace_back(), info, child, job->showHidden);
            }

            g_task_return_pointer(task, listing, [](gpointer data) { delete static_cast<Listing*>(data); });
        }
    }

    void DirectoryLister::List(const std::string& uri, bool showHidden, int maxItems, Listed done)
    {
        if (m_remote && m_remote(uri, showHidden, maxItems, done))
        {
            return;
        }
        auto* job = new ListJob{uri, showHidden, maxItems, std::move(done), &m_reader};
        GTask* task = g_task_new(nullptr, nullptr,
            [](GObject*, GAsyncResult* result, gpointer data) {
                auto* job = static_cast<ListJob*>(data);
                g_autoptr(GError) error = nullptr;
                std::shared_ptr<Listing> listing{static_cast<Listing*>(g_task_propagate_pointer(G_TASK(result), &error))};
                job->done(std::move(listing), error ? error->message : "");
                delete job;
            },
            job);
        g_task_set_task_data(task, job, nullptr);
        g_task_run_in_thread(task, ListInThread);
        g_object_unref(task);
    }
}
