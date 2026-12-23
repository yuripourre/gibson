#pragma once

#include <functional>
#include <map>
#include <optional>
#include <string>
#include <vector>

namespace Gibson
{
    // Read from ~/.config/gibson/gibson.conf:
    //
    //   [gibson]
    //   root=/home/me/Desktop      seeds the world on first run
    //   show-hidden=false
    //   max-items=2000
    //   telemetry=true             the live sky, obelisk, river and wall
    //   figures-roam=true          services and workers wander the scene (Ctrl sends them home)
    //   low-power=false            for a weak computer: figures stay home, no window pictures (unless
    //                              set below) and the animation beats slower
    //   headless-only=false        no desktop window: gibson is this computer until
    //                              `gibson-desktop --desktop` (Run Headless Only on the floor)
    //   window-previews=true       live pictures of the open windows above their buildings
    //   terminal=ptyxis --         what runs command objects
    //   world=~/.config/gibson/world.ini
    //   sharing=true               be found by, and pair with, other Gibsons on the network
    //   share=~/Public             the one folder paired machines can browse and send into
    //   hosts=203.0.113.7, gibson@gpu.example.com:2222
    //                              computers to reach by address, beyond the network's beacons
    //                              (rented servers): asked every 30 s; Add Computer… adds them
    //   remote-commands=false      paired computers may run any command here (off until set)
    //   web-terminals=false        commands run in tmux, and a browser on the network (with the
    //                              PIN Gibson shows) can see and type into them (off until set)
    //   web-port=47616             the port that page is served on
    //   ssh-port=22                where this computer's ssh listens, told to the others (Gibson
    //                              has no port of its own: computers reach it by logging in)
    //   stocks=false               S&P 500 and MSFT as mountains past the river (off until set)
    //   scan-devices=false         the devices on the local network on the near bank: the neighbour
    //                              table, filled by a gentle sweep every 10 min (off until set)
    //   scan-wifi=false            the Wi-Fi networks in range at the near bank's water edge (off until set)
    //   stocks-range=1d            how far back the candles go: 1d, 3d or 7d
    //   stocks-pace=1h             how often they are fetched: 1h, 1m or 5s
    //   cpu-model=                 a model on top of the CPU prism, shown to paired computers too:
    //                              a model file (~/models/robot.glb), or the key Gibson saved it as
    //   updates=ask                a paired computer sends a new Gibson: ask, auto (build it
    //                              without asking) or off
    //   generate=false             paired computers may run generation jobs here (full access as you)
    //   gen-command=tm worker      the worker those jobs run: `<gen-command> caps`, `<gen-command> run <job>`
    //   gen-timeout=3600           seconds before a job is stopped
    //   gen-jobs-kept=100          ended detached jobs kept until fetched (1 to 500); past that the
    //                              oldest is removed, files and all; read again while Gibson runs
    //   gen-jobs=1                 jobs at once, attached and detached together
    //   gen-memory-max=auto        the most memory one job may use before it alone is killed: auto
    //                              (all but max(4 GB, 10%)), off, 96G, 512M or 80%
    //   llm-api=false              serve an OpenAI-compatible endpoint on 127.0.0.1 that sends each
    //                              request to a paired computer serving the model
    //   llm-api-port=47617         the port of that endpoint
    //   llm-serve=false            paired computers may use this computer's language model server
    //   llm-backend=http://127.0.0.1:11434   that server (Ollama, llama-server, vLLM...)
    //   llm-streams=4              requests it takes at once (1 to 16)
    //
    //   [gen-resources]            slots per resource a job may need (`--needs gpu`); a job
    //   gpu=1                      that names none needs `cpu`; one not listed is bounded only
    //   cpu=2                      by gen-jobs; 0 refuses the jobs that need it
    //
    //   [gen-capabilities]         what this computer offers a job (`--requires blender`), and
    //   blender=Blender 5.3        what and which version: names as for resources, the text
    //                              free (at most 256 bytes); a job requiring one not listed is refused;
    //                              read again while Gibson runs, when the file changed (GenCapabilitiesReader)
    //
    //   [icons]
    //   claude=~/.local/share/gibson/icons/claude.svg   a picture for a command or an app
    //   cursor=~/.local/share/gibson/icons/cursor.svg   with this name, when it has none
    struct Config
    {
        std::string root;
        bool showHidden{false};
        int maxItems{2000};
        bool telemetry{true};
        bool windowPreviews{true};
        // A weak computer: slower animation, and no roaming figures or window pictures unless asked for.
        bool lowPower{false};
        // The desktop has stepped aside. The GNOME extension does not show the window, and
        // gibson is this computer's Gibson until `gibson-desktop --desktop`.
        bool headlessOnly{false};
        // Services and workers wander the scene (Ctrl sends them home).
        bool figuresRoam{true};
        std::string terminal;
        std::string world;
        std::string models;
        // Other Gibsons on the network find this one, and may browse and fill `share`
        // once paired.
        bool sharing{true};
        std::string share;
        // Computers reached by address ("host" or "host:port"), in the order given.
        std::vector<std::string> hosts;
        // Paired computers may run any command on this one, in a terminal they see.
        bool remoteCommands{false};
        // A browser on the network may attach to the terminals of commands run here.
        bool webTerminals{false};
        int webPort{47616};
        bool llmApi{false};
        int llmApiPort{47617};
        bool llmServe{false};
        std::string llmBackend{"http://127.0.0.1:11434"};
        int llmStreams{4};
        int sshPort{22};
        // S&P 500 and MSFT candles on an island past the river.
        bool stocks{false};
        // The devices on the local network, and the Wi-Fi networks in range.
        bool scanDevices{false};
        bool scanWifi{false};
        // "1d", "3d" or "7d". How far back those candles go.
        std::string stockSpan{"1d"};
        // "1h", "1m" or "5s". How often they are fetched.
        std::string stockPace{"1h"};
        // The model on the CPU prism: a model file (home expanded), or a
        // ModelStore key; empty for a plain prism.
        std::string cpuModel;
        // What to do with a new Gibson a paired computer sends: "ask", "auto" or "off".
        std::string updates{"ask"};
        // Paired computers may run asset generation jobs here, through `genCommand`
        // (empty: none is set up), each for at most `genTimeout` seconds.
        bool generate{false};
        std::string genCommand;
        int genTimeout{3600};
        // How many jobs run at once (at least 1), and the slots of each
        // resource they may need ([gen-resources]; names folded to lower case).
        int genJobs{1};
        // The memory cap of each job (`gen-memory-max`, JobScope.h: JobMemoryMax); empty: auto.
        std::string genMemoryMax;
        std::map<std::string, int> genResources;
        // What jobs may require here ([gen-capabilities]; names folded to lower
        // case), each with what it is: "ComfyUI 0.44, Qwen-Image 2.1 int8".
        std::map<std::string, std::string> genCapabilities;
        // A picture for a command name or a desktop id that has none of its own.
        std::map<std::string, std::string> icons;

        static Config Load();
        // Only hosts=, read again each time (cheap: the share service asks every round).
        static std::vector<std::string> LoadHosts();
        // gen-jobs-kept as gibson.conf says it now; 100 when it does not (or says less than 1).
        static int LoadGenEndedKept();
        // Only [gen-capabilities], as a reader to call each time they are wanted: it
        // reads gibson.conf (`path`, or the user's) again and parses it only when its
        // text changed, so a running Gibson offers what the file says now and warns
        // of a bad entry once per change. Thread-safe.
        static std::function<std::map<std::string, std::string>()> GenCapabilitiesReader();
        static std::function<std::map<std::string, std::string>()> GenCapabilitiesReader(std::string path);
        // "a, b;c  d" as its entries, trimmed, each once.
        static std::vector<std::string> ParseHosts(const std::string& text);
        // gibson.conf's text with hosts= set to `hosts` (removed when empty), the rest kept.
        static std::optional<std::string> WithHosts(const std::string& data, const std::vector<std::string>& hosts);
        static bool SaveHosts(const std::vector<std::string>& hosts);
        // Where things go when gibson.conf does not say: the desktop folder, the
        // config folder, the first terminal installed.
        static Config Defaults();
        // gibson.conf's text applied over `defaults`; "~" expands to `home`, and a
        // root that is not a folder is ignored.
        static Config Parse(const std::string& data, Config defaults, const std::string& home);

        // Remembers in gibson.conf whether window previews show. False when it
        // could not be written.
        static bool SaveWindowPreviews(bool shown);
        // gibson.conf's text with that setting, the rest kept, comments too.
        // Nothing when the text is not a key file: it is the user's to fix.
        static std::optional<std::string> WithWindowPreviews(const std::string& data, bool shown);
        // The same for web-terminals: `data` with that key set, for the file to be rewritten.
        // The same for figures-roam.
        static std::optional<std::string> WithFiguresRoam(const std::string& data, bool on);
        static bool SaveFiguresRoam(bool on);
        // The same for remote-commands.
        static std::optional<std::string> WithRemoteCommands(const std::string& data, bool on);
        static bool SaveRemoteCommands(bool on);
        // The same for low-power.
        static std::optional<std::string> WithLowPower(const std::string& data, bool on);
        static bool SaveLowPower(bool on);
        // The same for headless-only.
        static std::optional<std::string> WithHeadlessOnly(const std::string& data, bool on);
        static bool SaveHeadlessOnly(bool on);
        static std::optional<std::string> WithWebTerminals(const std::string& data, bool on);
        static bool SaveWebTerminals(bool on);
        // The same for stocks.
        static std::optional<std::string> WithStocks(const std::string& data, bool on);
        static bool SaveStocks(bool on);
        // The same for scan-devices and scan-wifi.
        static std::optional<std::string> WithScanDevices(const std::string& data, bool on);
        static bool SaveScanDevices(bool on);
        static std::optional<std::string> WithScanWifi(const std::string& data, bool on);
        static bool SaveScanWifi(bool on);
        // The same for stocks-range ("1d", "3d", "7d") and stocks-pace ("1h", "1m", "5s").
        static std::optional<std::string> WithStockSpan(const std::string& data, const std::string& span);
        static bool SaveStockSpan(const std::string& span);
        static std::optional<std::string> WithStockPace(const std::string& data, const std::string& pace);
        static bool SaveStockPace(const std::string& pace);
        // The same for cpu-model (empty clears it).
        static std::optional<std::string> WithCpuModel(const std::string& data, const std::string& model);
        static bool SaveCpuModel(const std::string& model);
    };
}
