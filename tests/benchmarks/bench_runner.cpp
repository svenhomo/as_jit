#include "bench_runner.h"
#include "test_host.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <limits>
#include <memory>

namespace asjit::bench {

namespace {

int AddOne(int v) { return v + 1; }
asINT64 AddOne64(asINT64 v) { return v + 1; }

struct ModeRun {
    double bestMs = -1.0;
    asDWORD ret   = 0;
    bool   ok     = false;
};

ModeRun ExecuteCaseInMode(const BenchCase& tc, const JitConfig* cfg, int rounds) {
    ModeRun out;
    asIScriptEngine* engine = asCreateScriptEngine(ANGELSCRIPT_VERSION);
    if (!engine) return out;
    engine->SetEngineProperty(asEP_BUILD_WITHOUT_LINE_CUES, true);
    engine->SetMessageCallback(asFUNCTION(test::MessageCallback), nullptr, asCALL_CDECL);
    RegisterBenchHost(engine);

    std::unique_ptr<JitEngine> jit;
    if (cfg) {
        jit = JitEngine::Create(*engine, *cfg);
        if (!jit) {
            engine->Release();
            return out;
        }
    }

    asIScriptModule* mod = engine->GetModule("bench", asGM_ALWAYS_CREATE);
    if (!mod || mod->AddScriptSection("bench", tc.code.c_str(), tc.code.size()) < 0 || mod->Build() < 0) {
        jit.reset();
        engine->Release();
        return out;
    }
    if (tc.afterBuild && !tc.afterBuild(engine, mod)) {
        jit.reset();
        engine->Release();
        return out;
    }

    asIScriptFunction* fn = mod->GetFunctionByName("main");
    if (!fn) {
        jit.reset();
        engine->Release();
        return out;
    }

    double best = std::numeric_limits<double>::max();
    for (int r = 0; r < rounds; ++r) {
        asIScriptContext* ctx = engine->CreateContext();
        if (!ctx || ctx->Prepare(fn) < 0) {
            if (ctx) ctx->Release();
            jit.reset();
            engine->Release();
            return out;
        }
        const auto t0 = std::chrono::steady_clock::now();
        const int state = ctx->Execute();
        const auto t1 = std::chrono::steady_clock::now();
        if (state != asEXECUTION_FINISHED) {
            ctx->Release();
            jit.reset();
            engine->Release();
            return out;
        }
        out.ret = ctx->GetReturnDWord();
        ctx->Release();
        const double ms = std::chrono::duration<double, std::milli>(t1 - t0).count();
        best = std::min(best, ms);
    }

    out.bestMs = best;
    out.ok = true;
    jit.reset();
    engine->Release();
    return out;
}

} // namespace

void RegisterBenchHost(asIScriptEngine* engine) {
    test::RegisterStandardTestHost(engine);
    engine->RegisterGlobalFunction("int addOne(int)", asFUNCTION(AddOne), asCALL_CDECL);
    engine->RegisterGlobalFunction("int64 addOne64(int64)", asFUNCTION(AddOne64), asCALL_CDECL);
}

bool RunStandardBenchSuite(const char* title,
                           const std::vector<BenchCase>& cases,
                           const BenchOptions& opts) {
    const JitConfig baseCfg{.mode = CompileMode::BaselineOnly};
    const JitConfig tierCfg{
        .mode            = CompileMode::Tiered,
        .tier1Threshold  = 50,
        .tier2Threshold  = 1000,
        .enableOsr       = true,
        .enablePgoDevirt = true,
    };
    const JitConfig eagerCfg{.mode = CompileMode::EagerOpt};

    std::printf("\n=== %s ===\n", title);
    std::printf("%-22s %10s %10s %10s %10s %9s %9s\n",
                "Benchmark", "Interp(ms)", "Base(ms)", "Tier(ms)", "Eager(ms)", "Tier/Int", "Eag/Int");
    std::printf("%-22s %10s %10s %10s %10s %9s %9s\n",
                "----------------------", "----------", "----------", "----------", "----------",
                "---------", "---------");

    bool allOk = true;
    double logSumTier = 0.0;
    double logSumEager = 0.0;
    double totInterp = 0.0, totBase = 0.0, totTier = 0.0, totEager = 0.0;
    int count = 0;

    for (const auto& tc : cases) {
        if (!opts.filter.empty() && tc.name.find(opts.filter) == std::string::npos) {
            continue;
        }
        const ModeRun ri = ExecuteCaseInMode(tc, nullptr, opts.rounds);
        const ModeRun rb = ExecuteCaseInMode(tc, &baseCfg, opts.rounds);
        const ModeRun rt = ExecuteCaseInMode(tc, &tierCfg, opts.rounds);
        const ModeRun re = ExecuteCaseInMode(tc, &eagerCfg, opts.rounds);

        const bool parityOk = ri.ok && rb.ok && rt.ok && re.ok &&
                              ri.ret == rb.ret && ri.ret == rt.ret && ri.ret == re.ret;
        if (!parityOk) {
            std::fprintf(stderr, "PARITY FAIL in %s: interp=%u(ok=%d) base=%u(ok=%d) tier=%u(ok=%d) eager=%u(ok=%d)\n",
                         tc.name.c_str(), ri.ret, int(ri.ok), rb.ret, int(rb.ok),
                         rt.ret, int(rt.ok), re.ret, int(re.ok));
            allOk = false;
            continue;
        }

        const double spTier = ri.bestMs / std::max(rt.bestMs, 1e-6);
        const double spEag  = ri.bestMs / std::max(re.bestMs, 1e-6);
        std::printf("%-22s %10.3f %10.3f %10.3f %10.3f %8.2fx %8.2fx\n",
                    tc.name.c_str(), ri.bestMs, rb.bestMs, rt.bestMs, re.bestMs, spTier, spEag);

        logSumTier  += std::log(spTier);
        logSumEager += std::log(spEag);
        totInterp   += ri.bestMs;
        totBase     += rb.bestMs;
        totTier     += rt.bestMs;
        totEager    += re.bestMs;
        ++count;
    }

    if (count > 0) {
        const double geoTier = std::exp(logSumTier / count);
        const double geoEag  = std::exp(logSumEager / count);
        std::printf("%-22s %10s %10s %10s %10s %9s %9s\n",
                    "----------------------", "----------", "----------", "----------", "----------",
                    "---------", "---------");
        std::printf("%-22s %10.3f %10.3f %10.3f %10.3f %8.2fx %8.2fx\n",
                    "TOTAL / GEOMEAN", totInterp, totBase, totTier, totEager, geoTier, geoEag);
    }
    return allOk;
}

} // namespace asjit::bench
