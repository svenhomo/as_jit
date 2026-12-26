#include "bench_runner.h"
#include "test_host.h"

#include <chrono>
#include <cstdio>
#include <memory>
#include <string>
#include <vector>

namespace asjit::bench {

namespace {

struct HotspotSample {
    const char* modeName   = nullptr;
    double      buildMs    = 0.0;
    double      execMs     = 0.0;
    double      totalMs    = 0.0;
    double      jitCompMs  = 0.0;
    size_t      codeBytes  = 0;
    uint32_t    t1         = 0;
    uint32_t    t2         = 0;
    uint32_t    osr        = 0;
    uint32_t    devirt     = 0;
    asDWORD     ret        = 0;
    bool        ok         = false;
};

HotspotSample RunScenario(const char* modeName, const JitConfig* cfg, const std::string& code) {
    HotspotSample s;
    s.modeName = modeName;

    asIScriptEngine* engine = asCreateScriptEngine(ANGELSCRIPT_VERSION);
    if (!engine) return s;
    engine->SetEngineProperty(asEP_BUILD_WITHOUT_LINE_CUES, true);
    engine->SetMessageCallback(asFUNCTION(test::MessageCallback), nullptr, asCALL_CDECL);
    RegisterBenchHost(engine);

    std::unique_ptr<JitEngine> jit;
    if (cfg) {
        jit = JitEngine::Create(*engine, *cfg);
        if (!jit) {
            engine->Release();
            return s;
        }
    }

    const auto tBuild0 = std::chrono::steady_clock::now();
    asIScriptModule* mod = engine->GetModule("hot", asGM_ALWAYS_CREATE);
    if (!mod || mod->AddScriptSection("hot", code.c_str(), code.size()) < 0 || mod->Build() < 0) {
        jit.reset();
        engine->Release();
        return s;
    }
    const auto tBuild1 = std::chrono::steady_clock::now();

    asIScriptFunction* fn = mod->GetFunctionByName("main");
    asIScriptContext* ctx = fn ? engine->CreateContext() : nullptr;
    if (!ctx || ctx->Prepare(fn) < 0) {
        if (ctx) ctx->Release();
        jit.reset();
        engine->Release();
        return s;
    }

    const auto tExec0 = std::chrono::steady_clock::now();
    const int st = ctx->Execute();
    const auto tExec1 = std::chrono::steady_clock::now();
    s.ret = ctx->GetReturnDWord();
    ctx->Release();

    s.buildMs = std::chrono::duration<double, std::milli>(tBuild1 - tBuild0).count();
    s.execMs  = std::chrono::duration<double, std::milli>(tExec1 - tExec0).count();
    s.totalMs = s.buildMs + s.execMs;
    if (jit) {
        const JitStats js = jit->Stats();
        s.jitCompMs = js.totalCompileTimeMs;
        s.codeBytes = static_cast<size_t>(js.codeBytesAllocated);
        s.t1        = static_cast<uint32_t>(js.tier1Compiles);
        s.t2        = static_cast<uint32_t>(js.tier2Compiles);
        s.osr       = static_cast<uint32_t>(js.osrTransitions);
        s.devirt    = static_cast<uint32_t>(js.pgoDevirtHits);
    }
    s.ok = (st == asEXECUTION_FINISHED);

    jit.reset();
    engine->Release();
    return s;
}

bool PrintScenario(const char* name, const std::string& code) {
    const JitConfig baseCfg{.mode = CompileMode::BaselineOnly};
    const JitConfig tierCfg{
        .mode            = CompileMode::Tiered,
        .tier1Threshold  = 50,
        .tier2Threshold  = 1000,
        .enableOsr       = true,
        .enablePgoDevirt = true,
    };
    const JitConfig eagerCfg{.mode = CompileMode::EagerOpt};

    const std::vector<HotspotSample> samples = {
        RunScenario("Interp",   nullptr,   code),
        RunScenario("Tiered",   &tierCfg,  code),
        RunScenario("Baseline", &baseCfg,  code),
        RunScenario("Eager",    &eagerCfg, code),
    };

    std::printf("\n[Hotspot Scenario: %s]\n", name);
    std::printf("  %-10s %9s %9s %9s %9s %9s %14s %9s\n",
                "Mode", "Build(ms)", "Exec(ms)", "Total(ms)", "JitC(ms)", "Code(KB)", "T1/T2/OSR/Dev", "Tot/Int");
    const double interpTotal = samples[0].totalMs > 0.0 ? samples[0].totalMs : 1e-6;
    bool ok = samples[0].ok;
    for (const auto& s : samples) {
        if (!s.ok || s.ret != samples[0].ret) {
            std::fprintf(stderr, "  PARITY FAIL in %s mode=%s (ret=%u vs %u)\n",
                         name, s.modeName, s.ret, samples[0].ret);
            ok = false;
        }
        char counts[32];
        std::snprintf(counts, sizeof(counts), "%u/%u/%u/%u", s.t1, s.t2, s.osr, s.devirt);
        std::printf("  %-10s %9.3f %9.3f %9.3f %9.3f %9.2f %14s %8.2fx\n",
                    s.modeName, s.buildMs, s.execMs, s.totalMs, s.jitCompMs,
                    static_cast<double>(s.codeBytes) / 1024.0, counts,
                    interpTotal / (s.totalMs > 1e-6 ? s.totalMs : 1e-6));
    }
    return ok;
}

std::string MakeCold200Script() {
    std::string code;
    for (int i = 0; i < 200; ++i) {
        code += "int cold_" + std::to_string(i) + "(int x) { "
                "int a = x + " + std::to_string(i) + "; "
                "int b = (a * 3) ^ (x + 7); "
                "if (b > 100) b -= 17; else b += 13; "
                "return a + b; }\n";
    }
    code += "int main() { return cold_0(1) + cold_50(2) + cold_100(3) + cold_150(4) + cold_199(5); }\n";
    return code;
}

std::string MakeOsrSingleCallScript() {
    return "int main() { int sum = 0; for (int i = 0; i < 10000000; i++) { sum += (i & 31); } return sum; }\n";
}

std::string MakeMixed8020Script() {
    std::string code;
    for (int i = 0; i < 80; ++i) {
        code += "int cold_" + std::to_string(i) + "(int x) { "
                "int r = x + " + std::to_string(i) + "; "
                "for (int k = 0; k < 4; k++) r = (r * 5 + k) ^ 19; "
                "return r; }\n";
    }
    for (int i = 0; i < 20; ++i) {
        code += "int hot_" + std::to_string(i) + "(int x) { "
                "int s = x; for (int k = 0; k < 20; k++) s = (s + k + " + std::to_string(i) + ") & 0xFFFF; "
                "return s; }\n";
    }
    code += "int main() {\n  int acc = 0;\n";
    for (int i = 0; i < 80; ++i) {
        code += "  acc += cold_" + std::to_string(i) + "(acc & 15);\n";
    }
    code += "  for (int rep = 0; rep < 3000; rep++) {\n";
    for (int i = 0; i < 20; ++i) {
        code += "    acc = (acc + hot_" + std::to_string(i) + "(rep & 31)) & 0x3FFFFFFF;\n";
    }
    code += "  }\n  return acc;\n}\n";
    return code;
}

std::string MakePgoMonoScript() {
    return R"(
        interface ICalc { int eval(int x) const; }
        class FastCalc : ICalc { int eval(int x) const { return x * 5 + 3; } }
        class AltCalc  : ICalc { int eval(int x) const { return x * 7 - 1; } }

        int runLoop(ICalc@ c, int n) {
            int s = 0;
            for (int i = 0; i < n; i++) s = (s + c.eval(i & 255)) & 0x3FFFFFFF;
            return s;
        }
        int main() {
            FastCalc c;
            return runLoop(@c, 1500000);
        }
    )";
}

} // namespace

bool RunHotspotSuite(const BenchOptions& opts) {
    std::printf("\n=== Hotspot / Tiered / OSR / PGO Suite ===\n");
    bool ok = true;
    auto want = [&](const char* name) {
        return opts.filter.empty() || std::string(name).find(opts.filter) != std::string::npos;
    };

    if (want("cold_200_build_run"))   ok &= PrintScenario("cold_200_build_run",   MakeCold200Script());
    if (want("osr_single_call_1e7"))  ok &= PrintScenario("osr_single_call_1e7",  MakeOsrSingleCallScript());
    if (want("mixed_80_20_workload")) ok &= PrintScenario("mixed_80_20_workload", MakeMixed8020Script());
    if (want("pgo_monomorphic_intf")) ok &= PrintScenario("pgo_monomorphic_intf", MakePgoMonoScript());
    return ok;
}

} // namespace asjit::bench
