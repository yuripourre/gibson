#include "Config.h"

#include "Text.h"
#include "Uris.h"

#include <glib.h>

#include <algorithm>
#include <iostream>
#include <memory>
#include <mutex>

namespace Gibson
{
    namespace
    {
        // As the sharing side takes them (GenSlots.h: MaxGenJobsAtOnce, MaxGenResources, ValidGenResource,
        // MaxGenCapabilities, MaxGenCapabilityTextBytes).
        constexpr int MaxGenJobsSetting = 64;
        constexpr size_t MaxGenResourcesSetting = 16;
        constexpr size_t MaxResourceNameBytes = 32;
        constexpr size_t MaxGenCapabilitiesSetting = 32;
        constexpr size_t MaxCapabilityTextBytes = 256;

        bool ValidResourceName(std::string_view name)
        {
            if (name.empty() || name.size() > MaxResourceNameBytes || !(g_ascii_islower(name.front()) || g_ascii_isdigit(name.front())))
            {
                return false;
            }
            return std::all_of(name.begin(), name.end(), [](char c) { return g_ascii_islower(c) || g_ascii_isdigit(c) || c == '.' || c == '_' || c == '-'; });
        }

        // A capability's text as it is shown: valid UTF-8, control characters as
        // spaces, trimmed, cut at a character boundary to MaxCapabilityTextBytes.
        std::string CapabilityText(const char* raw, bool& cut)
        {
            g_autofree char* valid = g_utf8_make_valid(raw, -1);
            std::string text = valid;
            for (char& c : text)
            {
                if (static_cast<unsigned char>(c) < 0x20 || c == 0x7f)
                {
                    c = ' ';
                }
            }
            const size_t start = text.find_first_not_of(' ');
            const size_t end = text.find_last_not_of(' ');
            text = start == std::string::npos ? std::string() : text.substr(start, end - start + 1);
            cut = text.size() > MaxCapabilityTextBytes;
            if (cut)
            {
                const char* begin = text.c_str();
                const char* stop = g_utf8_find_prev_char(begin, begin + MaxCapabilityTextBytes + 1);
                text.resize(stop != nullptr ? static_cast<size_t>(stop - begin) : 0);
            }
            return text;
        }

        // [gen-capabilities] of a loaded key file, by the rules in Config.h; bad entries warned of on stderr.
        std::map<std::string, std::string> GenCapabilitiesOf(GKeyFile* file)
        {
            std::map<std::string, std::string> capabilities;
            // As written (no escapes read): a route like http://{host}:8080/v1 stays as it is.
            g_auto(GStrv) capabilityKeys = g_key_file_get_keys(file, "gen-capabilities", nullptr, nullptr);
            for (int i = 0; capabilityKeys != nullptr && capabilityKeys[i] != nullptr; ++i)
            {
                g_autofree char* name = g_ascii_strdown(capabilityKeys[i], -1);
                g_autofree char* raw = g_key_file_get_value(file, "gen-capabilities", capabilityKeys[i], nullptr);
                if (!ValidResourceName(name) || raw == nullptr)
                {
                    std::cerr << "gibson.conf: [gen-capabilities] " << capabilityKeys[i]
                              << " is not a name (1-32 of a-z, 0-9, dot, dash, underscore); ignored" << std::endl;
                    continue;
                }
                if (capabilities.size() >= MaxGenCapabilitiesSetting && capabilities.count(name) == 0)
                {
                    std::cerr << "gibson.conf: [gen-capabilities] lists more than " << MaxGenCapabilitiesSetting << "; " << capabilityKeys[i] << " ignored"
                              << std::endl;
                    continue;
                }
                bool cut = false;
                capabilities[name] = CapabilityText(raw, cut);
                if (cut)
                {
                    std::cerr << "gibson.conf: [gen-capabilities] " << capabilityKeys[i] << " is cut to " << MaxCapabilityTextBytes << " bytes" << std::endl;
                }
            }
            return capabilities;
        }

        // The first terminal found that runs `-- argv` in a new window.
        std::string DefaultTerminal()
        {
#ifdef _WIN32
            if (g_find_program_in_path("wt.exe") != nullptr || g_find_program_in_path("wt") != nullptr)
            {
                return "wt.exe -w 0 new-tab --";
            }
            return "powershell.exe";
#else
            for (const char* candidate : {"ptyxis", "gnome-terminal", "kgx", "konsole"})
            {
                if (g_autofree char* path = g_find_program_in_path(candidate))
                {
                    return g_str_equal(candidate, "konsole") ? "konsole -e" : std::string(candidate) + " --";
                }
            }
            return "xterm -e";
#endif
        }
    }

    Config Config::Defaults()
    {
        Config config;
        const char* desktop = g_get_user_special_dir(G_USER_DIRECTORY_DESKTOP);
        config.root = desktop ? desktop : g_get_home_dir();
        g_autofree char* world = g_build_filename(g_get_user_config_dir(), "gibson", "world.ini", nullptr);
        config.world = world;
        g_autofree char* models = g_build_filename(g_get_user_data_dir(), "gibson", "models", nullptr);
        config.models = models;
        config.terminal = DefaultTerminal();
        const char* publicShare = g_get_user_special_dir(G_USER_DIRECTORY_PUBLIC_SHARE);
        if (publicShare != nullptr)
        {
            config.share = publicShare;
        }
        else
        {
            g_autofree char* fallback = g_build_filename(g_get_home_dir(), "Public", nullptr);
            config.share = fallback;
        }
        return config;
    }

    Config Config::Load()
    {
        g_autofree char* path = g_build_filename(g_get_user_config_dir(), "gibson", "gibson.conf", nullptr);
        return Parse(ReadText(path), Defaults(), g_get_home_dir());
    }

    std::vector<std::string> Config::ParseHosts(const std::string& text)
    {
        std::vector<std::string> hosts;
        g_auto(GStrv) parts = g_strsplit_set(text.c_str(), ",; \t", -1);
        for (char** part = parts; part != nullptr && *part != nullptr; ++part)
        {
            const std::string entry = *part;
            if (!entry.empty() && std::find(hosts.begin(), hosts.end(), entry) == hosts.end())
            {
                hosts.push_back(entry);
            }
        }
        return hosts;
    }

    std::vector<std::string> Config::LoadHosts()
    {
        g_autofree char* path = g_build_filename(g_get_user_config_dir(), "gibson", "gibson.conf", nullptr);
        const std::string data = ReadText(path);
        g_autoptr(GKeyFile) file = g_key_file_new();
        if (data.empty() || !g_key_file_load_from_data(file, data.c_str(), data.size(), G_KEY_FILE_NONE, nullptr))
        {
            return {};
        }
        g_autofree char* hosts = g_key_file_get_string(file, "gibson", "hosts", nullptr);
        return hosts ? ParseHosts(hosts) : std::vector<std::string>{};
    }

    int Config::LoadGenEndedKept()
    {
        g_autofree char* path = g_build_filename(g_get_user_config_dir(), "gibson", "gibson.conf", nullptr);
        const std::string data = ReadText(path);
        g_autoptr(GKeyFile) file = g_key_file_new();
        int kept = 0;
        if (!data.empty() && g_key_file_load_from_data(file, data.c_str(), data.size(), G_KEY_FILE_NONE, nullptr))
        {
            kept = g_key_file_get_integer(file, "gibson", "gen-jobs-kept", nullptr);
        }
        return kept > 0 ? kept : 100;
    }

    std::function<std::map<std::string, std::string>()> Config::GenCapabilitiesReader(std::string path)
    {
        struct Last
        {
            std::mutex mutex;
            bool read{};
            std::string text;
            std::map<std::string, std::string> capabilities;
        };
        auto last = std::make_shared<Last>();
        return [path = std::move(path), last] {
            const std::string text = ReadText(path);
            std::lock_guard lock(last->mutex);
            if (last->read && text == last->text)
            {
                return last->capabilities;
            }
            last->read = true;
            last->text = text;
            g_autoptr(GKeyFile) file = g_key_file_new();
            if (text.empty())
            {
                last->capabilities.clear();
            }
            else if (g_key_file_load_from_data(file, text.c_str(), text.size(), G_KEY_FILE_NONE, nullptr))
            {
                last->capabilities = GenCapabilitiesOf(file);
            }
            else
            {
                // Half written, or a typo: what it offered stays until the file reads again.
                std::cerr << "gibson.conf: not a key file now; [gen-capabilities] stay as they were" << std::endl;
            }
            return last->capabilities;
        };
    }

    std::function<std::map<std::string, std::string>()> Config::GenCapabilitiesReader()
    {
        g_autofree char* path = g_build_filename(g_get_user_config_dir(), "gibson", "gibson.conf", nullptr);
        return GenCapabilitiesReader(path);
    }

    std::optional<std::string> Config::WithHosts(const std::string& data, const std::vector<std::string>& hosts)
    {
        g_autoptr(GKeyFile) file = g_key_file_new();
        const auto flags = static_cast<GKeyFileFlags>(G_KEY_FILE_KEEP_COMMENTS | G_KEY_FILE_KEEP_TRANSLATIONS);
        if (!data.empty() && !g_key_file_load_from_data(file, data.c_str(), data.size(), flags, nullptr))
        {
            return std::nullopt;
        }
        if (hosts.empty())
        {
            g_key_file_remove_key(file, "gibson", "hosts", nullptr);
        }
        else
        {
            std::string joined;
            for (const std::string& host : hosts)
            {
                joined += (joined.empty() ? "" : ", ") + host;
            }
            g_key_file_set_string(file, "gibson", "hosts", joined.c_str());
        }
        g_autofree char* text = g_key_file_to_data(file, nullptr, nullptr);
        return std::string{text};
    }

    bool Config::SaveHosts(const std::vector<std::string>& hosts)
    {
        g_autofree char* folder = g_build_filename(g_get_user_config_dir(), "gibson", nullptr);
        g_autofree char* path = g_build_filename(folder, "gibson.conf", nullptr);
        const std::optional<std::string> text = WithHosts(ReadText(path), hosts);
        return text && g_mkdir_with_parents(folder, 0755) == 0 &&
            g_file_set_contents(path, text->c_str(), static_cast<gssize>(text->size()), nullptr);
    }

    namespace
    {
        std::optional<std::string> WithBool(const std::string& data, const char* key, bool value)
        {
            g_autoptr(GKeyFile) file = g_key_file_new();
            const auto flags = static_cast<GKeyFileFlags>(G_KEY_FILE_KEEP_COMMENTS | G_KEY_FILE_KEEP_TRANSLATIONS);
            if (!data.empty() && !g_key_file_load_from_data(file, data.c_str(), data.size(), flags, nullptr))
            {
                return std::nullopt;
            }
            g_key_file_set_boolean(file, "gibson", key, value);
            g_autofree char* text = g_key_file_to_data(file, nullptr, nullptr);
            return std::string{text};
        }

        bool SaveBool(const char* key, bool value)
        {
            g_autofree char* folder = g_build_filename(g_get_user_config_dir(), "gibson", nullptr);
            g_autofree char* path = g_build_filename(folder, "gibson.conf", nullptr);
            const std::optional<std::string> text = WithBool(ReadText(path), key, value);
            return text && g_mkdir_with_parents(folder, 0755) == 0 &&
                g_file_set_contents(path, text->c_str(), static_cast<gssize>(text->size()), nullptr);
        }

        std::optional<std::string> WithString(const std::string& data, const char* key, const std::string& value)
        {
            g_autoptr(GKeyFile) file = g_key_file_new();
            const auto flags = static_cast<GKeyFileFlags>(G_KEY_FILE_KEEP_COMMENTS | G_KEY_FILE_KEEP_TRANSLATIONS);
            if (!data.empty() && !g_key_file_load_from_data(file, data.c_str(), data.size(), flags, nullptr))
            {
                return std::nullopt;
            }
            g_key_file_set_string(file, "gibson", key, value.c_str());
            g_autofree char* text = g_key_file_to_data(file, nullptr, nullptr);
            return std::string{text};
        }

        bool SaveString(const char* key, const std::string& value)
        {
            g_autofree char* folder = g_build_filename(g_get_user_config_dir(), "gibson", nullptr);
            g_autofree char* path = g_build_filename(folder, "gibson.conf", nullptr);
            const std::optional<std::string> text = WithString(ReadText(path), key, value);
            return text && g_mkdir_with_parents(folder, 0755) == 0 &&
                g_file_set_contents(path, text->c_str(), static_cast<gssize>(text->size()), nullptr);
        }
    }

    std::optional<std::string> Config::WithWindowPreviews(const std::string& data, bool shown)
    {
        return WithBool(data, "window-previews", shown);
    }

    std::optional<std::string> Config::WithWebTerminals(const std::string& data, bool on)
    {
        return WithBool(data, "web-terminals", on);
    }

    bool Config::SaveWebTerminals(bool on)
    {
        return SaveBool("web-terminals", on);
    }

    std::optional<std::string> Config::WithFiguresRoam(const std::string& data, bool on)
    {
        return WithBool(data, "figures-roam", on);
    }

    bool Config::SaveFiguresRoam(bool on)
    {
        return SaveBool("figures-roam", on);
    }

    std::optional<std::string> Config::WithRemoteCommands(const std::string& data, bool on)
    {
        return WithBool(data, "remote-commands", on);
    }

    bool Config::SaveRemoteCommands(bool on)
    {
        return SaveBool("remote-commands", on);
    }

    std::optional<std::string> Config::WithLowPower(const std::string& data, bool on)
    {
        return WithBool(data, "low-power", on);
    }

    bool Config::SaveLowPower(bool on)
    {
        return SaveBool("low-power", on);
    }

    std::optional<std::string> Config::WithHeadlessOnly(const std::string& data, bool on)
    {
        return WithBool(data, "headless-only", on);
    }

    bool Config::SaveHeadlessOnly(bool on)
    {
        return SaveBool("headless-only", on);
    }

    bool Config::SaveWindowPreviews(bool shown)
    {
        return SaveBool("window-previews", shown);
    }

    std::optional<std::string> Config::WithStocks(const std::string& data, bool on)
    {
        return WithBool(data, "stocks", on);
    }

    bool Config::SaveStocks(bool on)
    {
        return SaveBool("stocks", on);
    }

    std::optional<std::string> Config::WithScanDevices(const std::string& data, bool on)
    {
        return WithBool(data, "scan-devices", on);
    }

    bool Config::SaveScanDevices(bool on)
    {
        return SaveBool("scan-devices", on);
    }

    std::optional<std::string> Config::WithScanWifi(const std::string& data, bool on)
    {
        return WithBool(data, "scan-wifi", on);
    }

    bool Config::SaveScanWifi(bool on)
    {
        return SaveBool("scan-wifi", on);
    }

    std::optional<std::string> Config::WithStockSpan(const std::string& data, const std::string& span)
    {
        return WithString(data, "stocks-range", span);
    }

    bool Config::SaveStockSpan(const std::string& span)
    {
        return SaveString("stocks-range", span);
    }

    std::optional<std::string> Config::WithCpuModel(const std::string& data, const std::string& model)
    {
        return WithString(data, "cpu-model", model);
    }

    bool Config::SaveCpuModel(const std::string& model)
    {
        return SaveString("cpu-model", model);
    }

    std::optional<std::string> Config::WithStockPace(const std::string& data, const std::string& pace)
    {
        return WithString(data, "stocks-pace", pace);
    }

    bool Config::SaveStockPace(const std::string& pace)
    {
        return SaveString("stocks-pace", pace);
    }

    Config Config::Parse(const std::string& data, Config config, const std::string& home)
    {
        g_autoptr(GKeyFile) file = g_key_file_new();
        if (data.empty() || !g_key_file_load_from_data(file, data.c_str(), data.size(), G_KEY_FILE_NONE, nullptr))
        {
            return config;
        }

        if (g_autofree char* root = g_key_file_get_string(file, "gibson", "root", nullptr))
        {
            const std::string expanded = ExpandHome(root, home);
            if (g_file_test(expanded.c_str(), G_FILE_TEST_IS_DIR))
            {
                config.root = expanded;
            }
        }
        if (g_autofree char* world = g_key_file_get_string(file, "gibson", "world", nullptr))
        {
            config.world = ExpandHome(world, home);
        }
        if (g_autofree char* models = g_key_file_get_string(file, "gibson", "models", nullptr))
        {
            config.models = ExpandHome(models, home);
        }
        if (g_autofree char* model = g_key_file_get_string(file, "gibson", "cpu-model", nullptr))
        {
            config.cpuModel = model[0] != '\0' ? ExpandHome(model, home) : std::string{};
        }
        if (g_autofree char* terminal = g_key_file_get_string(file, "gibson", "terminal", nullptr))
        {
            if (terminal[0] != '\0')
            {
                config.terminal = terminal;
            }
        }

        g_autoptr(GError) error = nullptr;
        const gboolean showHidden = g_key_file_get_boolean(file, "gibson", "show-hidden", &error);
        if (!error)
        {
            config.showHidden = showHidden;
        }
        g_clear_error(&error);

        const int maxItems = g_key_file_get_integer(file, "gibson", "max-items", &error);
        if (!error && maxItems > 0)
        {
            config.maxItems = maxItems;
        }
        g_clear_error(&error);

        const gboolean telemetry = g_key_file_get_boolean(file, "gibson", "telemetry", &error);
        if (!error)
        {
            config.telemetry = telemetry;
        }
        g_clear_error(&error);

        const gboolean windowPreviews = g_key_file_get_boolean(file, "gibson", "window-previews", &error);
        if (!error)
        {
            config.windowPreviews = windowPreviews;
        }
        g_clear_error(&error);

        const gboolean lowPower = g_key_file_get_boolean(file, "gibson", "low-power", &error);
        if (!error)
        {
            config.lowPower = lowPower;
        }
        g_clear_error(&error);

        const gboolean headlessOnly = g_key_file_get_boolean(file, "gibson", "headless-only", &error);
        if (!error)
        {
            config.headlessOnly = headlessOnly;
        }
        g_clear_error(&error);
        if (config.lowPower)
        {
            // What is asked for by name still wins.
            if (!g_key_file_has_key(file, "gibson", "window-previews", nullptr))
            {
                config.windowPreviews = false;
            }
            if (!g_key_file_has_key(file, "gibson", "figures-roam", nullptr))
            {
                config.figuresRoam = false;
            }
        }

        const gboolean figuresRoam = g_key_file_get_boolean(file, "gibson", "figures-roam", &error);
        if (!error)
        {
            config.figuresRoam = figuresRoam;
        }
        g_clear_error(&error);

        const gboolean sharing = g_key_file_get_boolean(file, "gibson", "sharing", &error);
        if (!error)
        {
            config.sharing = sharing;
        }
        g_clear_error(&error);
        const gboolean remoteCommands = g_key_file_get_boolean(file, "gibson", "remote-commands", &error);
        if (!error)
        {
            config.remoteCommands = remoteCommands;
        }
        g_clear_error(&error);
        const gboolean webTerminals = g_key_file_get_boolean(file, "gibson", "web-terminals", &error);
        if (!error)
        {
            config.webTerminals = webTerminals;
        }
        g_clear_error(&error);
        const gboolean stocks = g_key_file_get_boolean(file, "gibson", "stocks", &error);
        if (!error)
        {
            config.stocks = stocks;
        }
        g_clear_error(&error);
        const gboolean scanDevices = g_key_file_get_boolean(file, "gibson", "scan-devices", &error);
        if (!error)
        {
            config.scanDevices = scanDevices;
        }
        g_clear_error(&error);
        const gboolean scanWifi = g_key_file_get_boolean(file, "gibson", "scan-wifi", &error);
        if (!error)
        {
            config.scanWifi = scanWifi;
        }
        g_clear_error(&error);
        if (g_autofree char* span = g_key_file_get_string(file, "gibson", "stocks-range", nullptr))
        {
            const std::string value = span;
            if (value == "1d" || value == "3d" || value == "7d")
            {
                config.stockSpan = value;
            }
        }
        if (g_autofree char* pace = g_key_file_get_string(file, "gibson", "stocks-pace", nullptr))
        {
            const std::string value = pace;
            if (value == "1h" || value == "1m" || value == "5s")
            {
                config.stockPace = value;
            }
        }
        const gint webPort = g_key_file_get_integer(file, "gibson", "web-port", &error);
        if (!error && webPort > 0 && webPort < 65536)
        {
            config.webPort = webPort;
        }
        g_clear_error(&error);
        const gboolean llmApi = g_key_file_get_boolean(file, "gibson", "llm-api", &error);
        if (!error)
        {
            config.llmApi = llmApi;
        }
        g_clear_error(&error);
        const gint llmApiPort = g_key_file_get_integer(file, "gibson", "llm-api-port", &error);
        if (!error && llmApiPort > 0 && llmApiPort < 65536)
        {
            config.llmApiPort = llmApiPort;
        }
        g_clear_error(&error);
        const gboolean llmServe = g_key_file_get_boolean(file, "gibson", "llm-serve", &error);
        if (!error)
        {
            config.llmServe = llmServe;
        }
        g_clear_error(&error);
        if (g_autofree char* llmBackend = g_key_file_get_string(file, "gibson", "llm-backend", nullptr))
        {
            if (*g_strstrip(llmBackend))
            {
                config.llmBackend = llmBackend;
            }
        }
        const gint llmStreams = g_key_file_get_integer(file, "gibson", "llm-streams", &error);
        if (!error && llmStreams >= 1 && llmStreams <= 16)
        {
            config.llmStreams = llmStreams;
        }
        g_clear_error(&error);
        const gint sshPort = g_key_file_get_integer(file, "gibson", "ssh-port", &error);
        if (!error && sshPort > 0 && sshPort < 65536)
        {
            config.sshPort = sshPort;
        }
        g_clear_error(&error);
        if (g_autofree char* updates = g_key_file_get_string(file, "gibson", "updates", nullptr))
        {
            const std::string value = updates;
            if (value == "ask" || value == "auto" || value == "off")
            {
                config.updates = value;
            }
        }
        const gboolean generate = g_key_file_get_boolean(file, "gibson", "generate", &error);
        if (!error)
        {
            config.generate = generate;
        }
        g_clear_error(&error);
        if (g_autofree char* genCommand = g_key_file_get_string(file, "gibson", "gen-command", nullptr))
        {
            config.genCommand = g_strstrip(genCommand);
        }
        const int genTimeout = g_key_file_get_integer(file, "gibson", "gen-timeout", &error);
        if (!error && genTimeout > 0)
        {
            config.genTimeout = genTimeout;
        }
        g_clear_error(&error);
        if (g_autofree char* genMemoryMax = g_key_file_get_string(file, "gibson", "gen-memory-max", nullptr))
        {
            config.genMemoryMax = g_strstrip(genMemoryMax);
        }
        const int genJobs = g_key_file_get_integer(file, "gibson", "gen-jobs", &error);
        if (!error && genJobs > 0)
        {
            config.genJobs = std::min(genJobs, MaxGenJobsSetting);
        }
        g_clear_error(&error);
        g_auto(GStrv) resourceKeys = g_key_file_get_keys(file, "gen-resources", nullptr, nullptr);
        for (int i = 0; resourceKeys != nullptr && resourceKeys[i] != nullptr && config.genResources.size() < MaxGenResourcesSetting; ++i)
        {
            const int slots = g_key_file_get_integer(file, "gen-resources", resourceKeys[i], &error);
            g_autofree char* name = g_ascii_strdown(resourceKeys[i], -1);
            if (!error && slots >= 0 && ValidResourceName(name))
            {
                config.genResources[name] = std::min(slots, MaxGenJobsSetting);
            }
            else
            {
                std::cerr << "gibson.conf: [gen-resources] " << resourceKeys[i] << " is not a name with a whole number of slots; ignored" << std::endl;
            }
            g_clear_error(&error);
        }
        config.genCapabilities = GenCapabilitiesOf(file);
        if (g_autofree char* hosts = g_key_file_get_string(file, "gibson", "hosts", nullptr))
        {
            config.hosts = ParseHosts(hosts);
        }
        if (g_autofree char* share = g_key_file_get_string(file, "gibson", "share", nullptr))
        {
            if (share[0] != '\0')
            {
                config.share = ExpandHome(share, home);
            }
        }

        g_auto(GStrv) iconKeys = g_key_file_get_keys(file, "icons", nullptr, nullptr);
        for (int i = 0; iconKeys != nullptr && iconKeys[i] != nullptr; ++i)
        {
            g_autofree char* path = g_key_file_get_string(file, "icons", iconKeys[i], nullptr);
            if (path != nullptr && path[0] != '\0')
            {
                config.icons[iconKeys[i]] = ExpandHome(path, home);
            }
        }

        return config;
    }
}
