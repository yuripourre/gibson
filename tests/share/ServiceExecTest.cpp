#include "ServiceFixture.h"

namespace Gibson
{
    namespace
    {
        // Everything a command wrote and how it ended, read off the main thread.
        struct Transcript
        {
            std::string output;
            std::string errors;
            bool exited{};
            int code{-1};
            std::atomic<bool> finished{false};
            std::thread reader;
            std::shared_ptr<ExecStream> stream;
            std::string error;
            bool opened{};

            ~Transcript()
            {
                if (stream)
                {
                    stream->Close();
                }
                if (reader.joinable())
                {
                    reader.join();
                }
            }

            void Start(Machine& from, Machine& to, const ExecRequest& request)
            {
                from.service->OpenExec(to.service->Fingerprint(), request, [this](std::shared_ptr<ExecStream> opened_stream, const std::string& why) {
                    stream = std::move(opened_stream);
                    error = why;
                    opened = true;
                    if (!stream)
                    {
                        finished = true;
                        return;
                    }
                    reader = std::thread([this] {
                        ExecOutput out;
                        while (stream->Read(out))
                        {
                            if (out.kind == ExecOutput::Kind::Exit)
                            {
                                exited = true;
                                code = out.exitCode;
                                break;
                            }
                            (out.kind == ExecOutput::Kind::ErrorData ? errors : output) += out.data;
                        }
                        finished = true;
                    });
                });
            }
        };
    }

    TEST(Service, APairedComputerRunsACommandHereAndGetsItsOutputAndExitCode)
    {
        PairedPair pair;
        ASSERT_TRUE(pair.Pair());
        Transcript transcript;
        ExecRequest request;
        request.name = "greet";
        request.command = "echo hello-from-b; exit 3";
        transcript.Start(pair.a, pair.b, request);
        ASSERT_EVENTUALLY([&] { return transcript.finished.load(); });
        EXPECT_TRUE(transcript.exited);
        EXPECT_EQ(transcript.code, 3);
        EXPECT_NE(transcript.output.find("hello-from-b"), std::string::npos);
        ASSERT_EVENTUALLY([&] { return !pair.b.remoteRuns.empty(); });
        EXPECT_NE(pair.b.remoteRuns[0].find(":greet"), std::string::npos);
    }

    TEST(Service, WhatIsTypedReachesTheCommandAndTheWindowSizeFollows)
    {
        PairedPair pair;
        ASSERT_TRUE(pair.Pair());
        Transcript transcript;
        ExecRequest request;
        request.name = "cat";
        request.command = "read line; echo got:$line; stty size";
        transcript.Start(pair.a, pair.b, request);
        ASSERT_EVENTUALLY([&] { return transcript.opened; });
        ASSERT_TRUE(transcript.stream);
        ExecInput size;
        size.kind = ExecInput::Kind::Size;
        size.size = {100, 30};
        ASSERT_TRUE(transcript.stream->Write(size));
        ExecInput typed;
        typed.kind = ExecInput::Kind::Data;
        typed.data = "ping\n";
        ASSERT_TRUE(transcript.stream->Write(typed));
        ASSERT_EVENTUALLY([&] { return transcript.finished.load(); });
        EXPECT_NE(transcript.output.find("got:ping"), std::string::npos);
        EXPECT_NE(transcript.output.find("30 100"), std::string::npos) << transcript.output;
        EXPECT_EQ(transcript.code, 0);
    }

    TEST(Service, OnPipesEveryByteReachesTheCommandAndItsErrorComesBackApart)
    {
        PairedPair pair;
        ASSERT_TRUE(pair.Pair());
        Transcript transcript;
        ExecRequest request;
        request.name = "bytes";
        request.pipes = true;
        // Every byte value, Ctrl+C and Ctrl+D among them, as hex: a terminal would have eaten them.
        request.command = "od -An -v -tx1 | tr -d ' \\n'; echo oops >&2; exit 4";
        transcript.Start(pair.a, pair.b, request);
        ASSERT_EVENTUALLY([&] { return transcript.opened; });
        ASSERT_TRUE(transcript.stream);
        std::string bytes;
        std::string hex;
        for (int b = 0; b < 256; b++)
        {
            bytes.push_back(static_cast<char>(b));
            char two[3];
            std::snprintf(two, sizeof two, "%02x", b);
            hex += two;
        }
        ExecInput data;
        data.kind = ExecInput::Kind::Data;
        data.data = bytes;
        ASSERT_TRUE(transcript.stream->Write(data));
        ExecInput end;
        end.kind = ExecInput::Kind::EndOfInput;
        ASSERT_TRUE(transcript.stream->Write(end));
        ASSERT_EVENTUALLY([&] { return transcript.finished.load(); });
        EXPECT_EQ(transcript.output, hex);
        EXPECT_EQ(transcript.errors, "oops\n");
        EXPECT_EQ(transcript.code, 4);
    }

    TEST(Service, OnPipesInputTheCommandNoLongerReadsIsDropped)
    {
        PairedPair pair;
        ASSERT_TRUE(pair.Pair());
        Transcript transcript;
        ExecRequest request;
        request.name = "first";
        request.pipes = true;
        // It reads one byte and closes its input: what is sent after is dropped, and it goes on.
        request.command = "head -c 1; exec 0<&-; sleep 0.3; echo done";
        transcript.Start(pair.a, pair.b, request);
        ASSERT_EVENTUALLY([&] { return transcript.opened; });
        ASSERT_TRUE(transcript.stream);
        // A megabyte, past any pipe's buffer, in chunks as gibson-exec sends them.
        ExecInput data;
        data.kind = ExecInput::Kind::Data;
        data.data = std::string(4096, 'x');
        for (int i = 0; i < 256; i++)
        {
            transcript.stream->Write(data);
        }
        ExecInput end;
        end.kind = ExecInput::Kind::EndOfInput;
        transcript.stream->Write(end);
        ASSERT_EVENTUALLY([&] { return transcript.finished.load(); });
        EXPECT_EQ(transcript.output, "xdone\n");
        EXPECT_EQ(transcript.code, 0);
    }

    TEST(Service, HangingUpEndsTheCommandThere)
    {
        PairedPair pair;
        ASSERT_TRUE(pair.Pair());
        TestSupport::TempDir& home = pair.b.home;
        const std::string marker = home / "alive";
        Transcript transcript;
        ExecRequest request;
        request.name = "loop";
        request.command = "while true; do touch '" + marker + "'; sleep 0.1; done";
        transcript.Start(pair.a, pair.b, request);
        ASSERT_EVENTUALLY([&] { return g_file_test(marker.c_str(), G_FILE_TEST_EXISTS); });
        transcript.stream->Close();
        TestSupport::RunUntil([] { return false; }, 3000);
        unlink(marker.c_str());
        TestSupport::RunUntil([] { return false; }, 1000);
        EXPECT_FALSE(g_file_test(marker.c_str(), G_FILE_TEST_EXISTS));
    }

    TEST(Service, UnpairedComputersAndComputersWithTheSwitchOffCannotRunCommands)
    {
        Machine a, b(false);
        ASSERT_TRUE(a.service->Start());
        ASSERT_TRUE(b.service->Start());
        ASSERT_EVENTUALLY([&] { return a.Other() && b.Other(); });
        Transcript unpaired;
        ExecRequest request;
        request.command = "echo no";
        unpaired.Start(a, b, request);
        ASSERT_EVENTUALLY([&] { return unpaired.opened; });
        EXPECT_FALSE(unpaired.stream);

        bool finished = false, accepted = false;
        a.service->Pair(b.service->Fingerprint(), [&](const PairProgress& progress) {
            finished = progress.finished;
            accepted = progress.accepted;
        });
        ASSERT_EVENTUALLY([&] { return finished; });
        ASSERT_TRUE(accepted);
        ASSERT_EVENTUALLY([&] { return Sees(a, PeerState::Online); });
        Transcript off;
        off.Start(a, b, request);
        ASSERT_EVENTUALLY([&] { return off.opened; });
        EXPECT_FALSE(off.stream);
        EXPECT_NE(off.error.find("off"), std::string::npos);
        EXPECT_TRUE(b.remoteRuns.empty());
    }

    TEST(Service, SharedCommandsShowUpOnThePairedComputerAndFollowChanges)
    {
        PairedPair pair;
        ASSERT_TRUE(pair.Pair());
        pair.b.service->SetSharedCommands({{"7", "Build", "make -j8", "~/src"}});
        ASSERT_EVENTUALLY([&] { return pair.a.Other() && pair.a.Other()->commands.size() == 1; });
        const PeerCommand& shown = pair.a.Other()->commands[0];
        EXPECT_EQ(shown.id, "7");
        EXPECT_EQ(shown.name, "Build");
        EXPECT_EQ(shown.command, "make -j8");
        EXPECT_EQ(shown.cwd, "~/src");

        pair.b.service->SetSharedCommands({});
        ASSERT_EVENTUALLY([&] { return pair.a.Other() && pair.a.Other()->commands.empty(); });
    }

    TEST(Service, SharedCommandsAreNotShownToStrangers)
    {
        Machine a, b;
        b.service->SetSharedCommands({{"1", "Secret", "echo", ""}});
        ASSERT_TRUE(a.service->Start());
        ASSERT_TRUE(b.service->Start());
        ASSERT_EVENTUALLY([&] { return a.Other() && b.Other(); });
        TestSupport::RunUntil([] { return false; }, 500);
        EXPECT_TRUE(a.Other()->commands.empty());
    }
}
