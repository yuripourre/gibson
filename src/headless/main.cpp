// gibson-headless: Gibson for a computer with no screen (see Headless.h and HeadlessCli.h).

#include "Config.h"
#include "ExePath.h"
#include "Headless.h"
#include "HeadlessCli.h"
#include "JobList.h"

#include <iostream>
#include <string>
#include <vector>

int main(int argc, char** argv)
{
    Gibson::UseBundledGioModules();
    using namespace Gibson;
    const HeadlessCommand command = ParseHeadlessArgs(std::vector<std::string>(argv + 1, argv + argc));
    if (command.help)
    {
        std::cout << HeadlessUsage();
        return 0;
    }
    if (!command.error.empty())
    {
        std::cerr << "gibson-headless: " << command.error << "\n\n" << HeadlessUsage();
        return HeadlessUsageError;
    }
    if (command.run)
    {
        Headless headless{Config::Load()};
        return headless.Run();
    }
    ControlAnswer answer;
    std::string error;
    if (!AskControl(ControlSocketPath(), command.request, answer, error))
    {
        std::cerr << "gibson-headless: " << error << std::endl;
        return HeadlessUnavailable;
    }
    std::vector<std::string> lines = answer.lines;
    if (command.request.verb == ControlVerb::Jobs && !command.tsv)
    {
        std::vector<JobRow> rows;
        for (const std::string& line : answer.lines)
        {
            if (const std::optional<JobRow> row = ParseJobLine(line))
            {
                rows.push_back(*row);
            }
        }
        lines = DescribeJobs(rows);
    }
    for (const std::string& line : lines)
    {
        std::cout << line << "\n";
    }
    if (!answer.ok)
    {
        std::cerr << "gibson-headless: " << answer.error << std::endl;
        return 1;
    }
    return 0;
}
