#include "script_runner.h"
#include "test_host.h"

#include <asjit.hpp>

#include <cstdio>
#include <string>

namespace {

int g_fail = 0;

void Expect(bool cond, const char* msg) {
    if (!cond) {
        g_fail++;
        std::fprintf(stderr, "FAIL: %s\n", msg);
    }
}

int ExecIntFn(asIScriptModule* mod, const char* decl, int arg0 = 0, bool hasArg = false) {
    if (!mod) return -999999;
    asIScriptFunction* fn = mod->GetFunctionByDecl(decl);
    if (!fn) return -999999;
    asIScriptContext* ctx = mod->GetEngine()->CreateContext();
    ctx->Prepare(fn);
    if (hasArg) ctx->SetArgDWord(0, static_cast<asDWORD>(arg0));
    const int r = ctx->Execute();
    const int ret = (r == asEXECUTION_FINISHED) ? static_cast<int>(ctx->GetReturnDWord()) : -999999;
    ctx->Release();
    return ret;
}

} // namespace

int main() {
    std::setvbuf(stdout, nullptr, _IONBF, 0);
    // 1. Cold functions stay in Tier 0 (0 JIT compiles, 0 bytes of machine code)
    {
        asIScriptEngine* engine = asCreateScriptEngine(ANGELSCRIPT_VERSION);
        engine->SetMessageCallback(asFUNCTION(asjit::test::MessageCallback), nullptr, asCALL_CDECL);
        Expect(asjit::test::RegisterStandardTestHost(engine), "RegisterStandardTestHost");
        auto jit = asjit::JitEngine::Create(*engine, asjit::JitConfig{
            .mode           = asjit::CompileMode::Tiered,
            .tier1Threshold = 100,
            .tier2Threshold = 1000,
        });

        std::string code;
        for (int i = 0; i < 40; ++i) {
            code += "int cold_" + std::to_string(i) + "(int x) { return x + " + std::to_string(i) + "; }\n";
        }
        code += "int main() { return cold_0(1) + cold_1(2) + cold_2(3); }\n";

        auto* mod = asjit::test::BuildModule(engine, "cold_mod", code);
        const auto res = asjit::test::RunMain(mod);
        const auto st = jit->Stats();
        std::printf("[cold] funcs=%llu t1=%llu t2=%llu bytes=%llu ret=%d\n",
                    static_cast<unsigned long long>(st.functionsRegistered),
                    static_cast<unsigned long long>(st.tier1Compiles),
                    static_cast<unsigned long long>(st.tier2Compiles),
                    static_cast<unsigned long long>(st.codeBytesAllocated), res.ret);
        Expect(res.state == asEXECUTION_FINISHED && res.ret == 9, "cold execution result");
        Expect(st.functionsRegistered == 41, "all 41 functions registered");
        Expect(st.tier1Compiles == 0 && st.tier2Compiles == 0, "cold functions must not compile");
        Expect(st.codeBytesAllocated == 0, "cold functions must emit 0 bytes");

        jit.reset();
        engine->Release();
    }

    // 2. Single-call hot loop triggers Tier 0 -> Tier 1 -> Tier 2 via mid-loop OSR
    {
        asIScriptEngine* engine = asCreateScriptEngine(ANGELSCRIPT_VERSION);
        engine->SetMessageCallback(asFUNCTION(asjit::test::MessageCallback), nullptr, asCALL_CDECL);
        Expect(asjit::test::RegisterStandardTestHost(engine), "RegisterStandardTestHost");
        auto jit = asjit::JitEngine::Create(*engine, asjit::JitConfig{
            .mode           = asjit::CompileMode::Tiered,
            .tier1Threshold = 40,
            .tier2Threshold = 300,
            .enableOsr      = true,
        });

        const std::string code =
            "int main() { int s = 0; for (int i = 1; i <= 5000; i++) { s += (i & 31); } return s; }";
        auto* mod = asjit::test::BuildModule(engine, "osr_mod", code);
        const auto res = asjit::test::RunMain(mod);
        const auto st = jit->Stats();
        std::printf("[osr]  t1=%llu t2=%llu osr=%llu bytes=%llu ret=%d\n",
                    static_cast<unsigned long long>(st.tier1Compiles),
                    static_cast<unsigned long long>(st.tier2Compiles),
                    static_cast<unsigned long long>(st.osrTransitions),
                    static_cast<unsigned long long>(st.codeBytesAllocated), res.ret);

        int expected = 0;
        for (int i = 1; i <= 5000; ++i) expected += (i & 31);
        Expect(res.state == asEXECUTION_FINISHED && res.ret == expected, "OSR single-call result parity");
        Expect(st.tier1Compiles == 1, "OSR should compile Tier 1 once");
        Expect(st.tier2Compiles == 1, "OSR should promote to Tier 2 once");
        Expect(st.osrTransitions >= 1, "OSR should record >=1 OSR transition");

        jit.reset();
        engine->Release();
    }

    // 3. PGO monomorphic devirtualization + polymorphic guard fallback
    {
        asIScriptEngine* engine = asCreateScriptEngine(ANGELSCRIPT_VERSION);
        engine->SetMessageCallback(asFUNCTION(asjit::test::MessageCallback), nullptr, asCALL_CDECL);
        Expect(asjit::test::RegisterStandardTestHost(engine), "RegisterStandardTestHost");
        auto jit = asjit::JitEngine::Create(*engine, asjit::JitConfig{
            .mode            = asjit::CompileMode::Tiered,
            .tier1Threshold  = 20,
            .tier2Threshold  = 200,
            .enableOsr       = true,
            .enablePgoDevirt = true,
        });

        const std::string code = R"(
            interface IOp { int apply(int x) const; }
            class AddTen : IOp { int apply(int x) const { return x + 10; } }
            class MulThree : IOp { int apply(int x) const { return x * 3; } }

            funcdef int FnOp(int);
            int fnPlus5(int x) { return x + 5; }
            int fnTimes2(int x) { return x * 2; }

            int runInterface(IOp@ op, int n) {
                int s = 0;
                for (int i = 0; i < n; i++) s += op.apply(i & 15);
                return s;
            }
            int runFuncPtr(FnOp@ fn, int n) {
                int s = 0;
                for (int i = 0; i < n; i++) s += fn(i & 15);
                return s;
            }

            int phase1() {
                AddTen a;
                FnOp@ f = @fnPlus5;
                return runInterface(@a, 600) + runFuncPtr(@f, 600);
            }
            int phase2() {
                MulThree b;
                FnOp@ g = @fnTimes2;
                return runInterface(@b, 50) + runFuncPtr(@g, 50);
            }
        )";

        auto* mod = asjit::test::BuildModule(engine, "pgo_mod", code);
        const int r1 = ExecIntFn(mod, "int phase1()");
        const auto st1 = jit->Stats();
        const int r2 = ExecIntFn(mod, "int phase2()");
        std::printf("[pgo]  r1=%d r2=%d t2=%llu devirt=%llu\n", r1, r2,
                    static_cast<unsigned long long>(st1.tier2Compiles),
                    static_cast<unsigned long long>(st1.pgoDevirtHits));

        int exp1 = 0;
        for (int i = 0; i < 600; ++i) exp1 += ((i & 15) + 10) + ((i & 15) + 5);
        int exp2 = 0;
        for (int i = 0; i < 50; ++i) exp2 += ((i & 15) * 3) + ((i & 15) * 2);

        Expect(r1 == exp1, "PGO monomorphic phase1 exact match");
        Expect(r2 == exp2, "PGO polymorphic guard fallback phase2 exact match");
        Expect(st1.pgoDevirtHits >= 2, "PGO should devirtualize both CALLINTF and CallPtr sites");

        jit.reset();
        engine->Release();
    }

    if (g_fail == 0) {
        std::printf("HOTSPOT & OSR TEST PASSED\n");
        return 0;
    }
    std::fprintf(stderr, "HOTSPOT & OSR TEST FAILED (%d failures)\n", g_fail);
    return 1;
}
