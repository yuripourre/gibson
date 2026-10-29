#include "EntryStat.h"

namespace Gibson
{
    namespace
    {
        struct StatJob
        {
            std::vector<std::string> uris;
            std::vector<Entry> entries;
            std::function<void(std::vector<Entry>)> done;
            const EntryReader* reader;
        };

        void StatInThread(GTask* task, gpointer, gpointer data, GCancellable* cancellable)
        {
            auto* job = static_cast<StatJob*>(data);
            job->entries.resize(job->uris.size());
            for (size_t i = 0; i < job->uris.size(); ++i)
            {
                Entry& entry = job->entries[i];
                g_autoptr(GFile) file = g_file_new_for_uri(job->uris[i].c_str());
                g_autoptr(GFileInfo) info = g_file_query_info(file, EntryReader::Attributes, G_FILE_QUERY_INFO_NONE, cancellable, nullptr);
                if (info == nullptr)
                {
                    g_autofree char* name = g_file_get_basename(file);
                    entry.name = name ? name : job->uris[i];
                    entry.uri = job->uris[i];
                    entry.missing = true;
                    continue;
                }
                job->reader->Fill(entry, info, file, false);
            }
            g_task_return_boolean(task, TRUE);
        }
    }

    void EntryStat::Stat(std::vector<std::string> uris, std::function<void(std::vector<Entry> entries)> done)
    {
        auto* job = new StatJob{std::move(uris), {}, std::move(done), &m_reader};
        GTask* task = g_task_new(nullptr, nullptr,
            [](GObject*, GAsyncResult*, gpointer data) {
                auto* job = static_cast<StatJob*>(data);
                job->done(std::move(job->entries));
                delete job;
            },
            job);
        g_task_set_task_data(task, job, nullptr);
        g_task_run_in_thread(task, StatInThread);
        g_object_unref(task);
    }
}
