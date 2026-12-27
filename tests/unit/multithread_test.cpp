#include "script_runner.h"
#include "test_host.h"

#include <asjit.hpp>

#include <atomic>
#include <cstdio>
#include <latch>
#include <thread>
#include <vector>

int main() {
    asIScriptEngine* engine = asCreateScriptEngine(ANGELSCRIPT_VERSION);
    if (!engine) return 1;
    asjit::test::RegisterStandardTestHost(engine);

    auto jit = asjit::JitEngine::Create(*engine, asjit::JitConfig{
        .mode           = asjit::CompileMode::Tiered,
        .tier1Threshold = 30,
        .tier2Threshold = 200,
        .enableOsr      = true,
    });
    if (!jit) return 1;

    const std::string code = R"(
        int fib(int n) {
            if (n <= 1) return n;
            return fib(n - 1) + fib(n - 2);
        }
        int work(int seed) {
            int s = fib(14);
            for (int i = 0; i < 1500; i++) {
                s += ((i + seed) & 63);
            }
            return s;
        }
    )";

    auto* mod = asjit::test::BuildModule(engine, "mt_mod", code);
    asIScriptFunction* workFn = mod ? mod->GetFunctionByDecl("int work(int)") : nullptr;
    if (!workFn) return 1;

    constexpr int kThreads = 4;
    constexpr int kItersPerThread = 25;
    std::latch startGate(kThreads);
    std::atomic<int> failures{0};

    auto expectedFor = [](int seed) -> int {
        int s = 377; // fib(14)
        for (int i = 0; i < 1500; ++i) s += ((i + seed) & 63);
        return s;
    };

    {
        std::vector<std::thread> workers;
        workers.reserve(kThreads);
        for (int t = 0; t < kThreads; ++t) {
            workers.emplace_back([&, t]() {
                startGate.arrive_and_wait();
                asIScriptContext* ctx = engine->CreateContext();
                for (int k = 0; k < kItersPerThread; ++k) {
                    const int seed = t * 100 + k;
                    ctx->Prepare(workFn);
                    ctx->SetArgDWord(0, static_cast<asDWORD>(seed));
                    if (ctx->Execute() != asEXECUTION_FINISHED ||
                        static_cast<int>(ctx->GetReturnDWord()) != expectedFor(seed)) {
                        failures.fetch_add(1, std::memory_order_relaxed);
                    }
                }
                ctx->Release();
            });
        }
        for (auto& w : workers) {
            w.join();
        }
    }

    const auto st = jit->Stats();
    std::printf("[mt] threads=%d failures=%d t1=%llu t2=%llu osr=%llu bytes=%llu\n",
                kThreads, failures.load(),
                static_cast<unsigned long long>(st.tier1Compiles),
                static_cast<unsigned long long>(st.tier2Compiles),
                static_cast<unsigned long long>(st.osrTransitions),
                static_cast<unsigned long long>(st.codeBytesAllocated));

    jit.reset();
    engine->Release();

    if (failures.load() != 0 || st.tier2Compiles < 1) {
        std::fprintf(stderr, "MULTITHREAD TEST FAILED\n");
        return 1;
    }
    std::printf("MULTITHREAD TEST PASSED\n");
    return 0;
}
