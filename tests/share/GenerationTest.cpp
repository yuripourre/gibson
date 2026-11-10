#include "Generation.h"

#include "RemoteExec.h"
#include "TempDir.h"

#include <gtest/gtest.h>

#include <unistd.h>

namespace Gibson
{
    TEST(Generation, ARequestSurvivesTheWireWithNewlinesInTheSpec)
    {
        GenRequest request;
        request.label = "fire wall";
        request.spec = "{\n  \"id\": \"fire-wall-clip\"\n}";
        request.inputs = 2;
        const Fields fields = EncodeGenRequest(request);
        ASSERT_EQ(fields.size(), 4u);
        EXPECT_EQ(fields[0], "GEN");
        for (const std::string& field : fields)
        {
            EXPECT_EQ(field.find('\n'), std::string::npos);
        }
        std::string error;
        const std::optional<GenRequest> parsed = ParseGenRequest(fields, error);
        ASSERT_TRUE(parsed) << error;
        EXPECT_EQ(parsed->label, "fire wall");
        EXPECT_EQ(parsed->spec, request.spec);
        EXPECT_EQ(parsed->inputs, 2);
    }

    TEST(Generation, RequestsPastTheLimitsAreRefusedWithAReason)
    {
        std::string error;
        GenRequest big;
        big.spec = std::string(MaxGenSpecBytes + 1, 'x');
        EXPECT_FALSE(ParseGenRequest(EncodeGenRequest(big), error));
        EXPECT_EQ(error, "The spec is too big.");

        GenRequest many;
        many.spec = "{}";
        many.inputs = MaxGenFiles + 1;
        EXPECT_FALSE(ParseGenRequest(EncodeGenRequest(many), error));
        EXPECT_EQ(error, "Too many input files.");

        GenRequest empty;
        EXPECT_FALSE(ParseGenRequest(EncodeGenRequest(empty), error));
        EXPECT_FALSE(ParseGenRequest({"GEN", "zz", HexEncode("{}"), "0"}, error));
        EXPECT_FALSE(ParseGenRequest({"GEN", "", HexEncode("{}"), "-1"}, error));
        EXPECT_FALSE(ParseGenRequest({"GEN", "", HexEncode("{}")}, error));
        EXPECT_EQ(error, "bad request");
    }

    TEST(Generation, TheBiggestSpecStillFitsInAFrame)
    {
        GenRequest request;
        request.label = std::string(MaxGenLabelBytes, 'l');
        request.spec = std::string(MaxGenSpecBytes, 's');
        request.inputs = MaxGenFiles;
        EXPECT_LE(EncodeFrame(EncodeGenRequest(request)).size() - 4, MaxFrameBytes);
        EXPECT_LE(EncodeFrame(EncodeGenCapsReply(std::string(MaxGenCapsBytes, 'c'))).size() - 4, MaxFrameBytes);
    }

    TEST(Generation, TheLabelIsMadeSafeToShow)
    {
        GenRequest request;
        request.label = "evil\x1b[31m\nlabel";
        request.spec = "{}";
        std::string error;
        const std::optional<GenRequest> parsed = ParseGenRequest(EncodeGenRequest(request), error);
        ASSERT_TRUE(parsed);
        EXPECT_EQ(parsed->label, "evil[31mlabel");
    }

    TEST(Generation, NamesAreOnePlainFileName)
    {
        EXPECT_TRUE(ValidGenName("fire-wall-key.png"));
        EXPECT_TRUE(ValidGenName("result.json"));
        EXPECT_TRUE(ValidGenName(std::string(255, 'a')));
        EXPECT_FALSE(ValidGenName(std::string(256, 'a')));
        EXPECT_FALSE(ValidGenName(""));
        EXPECT_FALSE(ValidGenName("."));
        EXPECT_FALSE(ValidGenName(".."));
        EXPECT_FALSE(ValidGenName("../x"));
        EXPECT_FALSE(ValidGenName("a/b"));
        EXPECT_FALSE(ValidGenName(".hidden"));
        EXPECT_FALSE(ValidGenName(std::string("a\0b", 3)));
        EXPECT_FALSE(ValidGenName("line\nbreak"));
    }

    TEST(Generation, EveryFrameOfTheStreamRoundTrips)
    {
        GenFrame file;
        file.kind = GenFrame::Kind::File;
        file.text = "clip.mp4";
        file.size = 12345;
        std::optional<GenFrame> back = ParseGenFrame(EncodeGenFrame(file));
        ASSERT_TRUE(back);
        EXPECT_EQ(back->kind, GenFrame::Kind::File);
        EXPECT_EQ(back->text, "clip.mp4");
        EXPECT_EQ(back->size, 12345u);

        GenFrame log;
        log.kind = GenFrame::Kind::Log;
        log.text = "PROGRESS 0.5 sampling step 10/20";
        back = ParseGenFrame(EncodeGenFrame(log));
        ASSERT_TRUE(back);
        EXPECT_EQ(back->kind, GenFrame::Kind::Log);
        EXPECT_EQ(back->text, log.text);

        GenFrame done;
        done.kind = GenFrame::Kind::Done;
        done.exitCode = 3;
        back = ParseGenFrame(EncodeGenFrame(done));
        ASSERT_TRUE(back);
        EXPECT_EQ(back->kind, GenFrame::Kind::Done);
        EXPECT_EQ(back->exitCode, 3);

        GenFrame fail;
        fail.kind = GenFrame::Kind::Fail;
        fail.text = "Cancelled.";
        back = ParseGenFrame(EncodeGenFrame(fail));
        ASSERT_TRUE(back);
        EXPECT_EQ(back->kind, GenFrame::Kind::Fail);
        EXPECT_EQ(back->text, "Cancelled.");

        GenFrame cancel;
        cancel.kind = GenFrame::Kind::Cancel;
        EXPECT_EQ(EncodeGenFrame(cancel), (Fields{"CANCEL"}));
        back = ParseGenFrame({"CANCEL"});
        ASSERT_TRUE(back);
        EXPECT_EQ(back->kind, GenFrame::Kind::Cancel);
    }

    TEST(Generation, TheWireFormatIsWhatTheContractSays)
    {
        GenFrame file;
        file.kind = GenFrame::Kind::File;
        file.text = "a.png";
        file.size = 7;
        EXPECT_EQ(EncodeGenFrame(file), (Fields{"FILE", HexEncode("a.png"), "7"}));
        GenFrame log;
        log.kind = GenFrame::Kind::Log;
        log.text = "hi there";
        EXPECT_EQ(EncodeGenFrame(log), (Fields{"LOG", HexEncode("hi there")}));
        GenFrame done;
        done.kind = GenFrame::Kind::Done;
        EXPECT_EQ(EncodeGenFrame(done), (Fields{"DONE", "0"}));
        GenFrame fail;
        fail.kind = GenFrame::Kind::Fail;
        fail.text = "why";
        EXPECT_EQ(EncodeGenFrame(fail), (Fields{"FAIL", HexEncode("why")}));
        EXPECT_EQ(EncodeGenCapsReply("{}"), (Fields{"OK", HexEncode("{}")}));
        EXPECT_EQ(ParseGenCapsReply({"OK", HexEncode("{\"worker\":\"x\"}")}), std::string("{\"worker\":\"x\"}"));
        EXPECT_FALSE(ParseGenCapsReply({"ERR", "No generator is set up on that computer."}));
    }

    TEST(Generation, BadFramesAreRefused)
    {
        EXPECT_FALSE(ParseGenFrame({}));
        EXPECT_FALSE(ParseGenFrame({"FILE", HexEncode("../escape"), "1"}));
        EXPECT_FALSE(ParseGenFrame({"FILE", HexEncode("a/b"), "1"}));
        EXPECT_FALSE(ParseGenFrame({"FILE", HexEncode(""), "1"}));
        EXPECT_FALSE(ParseGenFrame({"FILE", HexEncode("ok.png"), "-1"}));
        EXPECT_FALSE(ParseGenFrame({"FILE", HexEncode("ok.png"), std::to_string(MaxGenOutputBytes + 1)}));
        EXPECT_FALSE(ParseGenFrame({"FILE", HexEncode("ok.png")}));
        EXPECT_FALSE(ParseGenFrame({"DONE", "256"}));
        EXPECT_FALSE(ParseGenFrame({"DONE", "x"}));
        EXPECT_FALSE(ParseGenFrame({"LOG", "not hex"}));
        EXPECT_FALSE(ParseGenFrame({"LOG", HexEncode(std::string(MaxGenLogLineBytes + 1, 'x'))}));
        EXPECT_FALSE(ParseGenFrame({"CANCEL", "now"}));
        EXPECT_FALSE(ParseGenFrame({"EXIT", "0"}));
    }

    TEST(Generation, LogLinesAreMadeSafeToShow)
    {
        const std::optional<GenFrame> frame = ParseGenFrame({"LOG", HexEncode("\x1b]0;title\x07red")});
        ASSERT_TRUE(frame);
        EXPECT_EQ(frame->text, "]0;titlered");
    }

    TEST(Generation, TheWorkerRunsInTheUsersShellWithItsOwnOutputOnly)
    {
        const std::string script = GenWorkerScript("tm worker", "run", "/home/me/.cache/gibson/gen/ab'c");
        EXPECT_EQ(script, "{ tm worker run '/home/me/.cache/gibson/gen/ab'\\''c'\n} 1>&3 2>&4 3>&- 4>&-\n");
        EXPECT_EQ(GenWorkerScript("tm worker", "caps", ""), "{ tm worker caps\n} 1>&3 2>&4 3>&- 4>&-\n");
        EXPECT_EQ(GenWorkerArgv("/bin/bash", script), (std::vector<std::string>{"/bin/bash", "-lic", script}));
    }

    TEST(Generation, OutputIsCutIntoLines)
    {
        LineSplitter splitter;
        std::vector<std::string> lines;
        auto take = [&](std::string line) { lines.push_back(std::move(line)); };
        splitter.Feed("PROGRESS 0.1 lo", take);
        splitter.Feed("ading\nframe=1\rframe=2\r\n\n", take);
        splitter.Feed("tail", take);
        EXPECT_EQ(lines, (std::vector<std::string>{"PROGRESS 0.1 loading", "frame=1", "frame=2"}));
        splitter.Flush(take);
        EXPECT_EQ(lines.back(), "tail");

        lines.clear();
        splitter.Feed(std::string(MaxGenLogLineBytes + 10, 'x'), take);
        splitter.Flush(take);
        ASSERT_EQ(lines.size(), 2u);
        EXPECT_EQ(lines[0].size(), MaxGenLogLineBytes);
        EXPECT_EQ(lines[1].size(), 10u);
    }

    TEST(Generation, OnlyPlainFilesWithGoodNamesGoBack)
    {
        TestSupport::TempDir out;
        out.MakeFile("result.json", "{}");
        out.MakeFile("clip.mp4", "12345");
        out.MakeFile(".partial", "x");
        out.MakeFolder("nested");
        out.MakeFile("nested/deep.png", "x");
        ASSERT_EQ(symlink("/etc/passwd", (out / "passwd").c_str()), 0);
        std::vector<GenOutput> outputs;
        std::string error;
        ASSERT_TRUE(ListGenOutputs(out.Path(), outputs, error)) << error;
        ASSERT_EQ(outputs.size(), 2u);
        EXPECT_EQ(outputs[0].name, "clip.mp4");
        EXPECT_EQ(outputs[0].size, 5u);
        EXPECT_EQ(outputs[1].name, "result.json");

        // A folder that is not there has nothing in it.
        EXPECT_TRUE(ListGenOutputs(out / "missing", outputs, error));
        EXPECT_TRUE(outputs.empty());
    }

    TEST(Generation, TooManyOutputsAreRefused)
    {
        TestSupport::TempDir out;
        for (int i = 0; i <= MaxGenFiles; ++i)
        {
            out.MakeFile("f" + std::to_string(i), "");
        }
        std::vector<GenOutput> outputs;
        std::string error;
        EXPECT_FALSE(ListGenOutputs(out.Path(), outputs, error));
        EXPECT_FALSE(error.empty());
    }

    TEST(Generation, ATreeIsRemovedWithoutFollowingLinks)
    {
        TestSupport::TempDir dir;
        dir.MakeFolder("keep");
        dir.MakeFile("keep/precious.txt", "x");
        dir.MakeFolder("job/out/deeper");
        dir.MakeFile("job/out/deeper/a.png", "x");
        ASSERT_EQ(symlink((dir / "keep").c_str(), (dir / "job/link").c_str()), 0);
        RemoveTree(dir / "job");
        EXPECT_FALSE(g_file_test((dir / "job").c_str(), G_FILE_TEST_EXISTS));
        EXPECT_TRUE(g_file_test((dir / "keep/precious.txt").c_str(), G_FILE_TEST_IS_REGULAR));
    }
}
