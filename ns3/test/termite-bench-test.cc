// Copyright (c) 2026 Daniel Joppi (https://github.com/swarm-routing)
// SPDX-License-Identifier: GPL-2.0-only
//
// The harness arm's report (#347), run through routing-bench as
// routing-compare runs it. Compiled only when routing-bench is installed
// beside this module (CMakeLists.txt), like the arm itself.
#include "termite-bench-test.h"

#include "ns3/abort.h"
#include "ns3/routing-bench-arm.h"

#include <fcntl.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>

#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <iostream>
#include <sstream>
#include <string>
#include <vector>

namespace ns3 {
namespace bench {
void RegisterArms_termite();
}  // namespace bench

namespace {

/// `# drops` counts packets, not loss events: Termite resends a packet the
/// MAC gave up on (#202), so on a fast mobile cell the events alone add up to
/// more than the packets offered.
class BenchDropsTestCase : public TestCase {
public:
    BenchDropsTestCase() : TestCase("bench arm: the drop causes count packets") {}

private:
    /// The harness's output, from a child process: it seeds the simulator and
    /// keeps its books in globals, which the other cases must not inherit.
    std::string RunHarness(std::vector<std::string> words) {
        const std::string path = CreateTempDirFilename("termite-bench-test.txt");
        const int fd = open(path.c_str(), O_CREAT | O_TRUNC | O_WRONLY, S_IRUSR | S_IWUSR);
        NS_ABORT_MSG_IF(fd < 0, "cannot open " << path);
        std::vector<char*> argv;
        for (std::string& w : words)
            argv.push_back(w.data());
        argv.push_back(nullptr);
        std::cout.flush();
        std::fflush(nullptr);
        const pid_t pid = fork();
        if (pid == 0) {
            dup2(fd, STDOUT_FILENO);
            bench::RegisterArms_termite();
            const int rc =
                bench::RunHarness(static_cast<int>(words.size()), argv.data(), "routing-compare");
            std::cout.flush();
            std::fflush(nullptr);
            _exit(rc);
        }
        int status = -1;
        if (pid > 0) waitpid(pid, &status, 0);
        close(fd);
        std::ostringstream out;
        out << std::ifstream(path).rdbuf();
        return status == 0 ? out.str() : "";
    }

    /// The number after the first ` key=` of `line`.
    double Value(const std::string& line, const std::string& key) {
        const std::size_t at = line.find(" " + key + "=");
        NS_TEST_EXPECT_MSG_EQ((at != std::string::npos), true, key << " in: " << line);
        return at == std::string::npos ? 0.0 : std::atof(line.c_str() + at + key.size() + 2);
    }

    void DoRun() override {
        std::istringstream out(RunHarness({"routing-compare", "--scenario=paper", "--nNodes=10",
                                           "--time=40", "--runs=1", "--speed=50", "--speedMin=50",
                                           "--pause=0", "--protocols=termite"}));
        std::string drops;
        std::string fates;
        for (std::string line; std::getline(out, line);) {
            if (line.rfind("# drops termite ", 0) == 0) drops = line;
            if (line.rfind("##DROPID## 1 termite ", 0) == 0) fates = line;
        }
        NS_TEST_ASSERT_MSG_EQ((drops.empty() || fates.empty()), false, "the harness ran the arm");
        double offered = 0.0;
        for (const char* key : {"delivered", "termMac", "termRoute", "termTtl", "termOther",
                                "termTx", "termAtNode", "unseen"})
            offered += Value(fates, key);
        NS_TEST_ASSERT_MSG_GT(offered, 0.0, "packets were offered");
        NS_TEST_EXPECT_MSG_GT(Value(fates, "macDrops"), Value(fates, "termMac"),
                              "the cell has MAC drops that a resend followed");
        // A packet still at a node when the run stops has no cause.
        const double atNode = 100.0 * Value(fates, "termAtNode") / offered;
        NS_TEST_EXPECT_MSG_EQ_TOL(Value(drops, "sum") + atNode, 100.0, 0.05, drops);
        NS_TEST_EXPECT_MSG_EQ_TOL(Value(drops, "mac"), 100.0 * Value(fates, "termMac") / offered,
                                  0.05, "the MAC share is the packets that ended there");
    }
};

}  // namespace

TestCase* MakeTermiteBenchDropsTestCase() {
    return new BenchDropsTestCase;
}

}  // namespace ns3
