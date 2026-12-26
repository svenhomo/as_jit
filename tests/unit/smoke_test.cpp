#include <angelscript.h>
#include <asjit.hpp>

#include <cstdio>
#include <string>

namespace {

int HostAdd(int a, int b) {
    return a + b;
}

int RunScript(const char* script, asjit::CompileMode* jitMode, asjit::JitStats* outStats = nullptr) {
    asIScriptEngine* engine = asCreateScriptEngine();
    if (!engine) return -1;

    std::unique_ptr<asjit::JitEngine> jit;
    if (jitMode) {
        std::string err;
        jit = asjit::JitEngine::Create(*engine, asjit::JitConfig{
            .mode           = *jitMode,
            .tier1Threshold = 8,
            .tier2Threshold = 64,
        }, &err);
        if (!jit) {
            std::fprintf(stderr, "JitEngine::Create failed: %s\n", err.c_str());
            engine->Release();
            return -2;
        }
    }

    engine->RegisterGlobalFunction("int hostAdd(int, int)", asFUNCTION(HostAdd), asCALL_CDECL);

    asIScriptModule* mod = engine->GetModule("smoke", asGM_ALWAYS_CREATE);
    mod->AddScriptSection("smoke", script);
    if (mod->Build() < 0) {
        engine->Release();
        return -3;
    }

    asIScriptFunction* fn = mod->GetFunctionByName("main");
    asIScriptContext* ctx = engine->CreateContext();
    ctx->Prepare(fn);
    const int state = ctx->Execute();
    const int ret = (state == asEXECUTION_FINISHED) ? static_cast<int>(ctx->GetReturnDWord()) : -4;
    ctx->Release();

    if (jit && outStats) {
        *outStats = jit->Stats();
    }
    jit.reset();
    engine->Release();
    return ret;
}

} // namespace

int main() {
    std::setvbuf(stdout, nullptr, _IONBF, 0);
    std::setvbuf(stderr, nullptr, _IONBF, 0);
    const auto cpu = asjit::CheckCpuSupport();
    std::printf("arch=%.*s sse2=%d avx2=%d neon=%d supported=%d\n",
                static_cast<int>(asjit::ArchName(cpu.arch).size()),
                asjit::ArchName(cpu.arch).data(),
                cpu.hasSse2 ? 1 : 0, cpu.hasAvx2 ? 1 : 0, cpu.hasNeon ? 1 : 0,
                cpu.supported ? 1 : 0);
    if (!cpu.supported) return 1;

    constexpr const char* kScript = R"AS(
        int fib(int n) {
            if (n < 2) return n;
            return fib(n - 1) + fib(n - 2);
        }
        int main() {
            int sum = 0;
            for (int i = 0; i < 1000; i++) {
                sum += hostAdd(i, 1);
            }
            int64 wide = int64(sum) * 3 - 7;
            double d = double(wide) * 0.5;
            return int(d) + fib(12);
        }
    )AS";

    const int expected = RunScript(kScript, nullptr);
    for (auto mode : {asjit::CompileMode::Tiered, asjit::CompileMode::EagerOpt, asjit::CompileMode::BaselineOnly}) {
        asjit::JitStats stats{};
        const int actual = RunScript(kScript, &mode, &stats);
        std::printf("mode=%-8.*s expected=%d actual=%d t1=%llu t2=%llu osr=%llu bytes=%llu\n",
                    static_cast<int>(asjit::CompileModeName(mode).size()),
                    asjit::CompileModeName(mode).data(),
                    expected, actual,
                    static_cast<unsigned long long>(stats.tier1Compiles),
                    static_cast<unsigned long long>(stats.tier2Compiles),
                    static_cast<unsigned long long>(stats.osrTransitions),
                    static_cast<unsigned long long>(stats.codeBytesAllocated));
        if (actual != expected) {
            std::fprintf(stderr, "MISMATCH!\n");
            return 1;
        }
    }
    std::printf("SMOKE TEST PASSED\n");
    return 0;
}
