#include <algorithm>
#include "RemoteExec.h"

#include <gtest/gtest.h>

namespace Gibson
{
    TEST(RemoteExec, HexRoundTripsAnyBytes)
    {
        const std::string text("a\nb\0c \xff", 7);
        EXPECT_EQ(HexEncode(text).find('\n'), std::string::npos);
        EXPECT_EQ(HexDecode(HexEncode(text)), text);
        EXPECT_EQ(HexDecode(""), std::string());
    }

    TEST(RemoteExec, HexRefusesWhatIsNotHex)
    {
        EXPECT_FALSE(HexDecode("abc"));
        EXPECT_FALSE(HexDecode("zz"));
        EXPECT_FALSE(HexDecode("AB"));
    }

    TEST(RemoteExec, ARequestSurvivesTheWireWithNewlinesInTheCommand)
    {
        ExecRequest request;
        request.name = "build";
        request.command = "cd x\nmake -j8";
        request.cwd = "~/src";
        request.cols = 120;
        request.rows = 40;
        const Fields fields = EncodeExecRequest(request);
        EXPECT_EQ(fields.size(), 6u);
        for (const std::string& field : fields)
        {
            EXPECT_EQ(field.find('\n'), std::string::npos);
        }
        const std::optional<ExecRequest> parsed = ParseExecRequest(fields);
        ASSERT_TRUE(parsed);
        EXPECT_EQ(parsed->name, "build");
        EXPECT_EQ(parsed->command, request.command);
        EXPECT_EQ(parsed->cwd, "~/src");
        EXPECT_EQ(parsed->cols, 120);
        EXPECT_EQ(parsed->rows, 40);
    }

    TEST(RemoteExec, AwkwardRequestsAreRefusedOrClamped)
    {
        Fields fields = EncodeExecRequest({});
        fields[4] = "99999";
        fields[5] = "0";
        const std::optional<ExecRequest> clamped = ParseExecRequest(fields);
        ASSERT_TRUE(clamped);
        EXPECT_EQ(clamped->cols, MaxTerminalCols);
        EXPECT_EQ(clamped->rows, MinTerminalSize);

        fields[4] = "wide";
        EXPECT_FALSE(ParseExecRequest(fields));
        fields = EncodeExecRequest({});
        fields[2] = "6e6f2d686578";
        fields[2] = "xyz";
        EXPECT_FALSE(ParseExecRequest(fields));
        fields = EncodeExecRequest({});
        fields[2] = HexEncode(std::string("a\0b", 3));
        EXPECT_FALSE(ParseExecRequest(fields));
        fields.pop_back();
        EXPECT_FALSE(ParseExecRequest(fields));
    }

    TEST(RemoteExec, APipedRequestHasNoWindowAndSurvivesTheWire)
    {
        ExecRequest request;
        request.name = "tar";
        request.command = "tar xzf -\nls";
        request.cwd = "~/in";
        request.pipes = true;
        const Fields fields = EncodeExecRequest(request);
        ASSERT_EQ(fields.size(), 4u);
        EXPECT_EQ(fields[0], "EXECPIPE");
        const std::optional<ExecRequest> parsed = ParseExecRequest(fields);
        ASSERT_TRUE(parsed);
        EXPECT_TRUE(parsed->pipes);
        EXPECT_EQ(parsed->command, request.command);
        EXPECT_EQ(parsed->cwd, request.cwd);
        // A terminal request stays one, and the two forms do not mix.
        request.pipes = false;
        EXPECT_FALSE(ParseExecRequest(EncodeExecRequest(request))->pipes);
        EXPECT_FALSE(ParseExecRequest({"EXECPIPE", "n", "", "", "80", "24"}));
        EXPECT_FALSE(ParseExecRequest({"EXEC", "n", "", ""}));
    }

    TEST(RemoteExec, TheNameIsMadeSafeToShow)
    {
        ExecRequest request;
        request.name = "a\nb\x1b[31m";
        const std::optional<ExecRequest> parsed = ParseExecRequest(EncodeExecRequest(request));
        ASSERT_TRUE(parsed);
        EXPECT_EQ(parsed->name.find('\n'), std::string::npos);
        EXPECT_EQ(parsed->name.find('\x1b'), std::string::npos);
    }

    TEST(RemoteExec, TheScriptStartsInTheFolderAndRunsTheCommand)
    {
        EXPECT_EQ(RemoteScript("/tmp/it's", "ls", "/bin/bash", "/home/u"), "cd '/tmp/it'\\''s' 2>/dev/null; ls\n");
        EXPECT_EQ(RemoteScript("~/src", "make", "/bin/bash", "/home/u"), "cd '/home/u/src' 2>/dev/null; make\n");
        EXPECT_EQ(RemoteScript("~", "make", "/bin/bash", "/home/u"), "cd '/home/u' 2>/dev/null; make\n");
        EXPECT_EQ(RemoteScript("", "make", "/bin/bash", "/home/u"), "cd '/home/u' 2>/dev/null; make\n");
    }

    TEST(RemoteExec, WithNoCommandTheScriptIsAnInteractiveShell)
    {
        EXPECT_EQ(RemoteScript("", "", "/bin/zsh", "/home/u"), "cd '/home/u' 2>/dev/null; exec '/bin/zsh' -i\n");
    }

    TEST(RemoteExec, TheArgvWrapsTheScriptInAScopeWhenAsked)
    {
        const std::vector<std::string> scoped = RemoteArgv("/bin/bash", "ls", "gibson-remote-1", true);
        EXPECT_EQ(scoped.front(), "systemd-run");
        EXPECT_NE(std::find(scoped.begin(), scoped.end(), "--unit=gibson-remote-1"), scoped.end());
        EXPECT_EQ(std::vector<std::string>(scoped.end() - 3, scoped.end()), (std::vector<std::string>{"/bin/bash", "-ic", "ls"}));
        EXPECT_EQ(RemoteArgv("/bin/bash", "ls", "u", false), (std::vector<std::string>{"/bin/bash", "-ic", "ls"}));
    }

    TEST(RemoteExec, ACommandListRoundTripsAndKeepsOnlyWhatIsSafe)
    {
        const std::vector<PeerCommand> commands{{"1", "Build", "cd x\nmake", "~/src"}, {"bad id", "Nope", "ls", ""}, {"2", "Empty", "", ""},
            {"3", "Long", std::string(MaxSharedCommandBytes + 1, 'x'), ""}, {"4", "Ok\nname", "ls", ""}};
        const Fields reply = EncodeCommandList(commands);
        for (const std::string& field : reply)
        {
            EXPECT_EQ(field.find('\n'), std::string::npos);
        }
        const std::vector<PeerCommand> parsed = ParseCommandList(reply);
        ASSERT_EQ(parsed.size(), 2u);
        EXPECT_EQ(parsed[0], commands[0]);
        EXPECT_EQ(parsed[1].id, "4");
        EXPECT_EQ(parsed[1].name.find('\n'), std::string::npos);
    }

    TEST(RemoteExec, AListIsCutAtTheLimitOnBothEnds)
    {
        std::vector<PeerCommand> many;
        for (size_t i = 0; i < MaxSharedCommands + 5; ++i)
        {
            many.push_back({std::to_string(i), "c", "ls", ""});
        }
        EXPECT_EQ(ParseCommandList(EncodeCommandList(many)).size(), MaxSharedCommands);
        Fields wide = EncodeCommandList(many);
        for (size_t i = 0; i < 8; ++i)
        {
            wide.insert(wide.end(), {"x" + std::to_string(i), "c", HexEncode("ls"), ""});
        }
        EXPECT_EQ(ParseCommandList(wide).size(), MaxSharedCommands);
    }

    TEST(RemoteExec, AGarbledListGivesWhatCanBeRead)
    {
        EXPECT_TRUE(ParseCommandList({"ERR", "no"}).empty());
        EXPECT_TRUE(ParseCommandList({"OK", "1", "n", "zz", ""}).empty());
        EXPECT_TRUE(ParseCommandList({"OK", "1", "n"}).empty());
    }
}
