// Services a job leaves running: the SERVICE line, the port check, the file and what status shows.

#include "GenServices.h"
#include "GenSlots.h"

#include <gtest/gtest.h>

#include <arpa/inet.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <unistd.h>

namespace Gibson
{
    namespace
    {
        std::optional<GenServiceDeclaration> Parse(std::string_view line)
        {
            std::string error;
            return ParseGenServiceLine(line, error);
        }

        std::string Why(std::string_view line)
        {
            std::string error;
            ParseGenServiceLine(line, error);
            return error;
        }

        // Something listening on 127.0.0.1, on a port the system picked: its fd, and the port in `port`.
        int Listen(int& port)
        {
            const int fd = socket(AF_INET, SOCK_STREAM, 0);
            sockaddr_in address{};
            address.sin_family = AF_INET;
            address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
            socklen_t size = sizeof(address);
            if (fd < 0 || bind(fd, reinterpret_cast<sockaddr*>(&address), size) != 0 || listen(fd, 4) != 0 ||
                getsockname(fd, reinterpret_cast<sockaddr*>(&address), &size) != 0)
            {
                return -1;
            }
            port = ntohs(address.sin_port);
            return fd;
        }
    }

    TEST(GenServices, TheLineSaysTheNamePortWhatItHoldsAndHowToStopIt)
    {
        const auto full = Parse("SERVICE strata 8080 needs=gpu,cpu stop=strata stop --all  ");
        ASSERT_TRUE(full);
        EXPECT_EQ(full->name, "strata");
        EXPECT_EQ(full->port, 8080);
        EXPECT_EQ(full->needs, (std::vector<std::string>{"cpu", "gpu"}));
        // The rest of the line, spaces and all, but those at the end.
        EXPECT_EQ(full->stop, "strata stop --all");

        const auto bare = Parse("SERVICE LLM 1");
        ASSERT_TRUE(bare);
        EXPECT_EQ(bare->name, "llm");
        EXPECT_TRUE(bare->needs.empty());
        EXPECT_TRUE(bare->stop.empty());
        // needs= may come twice; stop= takes even what looks like an option.
        const auto twice = Parse("SERVICE a 65535 needs=gpu needs=npu stop=kill needs=x");
        ASSERT_TRUE(twice);
        EXPECT_EQ(twice->needs, (std::vector<std::string>{"gpu", "npu"}));
        EXPECT_EQ(twice->stop, "kill needs=x");

        // Not a SERVICE line: no answer and nothing to say.
        for (const char* other : {"PROGRESS 0.5 half", "SERVICES a 1", "service a 1", " SERVICE a 1", ""})
        {
            EXPECT_FALSE(Parse(other)) << other;
            EXPECT_EQ(Why(other), "") << other;
        }
        // A SERVICE line that is wrong says why.
        EXPECT_NE(Why("SERVICE strata").find("a name and a port"), std::string::npos);
        EXPECT_NE(Why("SERVICE strata 0").find("the port must be 1-65535"), std::string::npos);
        EXPECT_NE(Why("SERVICE strata 65536").find("the port must be 1-65535"), std::string::npos);
        EXPECT_NE(Why("SERVICE strata 80x").find("the port must be 1-65535"), std::string::npos);
        EXPECT_NE(Why("SERVICE str/ata 80").find("the name"), std::string::npos);
        EXPECT_NE(Why("SERVICE strata 80 gpu").find("unknown option gpu"), std::string::npos);
        EXPECT_NE(Why("SERVICE strata 80 needs=").find("needs= takes resource names"), std::string::npos);
        EXPECT_NE(Why("SERVICE strata 80 stop=   ").find("stop= takes a command"), std::string::npos);
        EXPECT_NE(Why("SERVICE strata 80 stop=" + std::string(MaxGenServiceStopBytes + 1, 'x')).find("stop= takes a command"), std::string::npos);
        EXPECT_FALSE(Parse("SERVICE strata 80 stop=a\tb"));
    }

    TEST(GenServices, AServiceIsUpOnceItAnswersAndGoneOnlyAfterTheGrace)
    {
        const GenServiceTimes times{60, 10, 1000};
        GenServiceRecord record;
        record.declaredAt = 1000;
        // Starting: kept until the start timeout, then dropped.
        EXPECT_EQ(CheckGenService(record, false, 1059, times), GenServiceFate::Keep);
        EXPECT_EQ(GenServiceState(record), "starting");
        GenServiceRecord never = record;
        EXPECT_EQ(CheckGenService(never, false, 1060, times), GenServiceFate::NeverOpened);

        EXPECT_EQ(CheckGenService(record, true, 1020, times), GenServiceFate::Keep);
        EXPECT_EQ(GenServiceState(record), "up");
        EXPECT_EQ(record.upAt, 1020);
        // Up for long past the start timeout; a short gap (a restart) does not lose it.
        EXPECT_EQ(CheckGenService(record, false, 2000, times), GenServiceFate::Keep);
        EXPECT_EQ(GenServiceState(record), "down");
        EXPECT_EQ(CheckGenService(record, false, 2009, times), GenServiceFate::Keep);
        EXPECT_EQ(CheckGenService(record, true, 2009.5, times), GenServiceFate::Keep);
        EXPECT_EQ(GenServiceState(record), "up");
        EXPECT_EQ(record.upAt, 1020);
        // Down again: the grace starts over, and once it is past the service is gone.
        EXPECT_EQ(CheckGenService(record, false, 3000, times), GenServiceFate::Keep);
        EXPECT_EQ(CheckGenService(record, false, 3009, times), GenServiceFate::Keep);
        EXPECT_EQ(CheckGenService(record, false, 3010, times), GenServiceFate::Gone);
    }

    TEST(GenServices, APortAnswersWhileSomethingListensOnIt)
    {
        int port = 0;
        const int fd = Listen(port);
        ASSERT_GE(fd, 0);
        EXPECT_TRUE(GenPortAnswers(port));
        close(fd);
        EXPECT_FALSE(GenPortAnswers(port));
    }

    TEST(GenServices, TheFileKeepsEveryServiceAndSkipsWhatIsNotOne)
    {
        GenServiceRecord strata;
        strata.service = {"strata", 8080, {"gpu"}, "strata stop \"the one\""};
        strata.job = "k3x9a0b2c4d1";
        strata.label = "strata launch";
        strata.peer = "SHA256:abc";
        strata.slots = {{"gpu", 1}};
        strata.declaredAt = 1700000000.25;
        strata.upAt = 1700000003.5;
        GenServiceRecord waiting;
        waiting.service = {"ollama", 11434, {}, ""};
        waiting.job = "attached-3";
        waiting.pending = true;
        waiting.declaredAt = 1700000010;
        const std::string text = EncodeGenServices({strata, waiting});
        EXPECT_EQ(ParseGenServices(text), (std::vector<GenServiceRecord>{strata, waiting}));

        // Lines that are not services (or are bad ones) are passed by; the same name twice keeps the later.
        GenServiceRecord again = strata;
        again.service.port = 8081;
        const std::string mixed = "not json\n{\"name\":\"bad/name\",\"port\":1}\n{\"name\":\"x\",\"port\":0}\n" + text + EncodeGenServices({again}) +
                                  "{\"name\":\"y\",\"port\":5,\"slots\":\"gpu\"}\n";
        EXPECT_EQ(ParseGenServices(mixed), (std::vector<GenServiceRecord>{waiting, again}));
        EXPECT_TRUE(ParseGenServices("").empty());
    }

    TEST(GenServices, StatusShowsEachServiceItsStateAndWhatItHolds)
    {
        GenServiceRecord strata;
        strata.service = {"strata", 8080, {"gpu"}, "strata stop"};
        strata.job = "k3x9a0b2c4d1";
        strata.label = "strata launch";
        strata.slots = {{"gpu", 0}};
        strata.declaredAt = 100;
        strata.upAt = 110;
        GenServiceRecord starting;
        starting.service = {"ollama", 11434, {}, ""};
        starting.job = "k3x9a0b2c4d2";
        starting.declaredAt = 190;
        EXPECT_EQ(GenServicesJson({strata, starting}, 200),
            "[{\"name\":\"strata\",\"port\":8080,\"state\":\"up\",\"needs\":[\"gpu\"],\"slots\":{\"gpu\":0},\"job\":\"k3x9a0b2c4d1\","
            "\"label\":\"strata launch\",\"stop\":true,\"since\":90,\"llm\":false},{\"name\":\"ollama\",\"port\":11434,\"state\":\"starting\",\"needs\":[],"
            "\"slots\":{},\"job\":\"k3x9a0b2c4d2\",\"label\":\"\",\"stop\":false,\"since\":10,\"llm\":false}]");
        EXPECT_EQ(GenServicesJson({}, 200), "[]");
        EXPECT_EQ(GenServicesText({strata, starting}, 200),
            "Service strata on port 8080: up " + std::string("1m") + " · gpu · from strata launch\nService ollama on port 11434: starting " +
                std::string("10s"));
        EXPECT_EQ(GenServicesText({}, 200), "");
        // The one on llm-backend's port (llm-serve relays to it here) says so.
        const std::string llm = GenServicesJson({strata, starting}, 200, 8080);
        EXPECT_NE(llm.find("\"name\":\"strata\",\"port\":8080,"), std::string::npos);
        EXPECT_NE(llm.find("\"since\":90,\"llm\":true}"), std::string::npos) << llm;
        EXPECT_NE(llm.find("\"since\":10,\"llm\":false}"), std::string::npos) << llm;
        EXPECT_EQ(GenServicesText({strata}, 200, 8080), "Service strata on port 8080: up 1m · gpu · llm-serve's backend · from strata launch");
        EXPECT_EQ(GenServicesText({strata}, 200, 11434), "Service strata on port 8080: up 1m · gpu · from strata launch");
    }

    TEST(GenServices, WhatAServiceHoldsIsTakenFromTheJobsButIsNoJob)
    {
        GenLimits limits;
        limits.jobs = 2;
        limits.resources = {{"gpu", 1}, {"cpu", 2}};
        const std::vector<GenSlotMap> services{{{"gpu", 0}}};
        // A GPU job waits while the service holds the GPU; a CPU job beside it starts, and so would two (the service is not a job).
        EXPECT_EQ(PickGenStarts(limits, {}, {{"gpu"}, {"cpu"}}, services), (std::vector<size_t>{1}));
        EXPECT_EQ(PickGenStarts(limits, {}, {{"cpu"}, {"cpu"}}, services), (std::vector<size_t>{0, 1}));
        EXPECT_EQ(PickGenStarts(limits, {}, {{"gpu"}}, {}), (std::vector<size_t>{0}));
        EXPECT_FALSE(GenFitsBehind(limits, {}, {}, {"gpu"}, services));
        EXPECT_TRUE(GenFitsBehind(limits, {}, {}, {"cpu"}, services));
        EXPECT_EQ(GenSlotsJson(limits, {}, {{"gpu"}}, services),
            "{\"jobs\":{\"limit\":2,\"running\":0,\"free\":2},\"resources\":{\"cpu\":{\"limit\":2,\"used\":0,\"free\":2},"
            "\"gpu\":{\"limit\":1,\"used\":1,\"free\":0}},\"default\":\"cpu\",\"queued\":1,\"capabilities\":{}}");
        EXPECT_EQ(GenSlotsText(limits, {}, services), "0 of 2 jobs · cpu 0 of 2 · gpu 1 of 1");
    }

    TEST(GenServices, StopRequestsNameOneService)
    {
        EXPECT_EQ(EncodeGenStopServiceRequest("strata"), (Fields{"GENSTOPSERVICE", "strata"}));
        EXPECT_EQ(ParseGenStopServiceRequest({"GENSTOPSERVICE", "Strata"}), "strata");
        EXPECT_FALSE(ParseGenStopServiceRequest({"GENSTOPSERVICE", "a/b"}));
        EXPECT_FALSE(ParseGenStopServiceRequest({"GENSTOPSERVICE"}));
        EXPECT_FALSE(ParseGenStopServiceRequest({"GENREMOVE", "strata"}));
    }
}
