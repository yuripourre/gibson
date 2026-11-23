#include "HostActions.h"

#include "Config.h"
#include "DataPaths.h"
#include "FormDialog.h"
#include "Names.h"
#include "ShareUri.h"
#include "UpdateCommands.h"
#include "Window.h"

#include <fcntl.h>
#include <glib/gstdio.h>
#include <unistd.h>

#include <algorithm>
#include <functional>

namespace Gibson
{
    namespace
    {
        constexpr const char* InstallerScript = "vps-install.sh";
        constexpr const char* AskpassScript = "ssh-askpass";
        // This computer's SSH keys, in the order ssh offers them; the first is made when there is none.
        constexpr const char* KeyNames[] = {"id_ed25519", "id_ecdsa", "id_rsa"};
        constexpr const char* AddAction = "add-computer";
        constexpr const char* RemoveAction = "peer-remove-host";
        // How long the door may take to appear once Gibson runs there, and how
        // often (and how many times) the code is offered there while the request
        // makes its way into that computer's queue.
        constexpr int DoorWaitSeconds = 60;
        constexpr int AcceptAttempts = 10;
        constexpr guint AcceptRetryMs = 1000;

        std::string LogPath(const std::string& host)
        {
            g_autofree char* path = g_build_filename(g_get_user_data_dir(), "gibson", "vps", (host + ".log").c_str(), nullptr);
            return path;
        }

        std::string FirstLine(const std::string& text)
        {
            const size_t end = text.find('\n');
            return SanitizeText(end == std::string::npos ? text : text.substr(0, end), MaxNameBytes);
        }

        struct ProgramJob
        {
            std::weak_ptr<int> alive;
            std::function<void(bool ok, const std::string& out)> done;
        };

        using Environment = std::vector<std::pair<std::string, std::string>>;

        // Runs `argv` (with `environment` added, and `input` on its standard input) and gives
        // its exit (0 or not) and what it printed, on the main loop.
        void RunProgram(const std::vector<std::string>& argv, std::weak_ptr<int> alive, std::function<void(bool, const std::string&)> done,
            const Environment& environment = {}, const std::string& input = {})
        {
            std::vector<const char*> raw;
            for (const std::string& part : argv)
            {
                raw.push_back(part.c_str());
            }
            raw.push_back(nullptr);
            g_autoptr(GSubprocessLauncher) launcher = g_subprocess_launcher_new(
                static_cast<GSubprocessFlags>(G_SUBPROCESS_FLAGS_STDIN_PIPE | G_SUBPROCESS_FLAGS_STDOUT_PIPE | G_SUBPROCESS_FLAGS_STDERR_MERGE));
            for (const auto& [name, value] : environment)
            {
                g_subprocess_launcher_setenv(launcher, name.c_str(), value.c_str(), TRUE);
            }
            g_autoptr(GError) error = nullptr;
            GSubprocess* process = g_subprocess_launcher_spawnv(launcher, raw.data(), &error);
            if (process == nullptr)
            {
                done(false, error ? error->message : "could not start " + argv.front());
                return;
            }
            auto* job = new ProgramJob{std::move(alive), std::move(done)};
            g_subprocess_communicate_utf8_async(process, input.c_str(), nullptr,
                [](GObject* source, GAsyncResult* result, gpointer data) {
                    std::unique_ptr<ProgramJob> job{static_cast<ProgramJob*>(data)};
                    GSubprocess* process = G_SUBPROCESS(source);
                    g_autofree char* out = nullptr;
                    const bool ran = g_subprocess_communicate_utf8_finish(process, result, &out, nullptr, nullptr);
                    const bool ok = ran && g_subprocess_get_successful(process);
                    g_object_unref(process);
                    if (!job->alive.expired())
                    {
                        job->done(ok, out ? out : "");
                    }
                },
                job);
        }

        struct LineReader
        {
            std::weak_ptr<int> alive;
            std::function<void(const std::string& line)> line;
            std::function<void(bool ok)> ended;
            GSubprocess* process{};
            GDataInputStream* stream{};
        };

        void ReadNextLine(LineReader* reader);

        void OnLine(GObject* source, GAsyncResult* result, gpointer data)
        {
            auto* reader = static_cast<LineReader*>(data);
            g_autofree char* line = g_data_input_stream_read_line_finish_utf8(G_DATA_INPUT_STREAM(source), result, nullptr, nullptr);
            if (line != nullptr)
            {
                if (!reader->alive.expired())
                {
                    reader->line(line);
                }
                ReadNextLine(reader);
                return;
            }
            // The end of its output: then its exit.
            g_subprocess_wait_async(reader->process, nullptr,
                [](GObject* process, GAsyncResult* waited, gpointer data) {
                    std::unique_ptr<LineReader> reader{static_cast<LineReader*>(data)};
                    const bool ok = g_subprocess_wait_finish(G_SUBPROCESS(process), waited, nullptr) &&
                                    g_subprocess_get_successful(G_SUBPROCESS(process));
                    g_object_unref(reader->stream);
                    g_object_unref(reader->process);
                    if (!reader->alive.expired())
                    {
                        reader->ended(ok);
                    }
                },
                reader);
        }

        void ReadNextLine(LineReader* reader)
        {
            g_data_input_stream_read_line_async(reader->stream, G_PRIORITY_DEFAULT, nullptr, OnLine, reader);
        }
    }

    struct HostActions::Setup
    {
        SshTarget target;
        // Only until this computer's key is there; wiped then.
        std::string password;
        std::string account;
        std::string entry;
        bool install{};
        std::string fingerprint;
        std::string name;
        std::string failure;
        // Its notification: the id once shown, and the text to show when it is.
        uint32_t note{};
        bool noted{};
        std::string title;
        std::string body;
        guint timer{};
        gint64 deadline{};

        ~Setup()
        {
            if (timer != 0)
            {
                g_source_remove(timer);
            }
        }
    };

    HostActions::HostActions(AppContext& app, ShareHost& host, const PeerDirectory& peers, ShareNotifier& notifier)
        : m_app{app}
        , m_host{host}
        , m_peers{peers}
        , m_notifier{notifier}
    {
    }

    // An installer still running goes on by itself (it can be run again); only its reports stop.
    HostActions::~HostActions() = default;

    void HostActions::Register(ActionRegistry& actions)
    {
        actions.Add(AddAction, [this](const std::string&) { Ask(); });
        actions.Add(RemoveAction, [this](const std::string& uri) { Remove(uri); });
    }

    HostActions::Setup* HostActions::Find(const std::string& key)
    {
        const auto found = m_setups.find(key);
        return found == m_setups.end() ? nullptr : found->second.get();
    }

    void HostActions::Ask()
    {
        if (!m_host.Service())
        {
            return;
        }
        std::vector<Field> fields{
            {"SSH address", "", "root@203.0.113.7", true, false},
            {"Password", "", "the provider's, if your SSH key is not there yet", false, false, true},
            {"Gibson's account there", DefaultGibsonAccount, DefaultGibsonAccount, true, false},
            {"Set Gibson up there (packages, a user, TCP port 41795 opened)", "1", "", false, true},
        };
        AskForFields(m_app.window ? m_app.window->Gtk() : nullptr, "Add a Computer", "_Add", std::move(fields),
            [this, alive = std::weak_ptr<int>(m_alive)](std::optional<std::vector<std::string>> values) {
                if (alive.expired() || !values || values->size() < 4)
                {
                    return;
                }
                const auto target = ParseSshTarget((*values)[0]);
                std::string password = (*values)[1];
                const std::string account = (*values)[2];
                if (!target || !ValidAccount(account))
                {
                    ShowAlert(m_app.window ? m_app.window->Gtk() : nullptr, "Not an address Gibson can use",
                        "Give the SSH address as root@203.0.113.7 (or a host name), and a plain user name for Gibson's account.", {"Close"},
                        nullptr, nullptr);
                    return;
                }
                Begin(*target, password, account, !(*values)[3].empty());
                std::fill(password.begin(), password.end(), '\0');
            });
    }

    void HostActions::Begin(const SshTarget& target, const std::string& password, const std::string& account, bool install)
    {
        ShareService* service = m_host.Service();
        if (!service)
        {
            return;
        }
        const std::string key = target.host;
        if (Find(key) != nullptr)
        {
            m_notifier.Note("Already adding " + key, "Its setup is under way; its notification says how it goes.", {}, nullptr);
            return;
        }
        auto setup = std::make_unique<Setup>();
        setup->target = target;
        setup->password = password;
        setup->account = account;
        setup->entry = target.host;
        setup->install = install;
        Setup& added = *setup;
        m_setups[key] = std::move(setup);

        std::vector<std::string> hosts = Config::LoadHosts();
        if (std::find(hosts.begin(), hosts.end(), added.entry) == hosts.end())
        {
            hosts.push_back(added.entry);
            if (!Config::SaveHosts(hosts))
            {
                Finish(key, "Cannot add " + key, "gibson.conf could not be written.");
                return;
            }
        }
        service->ProbeHostsNow();
        CheckHostKey(added);
    }

    void HostActions::CheckHostKey(Setup& setup)
    {
        const std::string key = setup.target.host;
        RunProgram(KnownHostArgv(setup.target), m_alive, [this, key](bool known, const std::string&) {
            Setup* setup = Find(key);
            if (setup == nullptr)
            {
                return;
            }
            if (known)
            {
                // ssh checks it against the one kept, and stops if it changed.
                GetAccess(*setup);
                return;
            }
            Say(*setup, "Adding " + key, "Asking it for its SSH host key…");
            RunProgram(KeyscanArgv(setup->target), m_alive, [this, key](bool, const std::string& out) {
                Setup* setup = Find(key);
                if (setup == nullptr)
                {
                    return;
                }
                const std::vector<HostKey> keys = ParseKeyscan(out);
                if (keys.empty())
                {
                    Finish(key, "Could not reach " + key, "It did not answer on SSH port " + std::to_string(setup->target.port) + ".");
                    return;
                }
                // Asked before the password or anything else goes there: someone between
                // here and there could otherwise answer as it, take the password, and pair.
                std::string listed;
                for (const HostKey& hostKey : keys)
                {
                    listed += "\n" + hostKey.type + "  " + hostKey.fingerprint;
                }
                ShowAlert(m_app.window ? m_app.window->Gtk() : nullptr, "Is this " + key + "?",
                    "This computer has not talked to " + key + " over SSH before. It answers with these host keys:\n" + listed +
                        "\n\nIf your provider's panel or console shows the host key, check it matches before going on. "
                        "Gibson remembers it, and stops if it ever changes.",
                    {"Cancel", "Trust It"}, nullptr, [this, key, keys, alive = std::weak_ptr<int>(m_alive)](int chosen) {
                        if (alive.expired() || Find(key) == nullptr)
                        {
                            return;
                        }
                        if (chosen != 1)
                        {
                            Finish(key, "Not added: " + key, "Its host key was not trusted.");
                            return;
                        }
                        TrustHostKey(key, keys);
                    });
            });
        });
    }

    void HostActions::TrustHostKey(const std::string& key, const std::vector<HostKey>& keys)
    {
        Setup* setup = Find(key);
        if (setup == nullptr)
        {
            return;
        }
        g_autofree char* folder = g_build_filename(g_get_home_dir(), ".ssh", nullptr);
        g_mkdir_with_parents(folder, 0700);
        g_autofree char* path = g_build_filename(folder, "known_hosts", nullptr);
        std::string lines;
        for (const HostKey& hostKey : keys)
        {
            lines += hostKey.line + "\n";
        }
#ifdef O_CLOEXEC
        constexpr int Flags = O_WRONLY | O_CREAT | O_APPEND | O_CLOEXEC;
#else
        constexpr int Flags = O_WRONLY | O_CREAT | O_APPEND;
#endif
        const int fd = g_open(path, Flags, 0600);
        const bool written = fd >= 0 && write(fd, lines.data(), lines.size()) == static_cast<ssize_t>(lines.size());
        if (fd >= 0)
        {
            close(fd);
        }
        if (!written)
        {
            Finish(key, "Cannot add " + key, std::string("Its host key could not be kept in ") + path + ".");
            return;
        }
        GetAccess(*setup);
    }

    void HostActions::GetAccess(Setup& setup)
    {
        const std::string key = setup.target.host;
        Say(setup, "Adding " + key, "Logging in over SSH…");
        RunProgram(SshArgv(setup.target, setup.target.user, "true"), m_alive, [this, key](bool ok, const std::string&) {
            Setup* setup = Find(key);
            if (setup == nullptr)
            {
                return;
            }
            // The key works already, or there is no password to put it there with:
            // the next step says so if it cannot log in.
            if (ok || setup->password.empty())
            {
                Proceed(*setup);
                return;
            }
            UseKey(key);
        });
    }

    void HostActions::UseKey(const std::string& key)
    {
        g_autofree char* folder = g_build_filename(g_get_home_dir(), ".ssh", nullptr);
        for (const char* name : KeyNames)
        {
            g_autofree char* path = g_strdup_printf("%s/%s.pub", folder, name);
            g_autofree char* line = nullptr;
            if (g_file_get_contents(path, &line, nullptr, nullptr))
            {
                if (const std::string publicKey = PublicKeyOf(line); !publicKey.empty())
                {
                    TryPassword(key, publicKey, 0);
                    return;
                }
            }
        }
        // None yet: this computer's first SSH key, with no passphrase (Gibson logs in unattended).
        g_mkdir_with_parents(folder, 0700);
        g_autofree char* made = g_build_filename(folder, KeyNames[0], nullptr);
        RunProgram({"ssh-keygen", "-q", "-t", "ed25519", "-N", "", "-C", "gibson", "-f", made}, m_alive,
            [this, key, pub = std::string(made) + ".pub"](bool ok, const std::string& out) {
                g_autofree char* line = nullptr;
                const std::string publicKey = ok && g_file_get_contents(pub.c_str(), &line, nullptr, nullptr) ? PublicKeyOf(line) : std::string();
                if (publicKey.empty())
                {
                    Finish(key, "Cannot add " + key, "This computer has no SSH key, and ssh-keygen could not make one: " + FirstLine(out));
                    return;
                }
                TryPassword(key, publicKey, 0);
            });
    }

    void HostActions::TryPassword(const std::string& key, const std::string& publicKey, size_t account)
    {
        Setup* setup = Find(key);
        if (setup == nullptr)
        {
            return;
        }
        const std::vector<std::string> accounts = PasswordAccounts(setup->target);
        if (account >= accounts.size())
        {
            std::string tried;
            for (const std::string& name : accounts)
            {
                tried += (tried.empty() ? "" : ", ") + name;
            }
            Finish(key, "Could not log in to " + key,
                "The password was refused (tried " + tried + "). Check it in the provider's panel, or reset it there; some providers "
                "also turn off password logins over SSH.");
            return;
        }
        std::string askpass = ShareDataFile(AskpassScript);
        if (askpass.empty())
        {
            const std::string source = FindSourceTree();
            g_autofree char* inTree = source.empty() ? nullptr : g_build_filename(source.c_str(), "scripts", AskpassScript, nullptr);
            askpass = inTree && g_file_test(inTree, G_FILE_TEST_IS_EXECUTABLE) ? inTree : "";
        }
        if (askpass.empty())
        {
            Finish(key, "Cannot add " + key, "Its password helper is missing here. Run make install from the source folder once.");
            return;
        }
        Say(*setup, "Adding " + key, "Putting this computer's SSH key there, as " + accounts[account] + "…");
        // The password reaches ssh through the helper and the remote script through its
        // standard input: never a command line, never a file.
        const Environment environment{{"SSH_ASKPASS", askpass}, {"SSH_ASKPASS_REQUIRE", "force"}, {"GIBSON_SSH_PASSWORD", setup->password},
            {"DISPLAY", g_getenv("DISPLAY") ? g_getenv("DISPLAY") : ":0"}};
        RunProgram(PasswordSshArgv(setup->target, accounts[account], KeyInstallScript(publicKey)), m_alive,
            [this, key, publicKey, account, accounts](bool, const std::string& out) {
                Setup* setup = Find(key);
                if (setup == nullptr)
                {
                    return;
                }
                if (out.find("KEY-OK") == std::string::npos)
                {
                    TryPassword(key, publicKey, account + 1);
                    return;
                }
                // root has the key too (sudo): the setup logs in as root from now on.
                setup->target.user = out.find("ROOT-KEY-OK") != std::string::npos ? "root" : accounts[account];
                std::fill(setup->password.begin(), setup->password.end(), '\0');
                setup->password.clear();
                Proceed(*setup);
            },
            environment, setup->password + "\n");
    }

    void HostActions::Proceed(Setup& setup)
    {
        if (setup.install)
        {
            RunInstaller(setup);
        }
        else
        {
            AskWhoItIs(setup);
        }
    }

    void HostActions::RunInstaller(Setup& setup)
    {
        const std::string key = setup.target.host;
        const std::string source = FindSourceTree();
        std::string script = ShareDataFile(InstallerScript);
        if (script.empty() && !source.empty())
        {
            g_autofree char* inTree = g_build_filename(source.c_str(), "scripts", InstallerScript, nullptr);
            script = g_file_test(inTree, G_FILE_TEST_IS_REGULAR) ? inTree : "";
        }
        if (source.empty() || script.empty())
        {
            Finish(key, "Cannot set up " + key, "This Gibson does not know where its source is. Run make install from the source folder once.");
            return;
        }
        const std::vector<std::string> argv = InstallerArgv(script, setup.target, setup.account, source, LogPath(key));
        std::vector<const char*> raw;
        for (const std::string& part : argv)
        {
            raw.push_back(part.c_str());
        }
        raw.push_back(nullptr);
        g_autoptr(GError) error = nullptr;
        GSubprocess* process = g_subprocess_newv(raw.data(), static_cast<GSubprocessFlags>(G_SUBPROCESS_FLAGS_STDOUT_PIPE | G_SUBPROCESS_FLAGS_STDERR_SILENCE), &error);
        if (process == nullptr)
        {
            Finish(key, "Cannot set up " + key, error ? error->message : "The installer did not start.");
            return;
        }
        Say(setup, "Setting up " + key, "Logging in over SSH…");
        auto* reader = new LineReader;
        reader->alive = m_alive;
        reader->line = [this, key](const std::string& line) { OnInstallLine(key, line); };
        reader->ended = [this, key](bool ok) { OnInstallerExit(key, ok); };
        reader->process = process;
        reader->stream = g_data_input_stream_new(g_subprocess_get_stdout_pipe(process));
        ReadNextLine(reader);
    }

    void HostActions::OnInstallLine(const std::string& key, const std::string& line)
    {
        Setup* setup = Find(key);
        if (setup == nullptr)
        {
            return;
        }
        const InstallLine parsed = ParseInstallLine(line);
        switch (parsed.kind)
        {
        case InstallLine::Kind::Step:
            Say(*setup, "Setting up " + key + " · " + std::to_string(parsed.step) + " of " + std::to_string(parsed.total),
                SanitizeText(parsed.text, MaxNameBytes));
            break;
        case InstallLine::Kind::Done:
            setup->fingerprint = parsed.fingerprint;
            setup->name = SanitizeText(parsed.name, MaxPeerNameBytes);
            break;
        case InstallLine::Kind::Failed:
            setup->failure = SanitizeText(parsed.text, MaxNameBytes);
            break;
        case InstallLine::Kind::Other:
            break;
        }
    }

    void HostActions::OnInstallerExit(const std::string& key, bool ok)
    {
        Setup* setup = Find(key);
        if (setup == nullptr)
        {
            return;
        }
        if (!ok || setup->fingerprint.empty())
        {
            const std::string why = setup->failure.empty() ? std::string("The setup stopped.") : setup->failure;
            Finish(key, "Could not set up " + key, why + " The details are in " + LogPath(key) + ".");
            return;
        }
        WaitForDoor(*setup);
    }

    void HostActions::AskWhoItIs(Setup& setup)
    {
        const std::string key = setup.target.host;
        Say(setup, "Adding " + key, "Asking Gibson there who it is…");
        RunProgram(SshArgv(setup.target, setup.account, HeadlessCommand("status")), m_alive, [this, key](bool ok, const std::string& out) {
            Setup* setup = Find(key);
            if (setup == nullptr)
            {
                return;
            }
            setup->fingerprint = ok ? FingerprintInStatus(out) : std::string();
            if (setup->fingerprint.empty())
            {
                Finish(key, "Could not reach Gibson on " + key,
                    "Over SSH as " + setup->account + ": " + (out.empty() ? std::string("no answer") : FirstLine(out)) +
                        ". Tick “Set Gibson up there” to install it.");
                return;
            }
            WaitForDoor(*setup);
        });
    }

    void HostActions::WaitForDoor(Setup& setup)
    {
        const std::string key = setup.target.host;
        Say(setup, "Connecting to " + key, "Gibson runs there; waiting for its door…");
        if (ShareService* service = m_host.Service())
        {
            service->ProbeHostsNow();
        }
        setup.deadline = g_get_monotonic_time() + static_cast<gint64>(DoorWaitSeconds) * G_USEC_PER_SEC;
        struct Wait
        {
            HostActions* self;
            std::weak_ptr<int> alive;
            std::string key;
        };
        setup.timer = g_timeout_add_seconds_full(G_PRIORITY_DEFAULT, 1,
            [](gpointer data) -> gboolean {
                auto* wait = static_cast<Wait*>(data);
                if (wait->alive.expired())
                {
                    return G_SOURCE_REMOVE;
                }
                HostActions* self = wait->self;
                Setup* setup = self->Find(wait->key);
                if (setup == nullptr)
                {
                    return G_SOURCE_REMOVE;
                }
                // Only the computer SSH vouched for: another answering at that address is not paired.
                const PeerView* door = self->m_peers.Find(setup->fingerprint);
                if (door != nullptr && door->paired)
                {
                    setup->timer = 0;
                    const std::string name = SanitizeText(door->name, MaxPeerNameBytes);
                    self->Finish(wait->key, (setup->install ? "Updated " : "Already paired with ") + name,
                        "Its pad stands in front of the river. Send it work with gibson-run --peer auto.");
                    return G_SOURCE_REMOVE;
                }
                if (door != nullptr)
                {
                    setup->timer = 0;
                    self->PairWith(*setup);
                    return G_SOURCE_REMOVE;
                }
                if (g_get_monotonic_time() > setup->deadline)
                {
                    setup->timer = 0;
                    self->Finish(wait->key, "No answer from Gibson on " + wait->key,
                        "Gibson runs there, but its port 41795 (TCP) does not answer from here. Allow it in the provider's firewall; "
                        "the door appears by itself once it does.");
                    return G_SOURCE_REMOVE;
                }
                return G_SOURCE_CONTINUE;
            },
            new Wait{this, m_alive, key}, [](gpointer data) { delete static_cast<Wait*>(data); });
    }

    void HostActions::PairWith(Setup& setup)
    {
        ShareService* service = m_host.Service();
        const std::string key = setup.target.host;
        if (!service)
        {
            Finish(key, "Not paired with " + key, "Sharing stopped.");
            return;
        }
        const std::string name = SanitizeText(m_peers.NameOf(setup.fingerprint), MaxPeerNameBytes);
        Say(setup, "Pairing with " + name, "Checking the code over SSH…");
        auto offered = std::make_shared<bool>(false);
        service->Pair(setup.fingerprint, [this, key, name, offered, alive = std::weak_ptr<int>(m_alive)](const PairProgress& progress) {
            if (alive.expired())
            {
                return;
            }
            if (!progress.finished)
            {
                if (!progress.code.empty() && !*offered)
                {
                    *offered = true;
                    // The fingerprint came over SSH and the link is pinned to it, so
                    // this side knows who answered; the code is accepted there over SSH.
                    if (progress.confirm)
                    {
                        progress.confirm(true);
                    }
                    Accept(key, progress.code, 0);
                }
                return;
            }
            if (progress.accepted)
            {
                Finish(key, "Paired with " + name, "Its pad stands in front of the river. Send it work with gibson-run --peer auto.");
                return;
            }
            Finish(key, "Not paired with " + name, progress.error.empty() ? std::string("It did not accept.") : SanitizeText(progress.error, MaxNameBytes));
        });
    }

    void HostActions::Accept(const std::string& key, const std::string& code, int attempt)
    {
        Setup* setup = Find(key);
        if (setup == nullptr)
        {
            return;
        }
        RunProgram(SshArgv(setup->target, setup->account, HeadlessCommand("accept " + code)), m_alive,
            [this, key, code, attempt](bool ok, const std::string&) {
                if (ok || attempt + 1 >= AcceptAttempts || Find(key) == nullptr)
                {
                    // Not taken there: the pairing ends unanswered, and says so.
                    return;
                }
                struct Retry
                {
                    HostActions* self;
                    std::weak_ptr<int> alive;
                    std::string key;
                    std::string code;
                    int attempt;
                };
                g_timeout_add_full(G_PRIORITY_DEFAULT, AcceptRetryMs,
                    [](gpointer data) -> gboolean {
                        auto* retry = static_cast<Retry*>(data);
                        if (!retry->alive.expired())
                        {
                            retry->self->Accept(retry->key, retry->code, retry->attempt);
                        }
                        return G_SOURCE_REMOVE;
                    },
                    new Retry{this, m_alive, key, code, attempt + 1}, [](gpointer data) { delete static_cast<Retry*>(data); });
            });
    }

    void HostActions::Say(Setup& setup, const std::string& title, const std::string& body)
    {
        setup.title = title;
        setup.body = body;
        if (setup.note != 0)
        {
            UpdateNotification(setup.note, title, body, nullptr);
            return;
        }
        if (setup.noted)
        {
            // Shown when its id comes.
            return;
        }
        setup.noted = true;
        const std::string key = setup.target.host;
        m_notifier.Note(title, body, {}, nullptr, [this, key, alive = std::weak_ptr<int>(m_alive)](uint32_t id) {
            Setup* setup = alive.expired() ? nullptr : Find(key);
            if (setup == nullptr)
            {
                return;
            }
            setup->note = id;
            UpdateNotification(id, setup->title, setup->body, nullptr);
        });
    }

    void HostActions::Finish(const std::string& key, const std::string& title, const std::string& body)
    {
        const auto found = m_setups.find(key);
        const uint32_t note = found != m_setups.end() ? found->second->note : 0;
        if (found != m_setups.end())
        {
            m_setups.erase(found);
        }
        if (note == 0)
        {
            m_notifier.Note(title, body, {}, nullptr);
            return;
        }
        // An older extension cannot update it: a new one then.
        UpdateNotification(note, title, body, [this, title, body, alive = std::weak_ptr<int>(m_alive)](bool updated) {
            if (!updated && !alive.expired())
            {
                m_notifier.Note(title, body, {}, nullptr);
            }
        });
    }

    void HostActions::Remove(const std::string& uri)
    {
        const auto ref = ParseShareUri(uri);
        ShareService* service = m_host.Service();
        const PeerView* peer = ref ? m_peers.Find(ref->fingerprint) : nullptr;
        if (!service || peer == nullptr || peer->host.empty())
        {
            return;
        }
        const std::string entry = peer->host;
        const std::string fingerprint = peer->fingerprint;
        const std::string name = SanitizeText(peer->name, MaxPeerNameBytes);
        std::vector<std::string> hosts = Config::LoadHosts();
        std::erase(hosts, entry);
        if (!Config::SaveHosts(hosts))
        {
            m_notifier.Note("Cannot remove " + name, "gibson.conf could not be written.", {}, nullptr);
            return;
        }
        if (service->IsPaired(fingerprint))
        {
            service->Forget(fingerprint);
        }
        m_notifier.Note("Removed " + name,
            "Gibson no longer reaches for " + entry + ". It still runs there: to take it off, run make uninstall in ~/git/gibson there.", {},
            nullptr);
    }
}
