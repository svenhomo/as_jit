#include "bench_runner.h"
#include "script_runner.h"

#include <cstdio>

namespace asjit::bench {

bool RunWorkloadSuite(const BenchOptions& opts) {
    const std::vector<std::pair<std::string, std::string>> files = {
        {"fib_recursive", "fib_recursive.as"},
        {"sieve_primes",  "sieve_primes.as"},
        {"nbody_sim",     "nbody_sim.as"},
        {"matmul_float",  "matmul_float.as"},
        {"oop_dispatch",  "oop_dispatch.as"},
        {"factory_alloc", "factory_alloc.as"},
    };

    std::vector<BenchCase> cases;
    cases.reserve(files.size());
    for (const auto& [name, file] : files) {
        const auto path = opts.scriptsDir / file;
        const auto codeOpt = test::LoadScriptFile(path);
        if (!codeOpt) {
            std::fprintf(stderr, "Cannot open workload script: %s\n", path.string().c_str());
            return false;
        }
        cases.push_back(BenchCase{
            .name       = name,
            .code       = *codeOpt,
            .afterBuild = {},
        });
    }

    return RunStandardBenchSuite("Workload Benchmark Suite", cases, opts);
}

} // namespace asjit::bench
