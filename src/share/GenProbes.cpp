#include "GenProbes.h"

#include "Names.h"

#include <gio/gio.h>
#include <glib/gstdio.h>

#include <condition_variable>
#include <memory>
#include <mutex>
#include <optional>
#include <thread>
#include <vector>

namespace Gibson
{
    namespace
    {
        using Clock = std::chrono::steady_clock;

        // What a program prints, or nullopt when it cannot run, fails or takes longer than `timeout`.
        std::optional<std::string> Output(const std::vector<std::string>& argv, const GenProbeSettings& settings)
        {
            std::vector<const char*> raw;
            for (const std::string& arg : argv)
            {
                raw.push_back(arg.c_str());
            }
            raw.push_back(nullptr);
            g_autoptr(GSubprocessLauncher) launcher = g_subprocess_launcher_new(
                static_cast<GSubprocessFlags>(G_SUBPROCESS_FLAGS_STDOUT_PIPE | G_SUBPROCESS_FLAGS_STDERR_SILENCE));
            // Its own context: this runs on the looking thread, and the answer comes here.
            g_autoptr(GMainContext) context = g_main_context_new();
            g_main_context_push_thread_default(context);
            std::optional<std::string> result;
            {
                g_autoptr(GSubprocess) process = g_subprocess_launcher_spawnv(launcher, raw.data(), nullptr);
                if (process != nullptr)
                {
                    struct Wait
                    {
                        GCancellable* cancel{g_cancellable_new()};
                        bool done{};
                        std::optional<std::string> output;
                    } wait;
                    g_subprocess_communicate_utf8_async(process, nullptr, wait.cancel,
                        [](GObject* source, GAsyncResult* answer, gpointer data) {
                            auto* waiting = static_cast<Wait*>(data);
                            char* out = nullptr;
                            if (g_subprocess_communicate_utf8_finish(G_SUBPROCESS(source), answer, &out, nullptr, nullptr) &&
                                g_subprocess_get_successful(G_SUBPROCESS(source)))
                            {
                                waiting->output = out ? out : "";
                            }
                            g_free(out);
                            waiting->done = true;
                        },
                        &wait);
                    // Cancelling also gives up on a child of its that keeps the pipe open.
                    GSource* timer = g_timeout_source_new(static_cast<guint>(settings.timeout.count()));
                    g_source_set_callback(timer,
                        [](gpointer data) -> gboolean {
                            g_cancellable_cancel(static_cast<GCancellable*>(data));
                            return G_SOURCE_REMOVE;
                        },
                        wait.cancel, nullptr);
                    g_source_attach(timer, context);
                    while (!wait.done)
                    {
                        g_main_context_iteration(context, TRUE);
                    }
                    g_source_destroy(timer);
                    g_source_unref(timer);
                    if (g_cancellable_is_cancelled(wait.cancel))
                    {
                        g_subprocess_force_exit(process);
                    }
                    g_object_unref(wait.cancel);
                    result = std::move(wait.output);
                }
            }
            g_main_context_pop_thread_default(context);
            return result;
        }

        // The look for Blender. Its version is asked only when the program changed.
        struct Blender
        {
            std::string stamp;
            std::string text;

            GenCapabilities Look(const GenProbeSettings& settings)
            {
                std::string path;
                if (g_autofree char* found = g_find_program_in_path("blender"))
                {
                    path = found;
                }
                else if (!settings.userBin.empty())
                {
                    g_autofree char* there = g_build_filename(settings.userBin.c_str(), "blender", nullptr);
                    if (g_file_test(there, G_FILE_TEST_IS_EXECUTABLE) && !g_file_test(there, G_FILE_TEST_IS_DIR))
                    {
                        path = there;
                    }
                }
                GStatBuf info{};
                if (path.empty() || g_stat(path.c_str(), &info) != 0)
                {
                    stamp.clear();
                    return {};
                }
                const std::string now = path + " " + std::to_string(info.st_mtime) + " " + std::to_string(info.st_size);
                if (now != stamp)
                {
                    const std::optional<std::string> version = Output({path, "--version"}, settings);
                    if (!version || version->empty())
                    {
                        // It does not run: not offered, and asked again at the next look.
                        stamp.clear();
                        return {};
                    }
                    stamp = now;
                    text = SanitizeText(version->substr(0, version->find_first_of("\r\n")) + ", headless (" + path + ")", MaxGenCapabilityTextBytes);
                }
                return {{"blender", text}};
            }
        };

        struct Probes
        {
            std::mutex mutex;
            std::condition_variable looked;
            bool looking{};
            std::optional<Clock::time_point> startedAt;
            std::optional<Clock::time_point> lookedAt;
            GenCapabilities found;
            // The looking thread's alone (one at a time).
            Blender blender;
        };
    }

    GenProbeSettings GenProbeSettings::Defaults()
    {
        GenProbeSettings settings;
#ifndef _WIN32
        g_autofree char* userBin = g_build_filename(g_get_home_dir(), ".local", "bin", nullptr);
        settings.userBin = userBin;
#endif
        return settings;
    }

    std::function<GenCapabilities()> ProbedGenCapabilities(std::function<GenCapabilities()> written, GenProbeSettings settings)
    {
        auto probes = std::make_shared<Probes>();
        return [written = std::move(written), settings = std::move(settings), probes] {
            GenCapabilities offered = written ? written() : GenCapabilities{};
            std::unique_lock lock(probes->mutex);
            if (!probes->looking && (!probes->lookedAt || Clock::now() - *probes->lookedAt >= settings.maxAge))
            {
                probes->looking = true;
                probes->startedAt = Clock::now();
                // Detached, holding what it writes: a slow probe outlives the question, and nothing waits for it at exit.
                std::thread([probes, settings] {
                    GenCapabilities found = probes->blender.Look(settings);
                    std::lock_guard done(probes->mutex);
                    probes->found = std::move(found);
                    probes->lookedAt = Clock::now();
                    probes->looking = false;
                    probes->looked.notify_all();
                }).detach();
            }
            if (probes->looking)
            {
                probes->looked.wait_until(lock, *probes->startedAt + settings.wait, [&] { return !probes->looking; });
            }
            for (const auto& [name, text] : probes->found)
            {
                if (offered.size() >= MaxGenCapabilities)
                {
                    break;
                }
                offered.emplace(name, text);
            }
            return offered;
        };
    }
}
