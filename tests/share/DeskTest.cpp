// The desk link (src/desk): the desktop as a shell over the Gibson service. The wire's
// structs go through and back whole; and a desktop attached to a real service drives it
// against a second computer as it would drive the service in its own process.

#include "DeskClient.h"
#include "DeskServer.h"
#include "DeskWire.h"

#include "ServiceFixture.h"

#include <glib/gstdio.h>

namespace Gibson
{
    namespace
    {
        PeerView FullPeer()
        {
            PeerView peer;
            peer.fingerprint = std::string(64, 'a');
            peer.name = "studio\nwith a newline \\ and a backslash";
            peer.address = "192.168.1.20";
            peer.port = 2222;
            peer.user = "yuri";
            peer.state = PeerState::CannotConnect;
            peer.self = true;
            peer.paired = true;
            peer.lastSeen = 1734567890.25;
            peer.stats = {42, 16, 12.5e9, 64e9, {{"Radeon", 1e9, 16e9, false}, {"Intel", 2e8, 8e9, true}}, {{"/", 1e11, 5e11}}, true,
                {{22, PortListening | PortExposed}, {8080, PortInstalled}}};
            peer.progress = 0.5f;
            peer.progressNote = "photo.jpg";
            peer.filesDone = 3;
            peer.filesTotal = 9;
            peer.queued = 2;
            peer.waiting = {"a", "", "c"};
            peer.commands = {{"id1", "build", "make -j8", "~/src"}};
            peer.gen.running = true;
            peer.gen.label = "clay human views";
            peer.gen.progress = 0.25f;
            peer.gen.message = "rendering";
            peer.gen.elapsed = 12.75;
            peer.gen.worker = "blender";
            peer.gen.lines = {"line one", "line two"};
            peer.gen.key = "attached-2";
            peer.gen.queued = 1;
            peer.gen.limit = 4;
            peer.gen.gpu = true;
            peer.gen.gpuSlots = 1;
            peer.gen.id = "abcdefgh1234";
            peer.gen.line = {{"next", "id2", true, false}};
            peer.otherGen = {peer.gen};
            peer.workers = {{"blender", false, "busy", "run,image"}};
            peer.portNames = {{8188, "ComfyUI", "python3"}};
            peer.webPort = 7681;
            peer.prismModel = std::string(64, 'f');
            peer.celsius = 65;
            peer.llmModels = {"qwen3", "llama"};
            peer.links = {{"wlan0", "192.168.1.5", 'w', true}, {"tun0", "", 'v', false}};
            peer.host = "rented.example.org";
            peer.show = true;
            peer.transfer.running = true;
            peer.transfer.label = "send";
            peer.updateSending = true;
            peer.hasIsland = true;
            peer.islandX = -3.5f;
            peer.islandZ = 7.25f;
            peer.locked = true;
            return peer;
        }

        bool SamePeer(const PeerView& a, const PeerView& b)
        {
            return Desk::Pack(a) == Desk::Pack(b);
        }
    }

    TEST(DeskWire, TextGoesThroughWithItsNewlinesAndBackslashes)
    {
        for (const std::string text : {std::string(), std::string("plain"), std::string("a\nb\\n\\\\c\n"), std::string("=start")})
        {
            const std::string field = Desk::EscapeText(text);
            EXPECT_EQ(field.find('\n'), std::string::npos);
            EXPECT_FALSE(field.empty());
            EXPECT_EQ(Desk::UnescapeText(field), text);
        }
        EXPECT_FALSE(Desk::UnescapeText(""));
        EXPECT_FALSE(Desk::UnescapeText("no mark"));
        EXPECT_FALSE(Desk::UnescapeText("=ends in \\"));
        EXPECT_FALSE(Desk::UnescapeText("=\\x"));
    }

    TEST(DeskWire, APeerGoesThroughWhole)
    {
        const PeerView peer = FullPeer();
        const Fields fields = Desk::Pack(peer);
        const std::optional<PeerView> back = Desk::Unpack<PeerView>(fields);
        ASSERT_TRUE(back);
        EXPECT_EQ(back->name, peer.name);
        EXPECT_EQ(back->state, PeerState::CannotConnect);
        EXPECT_EQ(back->stats, peer.stats);
        EXPECT_EQ(back->gen, peer.gen);
        EXPECT_EQ(back->otherGen, peer.otherGen);
        EXPECT_EQ(back->links, peer.links);
        EXPECT_EQ(back->lastSeen, peer.lastSeen);
        EXPECT_EQ(back->islandX, peer.islandX);
        EXPECT_TRUE(SamePeer(*back, peer));
        // And through a frame, as it goes.
        const std::string frame = EncodeFrame(fields);
        EXPECT_EQ(ParseFields(std::string_view(frame).substr(4)), fields);
    }

    TEST(DeskWire, WhatDoesNotFitIsRefusedNotGuessed)
    {
        Fields fields = Desk::Pack(FullPeer());
        Fields shorter(fields.begin(), fields.end() - 1);
        EXPECT_FALSE(Desk::Unpack<PeerView>(shorter));
        Fields longer = fields;
        longer.push_back("1");
        EXPECT_FALSE(Desk::Unpack<PeerView>(longer));
        Fields badText = fields;
        badText[0] = "no mark";
        EXPECT_FALSE(Desk::Unpack<PeerView>(badText));
        // A port past 65535, and a list longer than its limit.
        Fields badPort = fields;
        badPort[3] = "70000";
        EXPECT_FALSE(Desk::Unpack<PeerView>(badPort));
        EXPECT_FALSE(Desk::UnpackTexts({"99999999"}));
        std::string error;
        bool ok = true;
        EXPECT_FALSE(Desk::ReadArgs({"1"}, ok, error));
        EXPECT_FALSE(Desk::ReadArgs({"2", "=x"}, ok, error));
        EXPECT_TRUE(Desk::ReadArgs({"0", "=why"}, ok, error));
        EXPECT_FALSE(ok);
        EXPECT_EQ(error, "why");
    }

    TEST(DeskWire, ListingsAndProgressGoThrough)
    {
        RemoteListing listing{true, {}, {{"a.txt", false, 12, 3.5}, {"folder", true, 0, 0}}};
        const auto listed = Desk::Unpack<RemoteListing>(Desk::Pack(listing));
        ASSERT_TRUE(listed);
        ASSERT_EQ(listed->items.size(), 2u);
        EXPECT_EQ(listed->items[0].name, "a.txt");
        EXPECT_TRUE(listed->items[1].directory);
        SendProgress progress;
        progress.fraction = 0.75f;
        progress.current = "b.png";
        progress.finished = true;
        progress.queueDone = true;
        progress.queueFiles = 4;
        const auto sent = Desk::Unpack<SendProgress>(Desk::Pack(progress));
        ASSERT_TRUE(sent);
        EXPECT_EQ(sent->current, "b.png");
        EXPECT_TRUE(sent->queueDone);
        EXPECT_EQ(sent->queueFiles, 4);
        const auto paths = Desk::UnpackTexts(Desk::PackTexts({"/a b", "/c\nd"}));
        ASSERT_TRUE(paths);
        EXPECT_EQ(*paths, (std::vector<std::string>{"/a b", "/c\nd"}));
    }

    TEST(DeskWire, AMessageCarriesItsBody)
    {
        const Desk::Message message{"RES", 42, "prismmesh", Desk::PackArgs(true, std::string()), std::string("\0\1\2mesh", 7)};
        const std::string bytes = Desk::EncodeMessage(message);
        const std::optional<size_t> length = FrameLength(reinterpret_cast<const unsigned char*>(bytes.data()));
        ASSERT_TRUE(length);
        size_t body = 0;
        const auto back = Desk::ParseHeader(ParseFields(std::string_view(bytes).substr(4, *length)), body);
        ASSERT_TRUE(back);
        EXPECT_EQ(back->id, 42u);
        EXPECT_EQ(back->verb, "prismmesh");
        EXPECT_EQ(body, 7u);
        EXPECT_EQ(bytes.substr(4 + *length), message.body);
        EXPECT_FALSE(Desk::ParseHeader({"RES", "-1", "1", "x"}, body));
        EXPECT_FALSE(Desk::ParseHeader({"RES", std::to_string(Desk::MaxBodyBytes + 1), "1", "x"}, body));
        EXPECT_FALSE(Desk::ParseHeader({"RES", "0", "1"}, body));
    }

    namespace
    {
        // Computer a's service, served on a desk socket, and a desktop attached to it.
        struct Desked
        {
            PairedPair pair;
            TestSupport::TempDir run;
            std::string path = run / "desk.sock";
            std::unique_ptr<Desk::Server> server = std::make_unique<Desk::Server>();
            std::vector<PeerView> seen;
            std::vector<std::string> events;
            std::unique_ptr<Desk::Client> desktop;

            Desked()
            {
                // a's service tells its desktops what it tells a.
                pair.a.callbacks = server->Forwarding(pair.a.callbacks);
                EXPECT_TRUE(pair.a.Restart());
                EXPECT_TRUE(server->Start(path, *pair.a.service));
                desktop = std::make_unique<Desk::Client>(path, Callbacks());
                desktop->Start();
            }

            ShareCallbacks Callbacks()
            {
                ShareCallbacks callbacks;
                callbacks.peersChanged = [this](std::vector<PeerView> peers) { seen = std::move(peers); };
                callbacks.remoteRun = [this](const std::string& sender, const std::string& name) { events.push_back("run:" + sender + ":" + name); };
                callbacks.received = [this](const std::string& sender, int count, const std::string&) {
                    events.push_back("received:" + sender + ":" + std::to_string(count));
                };
                return callbacks;
            }

            const PeerView* SeenOther() const
            {
                for (const PeerView& peer : seen)
                {
                    if (!peer.self)
                    {
                        return &peer;
                    }
                }
                return nullptr;
            }
        };
    }

    TEST(Desk, ADesktopSeesWhatTheServiceSeesAndPairsThroughIt)
    {
        Desked desk;
        ASSERT_EVENTUALLY([&] { return desk.desktop->Connected(); });
        EXPECT_EQ(desk.desktop->Fingerprint(), desk.pair.a.service->Fingerprint());
        EXPECT_EQ(desk.desktop->ShareFolder(), desk.pair.a.settings.shareFolder);
        ASSERT_EVENTUALLY([&] { return desk.SeenOther() != nullptr; });
        const std::string b = desk.pair.b.service->Fingerprint();
        EXPECT_FALSE(desk.desktop->IsPaired(b));

        bool finished = false;
        bool accepted = false;
        desk.desktop->Pair(b, [&](const PairProgress& progress) {
            finished = progress.finished;
            accepted = progress.accepted;
        });
        ASSERT_EVENTUALLY([&] { return finished; });
        EXPECT_TRUE(accepted);
        ASSERT_EVENTUALLY([&] { return desk.SeenOther() && desk.SeenOther()->state == PeerState::Online; });
        EXPECT_TRUE(desk.desktop->IsPaired(b));
        // The same doors as the service's own, field for field (stats move on: those are left out).
        ASSERT_EVENTUALLY([&] {
            std::vector<PeerView> own = desk.pair.a.service->Peers();
            if (own.size() != desk.seen.size())
            {
                return false;
            }
            for (size_t i = 0; i < own.size(); ++i)
            {
                PeerView mine = own[i];
                PeerView told = desk.seen[i];
                mine.stats = told.stats = {};
                mine.lastSeen = told.lastSeen = 0;
                mine.gen.elapsed = told.gen.elapsed = 0;
                if (Desk::Pack(mine) != Desk::Pack(told))
                {
                    return false;
                }
            }
            return true;
        });
    }

    TEST(Desk, ADesktopListsFetchesSendsAndRunsCommandsThere)
    {
        Desked desk;
        ASSERT_TRUE(desk.pair.Pair());
        ASSERT_EVENTUALLY([&] { return desk.desktop->Connected() && desk.desktop->IsPaired(desk.pair.b.service->Fingerprint()); });
        const std::string b = desk.pair.b.service->Fingerprint();
        ASSERT_TRUE(g_file_set_contents((desk.pair.b.home / "share/hello.txt").c_str(), "hello from b", -1, nullptr));

        RemoteListing listing;
        bool listed = false;
        desk.desktop->List(b, "", [&](RemoteListing result) {
            listing = std::move(result);
            listed = true;
        });
        ASSERT_EVENTUALLY([&] { return listed; });
        ASSERT_TRUE(listing.ok) << listing.error;
        ASSERT_EQ(listing.items.size(), 1u);
        EXPECT_EQ(listing.items[0].name, "hello.txt");

        bool fetched = false;
        bool fetchedOk = false;
        std::string path;
        desk.desktop->Fetch(b, "hello.txt", [&](bool ok, const std::string& pathOrError) {
            fetched = true;
            fetchedOk = ok;
            path = pathOrError;
        });
        ASSERT_EVENTUALLY([&] { return fetched; });
        ASSERT_TRUE(fetchedOk) << path;
        g_autofree char* text = nullptr;
        ASSERT_TRUE(g_file_get_contents(path.c_str(), &text, nullptr, nullptr));
        EXPECT_STREQ(text, "hello from b");

        const std::string outgoing = desk.run / "drop.txt";
        ASSERT_TRUE(g_file_set_contents(outgoing.c_str(), "to b", -1, nullptr));
        SendProgress last;
        bool sent = false;
        int updates = 0;
        desk.desktop->Send(b, {outgoing}, [&](const SendProgress& progress) {
            ++updates;
            last = progress;
            sent = progress.finished;
        });
        ASSERT_EVENTUALLY([&] { return sent; });
        EXPECT_TRUE(last.ok) << last.error;
        ASSERT_EVENTUALLY([&] { return !desk.pair.b.receivedFrom.empty(); });

        // A terminal there, through the service: its output and its exit code come back.
        std::shared_ptr<ExecStream> stream;
        std::string why = "not yet";
        ExecRequest request;
        request.name = "greet";
        request.command = "read line; echo got:$line; exit 5";
        request.pipes = true;
        desk.desktop->OpenExec(b, request, [&](std::shared_ptr<ExecStream> opened, const std::string& error) {
            stream = std::move(opened);
            why = error;
        });
        ASSERT_EVENTUALLY([&] { return stream != nullptr || why != "not yet"; });
        ASSERT_TRUE(stream) << why;
        std::string output;
        int code = -1;
        std::atomic<bool> ended{false};
        std::thread reader([&] {
            ExecOutput out;
            while (stream->Read(out))
            {
                if (out.kind == ExecOutput::Kind::Exit)
                {
                    code = out.exitCode;
                    break;
                }
                output += out.data;
            }
            ended = true;
        });
        // However the test ends, the reader is woken and joined.
        struct Joined
        {
            std::shared_ptr<ExecStream>& stream;
            std::thread& reader;
            ~Joined()
            {
                stream->Close();
                reader.join();
            }
        } joined{stream, reader};
        ASSERT_TRUE(stream->Write({ExecInput::Kind::Data, "ping\n", {}}));
        ASSERT_EVENTUALLY([&] { return ended.load(); });
        EXPECT_EQ(output, "got:ping\n");
        EXPECT_EQ(code, 5);
        ASSERT_EVENTUALLY([&] { return !desk.pair.b.remoteRuns.empty(); });
    }

    TEST(Desk, TheServiceGoesOnWithoutItsDesktopAndTheDesktopComesBackToARestartedService)
    {
        Desked desk;
        ASSERT_TRUE(desk.pair.Pair());
        ASSERT_EVENTUALLY([&] { return desk.desktop->Connected(); });
        desk.desktop->SetWatching(true);
        ASSERT_EVENTUALLY([&] { return desk.server->Attached(); });

        // The desktop goes (a crash): the service keeps its peers, and stops being watched for it.
        desk.desktop.reset();
        ASSERT_EVENTUALLY([&] { return !desk.server->Attached(); });
        EXPECT_TRUE(desk.pair.a.service->IsPaired(desk.pair.b.service->Fingerprint()));

        // A desktop again; then the service restarts under it: it is found again, and asked anew.
        desk.desktop = std::make_unique<Desk::Client>(desk.path, desk.Callbacks());
        desk.desktop->Start();
        ASSERT_EVENTUALLY([&] { return desk.desktop->Connected() && desk.SeenOther() != nullptr; });
        bool listed = false;
        desk.server.reset();
        ASSERT_EVENTUALLY([&] { return !desk.desktop->Connected(); });
        RemoteListing down;
        desk.desktop->List(desk.pair.b.service->Fingerprint(), "", [&](RemoteListing result) {
            down = std::move(result);
            listed = true;
        });
        ASSERT_EVENTUALLY([&] { return listed; });
        EXPECT_FALSE(down.ok);
        EXPECT_NE(down.error.find("not running"), std::string::npos) << down.error;

        desk.server = std::make_unique<Desk::Server>();
        ASSERT_TRUE(desk.server->Start(desk.path, *desk.pair.a.service));
        ASSERT_EVENTUALLY([&] { return desk.desktop->Connected(); });
        EXPECT_TRUE(desk.desktop->IsPaired(desk.pair.b.service->Fingerprint()));
    }

    TEST(Desk, ADesktopLendsItsDisplayToTheService)
    {
        const std::string wayland = g_getenv("WAYLAND_DISPLAY") ? g_getenv("WAYLAND_DISPLAY") : "";
        g_setenv("WAYLAND_DISPLAY", "wayland-test-7", TRUE);
        std::string told;
        {
            PairedPair pair;
            TestSupport::TempDir run;
            const std::string path = run / "desk.sock";
            Desk::Server server;
            server.OnDisplay([&](const std::string& lent, const std::string&) { told = lent; });
            ASSERT_TRUE(server.Start(path, *pair.a.service));
            Desk::Client desktop(path, {});
            desktop.Start();
            ASSERT_EVENTUALLY([&] { return desktop.Connected() && !told.empty(); });
        }
        if (wayland.empty())
        {
            g_unsetenv("WAYLAND_DISPLAY");
        }
        else
        {
            g_setenv("WAYLAND_DISPLAY", wayland.c_str(), TRUE);
        }
        EXPECT_EQ(told, "wayland-test-7");
    }

    TEST(Desk, OnlyThisUsersProgramsReachTheSocket)
    {
        Desked desk;
        GStatBuf info{};
        ASSERT_EQ(g_stat(desk.path.c_str(), &info), 0);
        EXPECT_EQ(info.st_mode & 0077, 0u);
    }
}
