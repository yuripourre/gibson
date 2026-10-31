#include "LocationPrompt.h"

#include "NameDialog.h"
#include "Places.h"
#include "Uris.h"

#include <iostream>

namespace Gibson
{
    void LocationPrompt::Ask(const std::string& here, const std::string& retry, Chosen chosen)
    {
        g_autoptr(GFile) start = here.empty() ? g_file_new_for_path(g_get_home_dir()) : g_file_new_for_uri(here.c_str());
        g_autofree char* startPath = g_file_get_path(start);
        const std::string cwd = startPath ? startPath : g_get_home_dir();
        std::string initial = retry;
        if (initial.empty())
        {
            g_autofree char* parseName = g_file_get_parse_name(start);
            initial = parseName;
            if (initial.empty() || initial.back() != '/')
            {
                initial += '/';
            }
        }
        AskForLocation(m_app.window->Gtk(), retry.empty() ? "Go to Folder" : "No Such Folder", initial, cwd,
            [this, here, cwd, chosen](std::optional<std::string> typed) {
                if (!typed)
                {
                    return;
                }
                g_autoptr(GFile) file = g_file_new_for_commandline_arg_and_cwd(ExpandHome(*typed).c_str(), cwd.c_str());
                g_autofree char* uri = g_file_get_uri(file);
                m_app.fs.stats.Stat({uri}, [this, here, chosen, typed = *typed, target = std::string(uri)](std::vector<Entry> entries) {
                    if (entries.empty() || entries.front().missing)
                    {
                        std::cerr << "no such folder: " << typed << std::endl;
                        Ask(here, typed, chosen);
                        return;
                    }
                    const Destination destination = DestinationFor(target, m_app.formats.TraitsOf(entries.front()));
                    if (destination.valid)
                    {
                        chosen(destination.folderUri, destination.focusUri);
                    }
                });
            });
    }
}
