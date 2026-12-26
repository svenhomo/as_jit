#pragma once

#include <asjit.hpp>
#include <angelscript.h>

#include <filesystem>
#include <functional>
#include <string>
#include <vector>

namespace asjit::bench {

struct BenchOptions {
    std::string           suite      = "all"; // all | micro | workload | hotspot
    std::string           filter;
    int                   rounds     = 3;
    std::filesystem::path scriptsDir = "benchmarks/scripts";
};

struct BenchCase {
    std::string                                        name;
    std::string                                        code;
    std::function<bool(asIScriptEngine*, asIScriptModule*)> afterBuild;
};

struct BenchRow {
    std::string name;
    double      interpMs   = 0.0;
    double      baselineMs = 0.0;
    double      tieredMs   = 0.0;
    double      eagerMs    = 0.0;
    bool        ok         = true;
};

void RegisterBenchHost(asIScriptEngine* engine);
bool RunStandardBenchSuite(const char* title,
                           const std::vector<BenchCase>& cases,
                           const BenchOptions& opts);

bool RunMicroSuite(const BenchOptions& opts);
bool RunWorkloadSuite(const BenchOptions& opts);
bool RunHotspotSuite(const BenchOptions& opts);

} // namespace asjit::bench
