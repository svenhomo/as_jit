#include "bench_runner.h"

#include <asjit.hpp>

#include <cstdio>
#include <cstdlib>
#include <string>

int main(int argc, char** argv) {
    asjit::bench::BenchOptions opts;

    for (int i = 1; i < argc; ++i) {
        const std::string arg = argv[i];
        if (arg == "--suite" && i + 1 < argc) {
            opts.suite = argv[++i];
        } else if (arg == "--filter" && i + 1 < argc) {
            opts.filter = argv[++i];
        } else if (arg == "--rounds" && i + 1 < argc) {
            opts.rounds = std::max(1, std::atoi(argv[++i]));
        } else if (arg == "--scripts-dir" && i + 1 < argc) {
            opts.scriptsDir = argv[++i];
        } else if (arg == "--help" || arg == "-h") {
            std::printf("Usage: asjit_bench [--suite all|micro|workload|hotspot] "
                        "[--rounds N] [--filter SUBSTR] [--scripts-dir PATH]\n");
            return 0;
        }
    }

    const auto cpu = asjit::CheckCpuSupport();
    const std::string archStr(asjit::ArchName(cpu.arch));
    std::printf("asjit_bench | arch=%s sse2=%d avx2=%d neon=%d | suite=%s rounds=%d\n",
                archStr.c_str(),
                int(cpu.hasSse2), int(cpu.hasAvx2), int(cpu.hasNeon),
                opts.suite.c_str(), opts.rounds);

    bool ok = true;
    if (opts.suite == "all" || opts.suite == "micro") {
        ok &= asjit::bench::RunMicroSuite(opts);
    }
    if (opts.suite == "all" || opts.suite == "workload") {
        ok &= asjit::bench::RunWorkloadSuite(opts);
    }
    if (opts.suite == "all" || opts.suite == "hotspot") {
        ok &= asjit::bench::RunHotspotSuite(opts);
    }

    return ok ? 0 : 1;
}
