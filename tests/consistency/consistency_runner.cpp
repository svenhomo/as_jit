#include "script_runner.h"
#include "test_host.h"

#include <asjit.hpp>

#include <array>
#include <cstdio>
#include <filesystem>
#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace {

int g_checks = 0;
int g_failures = 0;

void CheckTrue(bool cond, const char* label, const char* detail = "") {
    g_checks++;
    if (!cond) {
        g_failures++;
        std::fprintf(stderr, "FAIL [%s] %s\n", label, detail);
    }
}

void CheckResultParity(const char* scriptName,
                       const char* modeName,
                       const asjit::test::RunResult& interp,
                       const asjit::test::RunResult& jit) {
    g_checks++;
    if (interp.state < 0 || jit.state < 0) {
        g_failures++;
        std::fprintf(stderr, "FAIL [%s][%s]: build/run setup error (interp=%d, jit=%d)\n",
                     scriptName, modeName, interp.state, jit.state);
        return;
    }
    if (interp != jit) {
        g_failures++;
        std::fprintf(stderr, "FAIL [%s][%s]: mismatch!\n"
                             "  interp: state=%d ret=%d exc='%s'\n  jit:    state=%d ret=%d exc='%s'\n",
                     scriptName, modeName,
                     interp.state, interp.ret, interp.exc.c_str(),
                     jit.state, jit.ret, jit.exc.c_str());
        if (interp.out != jit.out) {
            std::fprintf(stderr, "  --- interp out ---\n%s  --- jit out ---\n%s",
                         interp.out.c_str(), jit.out.c_str());
        }
    }
}

struct EngineRig {
    const char*                       name   = nullptr;
    asIScriptEngine*                  engine = nullptr;
    std::unique_ptr<asjit::JitEngine> jit;

    ~EngineRig() {
        jit.reset();
        if (engine) engine->ShutDownAndRelease();
    }
};

std::unique_ptr<EngineRig> MakeRig(const char* name,
                                   const asjit::JitConfig* cfg,
                                   const std::function<void(asIScriptEngine*)>& configure = {}) {
    auto rig = std::make_unique<EngineRig>();
    rig->name = name;
    rig->engine = asCreateScriptEngine(ANGELSCRIPT_VERSION);
    if (!rig->engine) return nullptr;
    rig->engine->SetMessageCallback(asFUNCTION(asjit::test::MessageCallback), nullptr, asCALL_CDECL);
    if (configure) configure(rig->engine);
    if (!asjit::test::RegisterStandardTestHost(rig->engine)) return nullptr;
    if (cfg) {
        rig->jit = asjit::JitEngine::Create(*rig->engine, *cfg);
        if (!rig->jit) return nullptr;
    }
    return rig;
}

void ResetAllCounters() noexcept {
    asjit::test::ResetTrackedBoxCounters();
    asjit::test::ResetHostObjectCounters();
}

void CheckNoLeaks(const char* label, const char* who) {
    CheckTrue(asjit::test::GetTrackedBoxLiveCount() == 0, label,
              (std::string(who) + " TrackedBox leak").c_str());
    CheckTrue(asjit::test::GetHostObjectLiveCount() == 0, label,
              (std::string(who) + " HostObject leak").c_str());
}

} // namespace

int main(int argc, char** argv) {
    std::setvbuf(stdout, nullptr, _IONBF, 0);
    std::filesystem::path scriptRoot = (argc > 1) ? std::filesystem::path(argv[1])
                                                  : std::filesystem::path("scripts");

    const asjit::JitConfig tieredCfg{
        .mode            = asjit::CompileMode::Tiered,
        .tier1Threshold  = 10,
        .tier2Threshold  = 60,
        .enableOsr       = true,
        .enablePgoDevirt = true,
    };
    const asjit::JitConfig eagerCfg{
        .mode = asjit::CompileMode::EagerOpt,
    };
    const asjit::JitConfig baselineCfg{
        .mode = asjit::CompileMode::BaselineOnly,
    };

    auto interpRig   = MakeRig("interp", nullptr);
    auto tieredRig   = MakeRig("tiered", &tieredCfg);
    auto eagerRig    = MakeRig("eager", &eagerCfg);
    auto baselineRig = MakeRig("baseline", &baselineCfg);
    if (!interpRig || !tieredRig || !eagerRig || !baselineRig) {
        std::fprintf(stderr, "Failed to initialize test rigs\n");
        return 1;
    }

    std::vector<EngineRig*> jitRigs = {tieredRig.get(), eagerRig.get(), baselineRig.get()};

    const std::vector<std::string> scripts = {
        // core
        "core/arith.as",
        "core/numeric64_edge.as",
        "core/branch.as",
        "core/switch_tables.as",
        "core/statements_extra.as",
        "core/simd_float_double.as",
        "core/postincr_vr.as",
        "core/opcodes_complete.as",
        "core/jit_peephole_edges.as",
        // types
        "types/types.as",
        "types/string.as",
        "types/globals.as",
        "types/init_lists_advanced.as",
        "types/value_types_abi.as",
        "types/sys_calls.as",
        "types/host_abi_exceptions.as",
        // oop
        "oop/class_basic.as",
        "oop/classes_advanced.as",
        "oop/operators.as",
        "oop/handles.as",
        "oop/lifetime_refs.as",
        "oop/dictionary_handles.as",
        "oop/object_member_init.as",
        "oop/shared_mixin.as",
        // runtime
        "runtime/funcs.as",
        "runtime/functions_advanced.as",
        "runtime/funcptr_fallback.as",
        "runtime/funcdef_local_init.as",
        "runtime/exceptions_deep.as",
        "runtime/suspend_resume.as",
        "runtime/gc_weakref_cycles.as",
        "runtime/gc_refcount_stress.as",
        "runtime/deep_recursion_reentry.as",
        // as238_239
        "as238_239/foreach_loops.as",
        "as238_239/syntax_238_239.as",
        "as238_239/features_237_240.as",
    };

    for (const auto& rel : scripts) {
        const auto codeOpt = asjit::test::LoadScriptFile(scriptRoot / rel);
        if (!codeOpt) {
            std::fprintf(stderr, "Cannot open script: %s\n", (scriptRoot / rel).string().c_str());
            return 1;
        }
        const std::string modName = "m_" + rel;

        ResetAllCounters();
        const auto ri = asjit::test::BuildAndRun(interpRig->engine, modName, *codeOpt);
        CheckNoLeaks(rel.c_str(), "interp");

        for (EngineRig* jr : jitRigs) {
            ResetAllCounters();
            const auto rj = asjit::test::BuildAndRun(jr->engine, modName, *codeOpt);
            CheckResultParity(rel.c_str(), jr->name, ri, rj);
            CheckNoLeaks(rel.c_str(), jr->name);
        }

        if (rel == "types/string.as" || rel == "types/host_abi_exceptions.as") {
            CheckTrue(asjit::test::ModuleHasOpcode(eagerRig->engine->GetModule(modName.c_str()), asBC_Thiscall1),
                      rel.c_str(), "expected asBC_Thiscall1 opcode");
        }
        std::printf("%-38s ok (interp vs tiered/eager/baseline)\n", rel.c_str());
    }

    // Step-by-step suspend/resume test on runtime/suspend_resume.as
    {
        const auto codeOpt = asjit::test::LoadScriptFile(scriptRoot / "runtime/suspend_resume.as");
        if (!codeOpt) return 1;
        int interpSuspends = 0;
        const auto ri = asjit::test::RunMainWithStepSuspend(
            asjit::test::BuildModule(interpRig->engine, "susp_interp", *codeOpt), 3, interpSuspends);
        CheckTrue(interpSuspends > 20, "suspend_resume", "expected >20 suspends in interp");

        for (EngineRig* jr : jitRigs) {
            int jitSuspends = 0;
            const auto rj = asjit::test::RunMainWithStepSuspend(
                asjit::test::BuildModule(jr->engine, std::string("susp_") + jr->name, *codeOpt), 3, jitSuspends);
            CheckResultParity("runtime/suspend_resume(step)", jr->name, ri, rj);
            CheckTrue(jitSuspends > 20, "suspend_resume(step)", "expected >20 suspends in jit");
        }
        std::printf("%-38s ok (suspends=%d)\n", "runtime/suspend_resume(step)", interpSuspends);
    }

    // Mid-JIT ctx->Abort() test
    {
        const auto codeOpt = asjit::test::LoadScriptFile(scriptRoot / "runtime/suspend_resume.as");
        if (!codeOpt) return 1;
        int interpLines = 0;
        const auto ri = asjit::test::RunMainWithAbort(
            asjit::test::BuildModule(interpRig->engine, "abort_interp", *codeOpt), 25, interpLines);
        CheckTrue(ri.state == asEXECUTION_ABORTED && interpLines >= 25,
                  "runtime/abort_mid_jit", "expected aborted in interp");

        for (EngineRig* jr : jitRigs) {
            int jitLines = 0;
            const auto rj = asjit::test::RunMainWithAbort(
                asjit::test::BuildModule(jr->engine, std::string("abort_") + jr->name, *codeOpt), 25, jitLines);
            CheckResultParity("runtime/abort_mid_jit", jr->name, ri, rj);
            CheckTrue(jitLines == interpLines, "runtime/abort_mid_jit", "expected exact abort line count in jit");
        }
        std::printf("%-38s ok (lines=%d)\n", "runtime/abort_mid_jit", interpLines);
    }

    // Interleaved 2-context coroutines
    {
        const std::string coroCode = R"AS(
            string g_out;
            int coroA() {
                int s = 0;
                for (int i = 1; i <= 12; i++) {
                    s += i * 2;
                    g_out += "A" + itos(i) + ";";
                }
                return s;
            }
            int coroB() {
                int s = 0;
                for (int i = 1; i <= 12; i++) {
                    s += i * 3;
                    g_out += "B" + itos(i) + ";";
                }
                return s;
            }
        )AS";
        int interpSusp = 0;
        const auto ri = asjit::test::RunCoroutinesInterleaved(
            asjit::test::BuildModule(interpRig->engine, "coro_interp", coroCode), "coroA", "coroB", 2, interpSusp);
        CheckTrue(ri.state == asEXECUTION_FINISHED && interpSusp > 10,
                  "runtime/coroutines_interleaved", "expected interleaved suspends in interp");
        for (EngineRig* jr : jitRigs) {
            int jitSusp = 0;
            const auto rj = asjit::test::RunCoroutinesInterleaved(
                asjit::test::BuildModule(jr->engine, std::string("coro_") + jr->name, coroCode), "coroA", "coroB", 2, jitSusp);
            CheckResultParity("runtime/coroutines_interleaved", jr->name, ri, rj);
            CheckTrue(jitSusp > 10, "runtime/coroutines_interleaved", "expected interleaved suspends in jit");
        }
        std::printf("%-38s ok (suspends=%d)\n", "runtime/coroutines_interleaved", interpSusp);
    }

    // Uncaught C++ std::runtime_error propagation + SetExceptionCallback parity
    {
        const std::string uncaughtCode = R"AS(
            string g_out;
            int main() {
                g_out += "before-throw;";
                int x = host_i32_1(-42);
                g_out += "unreachable:" + itos(x);
                return x;
            }
        )AS";
        int interpCbCount = 0;
        std::string interpCbMsg;
        const auto ri = asjit::test::RunMainWithExceptionCallback(
            asjit::test::BuildModule(interpRig->engine, "uncaught_cpp_interp", uncaughtCode),
            interpCbCount, interpCbMsg);
        CheckTrue(ri.state == asEXECUTION_EXCEPTION && interpCbCount == 1,
                  "runtime/uncaught_cpp_exception", "expected uncaught exception + callback in interp");
        for (EngineRig* jr : jitRigs) {
            int jitCbCount = 0;
            std::string jitCbMsg;
            const auto rj = asjit::test::RunMainWithExceptionCallback(
                asjit::test::BuildModule(jr->engine, std::string("uncaught_cpp_") + jr->name, uncaughtCode),
                jitCbCount, jitCbMsg);
            CheckResultParity("runtime/uncaught_cpp_exception", jr->name, ri, rj);
            CheckTrue(jitCbCount == interpCbCount && jitCbMsg == interpCbMsg,
                      "runtime/uncaught_cpp_exception", "exception callback mismatch");
        }
        std::printf("%-38s ok\n", "runtime/uncaught_cpp_exception");
    }

    // Cross-module imports
    {
        const auto prov = asjit::test::LoadScriptFile(scriptRoot / "runtime/imports_provider.as");
        const auto cons = asjit::test::LoadScriptFile(scriptRoot / "runtime/imports_consumer.as");
        if (!prov || !cons) return 1;
        const auto ri = asjit::test::BuildPairAndRun(
            interpRig->engine, "imports_provider", *prov, "imports_consumer", *cons, true);
        for (EngineRig* jr : jitRigs) {
            const auto rj = asjit::test::BuildPairAndRun(
                jr->engine, "imports_provider", *prov, "imports_consumer", *cons, true);
            CheckResultParity("runtime/imports_pair", jr->name, ri, rj);
        }
        std::printf("%-38s ok\n", "runtime/imports_pair");
    }

    // Imported host system function (CALLBND) + dynamic Unbind + Rebind after Tier 2 compilation
    {
        const std::string code =
            "string g_out; import int hostOp(int, int) from 'host'; "
            "int main() { int total = 0; for (int i = 0; i < 100; i++) total += hostOp(i & 7, 3); "
            "g_out += itos(total) + '\\n'; return total; }";

        auto runDynamicRebind = [&](EngineRig* rig, asjit::test::RunResult& rBind1,
                                    asjit::test::RunResult& rUnbound, asjit::test::RunResult& rBind2) {
            asIScriptModule* mod = asjit::test::BuildModule(rig->engine, "imp_dyn", code);
            const int idx = mod ? mod->GetImportedFunctionIndexByDecl("int hostOp(int, int)") : -1;
            asIScriptFunction* addFn = rig->engine->GetGlobalFunctionByDecl("int add2(int, int)");
            asIScriptFunction* mulFn = rig->engine->GetGlobalFunctionByDecl("int mul2i(int, int)");
            if (!mod || idx < 0 || !addFn || !mulFn) return;
            mod->BindImportedFunction(static_cast<asUINT>(idx), addFn);
            rBind1 = asjit::test::RunMain(mod);
            mod->UnbindImportedFunction(static_cast<asUINT>(idx));
            rUnbound = asjit::test::RunMain(mod);
            mod->BindImportedFunction(static_cast<asUINT>(idx), mulFn);
            rBind2 = asjit::test::RunMain(mod);
        };

        asjit::test::RunResult iB1, iUnb, iB2;
        runDynamicRebind(interpRig.get(), iB1, iUnb, iB2);
        CheckTrue(iB1.state == asEXECUTION_FINISHED && iUnb.state == asEXECUTION_EXCEPTION &&
                  iB2.state == asEXECUTION_FINISHED && iB1.ret != iB2.ret,
                  "runtime/imported_dynamic_rebind", "interp bind/unbind/rebind sanity");

        for (EngineRig* jr : jitRigs) {
            asjit::test::RunResult jB1, jUnb, jB2;
            runDynamicRebind(jr, jB1, jUnb, jB2);
            CheckResultParity("runtime/callbnd_bind1", jr->name, iB1, jB1);
            CheckResultParity("runtime/callbnd_unbound", jr->name, iUnb, jUnb);
            CheckResultParity("runtime/callbnd_rebind2", jr->name, iB2, jB2);
        }
        CheckTrue(asjit::test::ModuleHasOpcode(eagerRig->engine->GetModule("imp_dyn"), asBC_CALLBND),
                  "runtime/imported_dynamic_rebind", "expected asBC_CALLBND opcode");
        std::printf("%-38s ok\n", "runtime/imported_dynamic_rebind");
    }

    // External shared modules
    {
        const auto prov = asjit::test::LoadScriptFile(scriptRoot / "runtime/shared_provider.as");
        const auto cons = asjit::test::LoadScriptFile(scriptRoot / "runtime/shared_consumer.as");
        if (!prov || !cons) return 1;
        const auto ri = asjit::test::BuildPairAndRun(
            interpRig->engine, "shared_provider", *prov, "shared_consumer", *cons, false);
        for (EngineRig* jr : jitRigs) {
            const auto rj = asjit::test::BuildPairAndRun(
                jr->engine, "shared_provider", *prov, "shared_consumer", *cons, false);
            CheckResultParity("runtime/external_shared", jr->name, ri, rj);
        }
        std::printf("%-38s ok\n", "runtime/external_shared");
    }

    // SaveByteCode / LoadByteCode parity (both WITH and WITHOUT asEP_INCLUDE_JIT_INSTRUCTIONS)
    {
        const auto codeOpt = asjit::test::LoadScriptFile(scriptRoot / "core/jit_peephole_edges.as");
        if (!codeOpt) return 1;

        // 1) Saved WITH asEP_INCLUDE_JIT_INSTRUCTIONS = 1 -> loads with active JIT compilation
        auto jitSaveRig = MakeRig("bc_save_jit", nullptr, [](asIScriptEngine* e) {
            e->SetEngineProperty(asEP_INCLUDE_JIT_INSTRUCTIONS, 1);
        });
        asIScriptModule* builtJit = asjit::test::BuildModule(jitSaveRig->engine, "bc_save_jit", *codeOpt);
        std::vector<uint8_t> savedJitBytes;
        CheckTrue(asjit::test::SaveModuleByteCode(builtJit, savedJitBytes),
                  "runtime/bytecode_save_load", "SaveByteCode(JIT) failed");

        auto runSaved = [&](const char* name, const asjit::JitConfig* cfg,
                            const std::vector<uint8_t>& bytes, bool expectJit) -> asjit::test::RunResult {
            auto rig = MakeRig(name, cfg);
            if (!rig) return {};
            asIScriptModule* loaded = asjit::test::LoadModuleByteCode(rig->engine, "bc_loaded", bytes);
            if (expectJit) {
                CheckTrue(asjit::test::ModuleHasJitFunctions(loaded), "runtime/bytecode_save_load",
                          "loaded bytecode expected active JIT functions");
            }
            return asjit::test::RunMain(loaded);
        };
        const auto ri = runSaved("bc_interp", nullptr, savedJitBytes, false);
        CheckResultParity("runtime/bytecode_save_load(jit)", "tiered", ri,
                          runSaved("bc_tiered", &tieredCfg, savedJitBytes, true));
        CheckResultParity("runtime/bytecode_save_load(jit)", "eager", ri,
                          runSaved("bc_eager", &eagerCfg, savedJitBytes, true));
        CheckResultParity("runtime/bytecode_save_load(jit)", "baseline", ri,
                          runSaved("bc_baseline", &baselineCfg, savedJitBytes, true));

        // 2) Saved WITHOUT asEP_INCLUDE_JIT_INSTRUCTIONS -> loads gracefully into JIT engine (interp fallback)
        asIScriptModule* builtPlain = asjit::test::BuildModule(interpRig->engine, "bc_save_plain", *codeOpt);
        std::vector<uint8_t> savedPlainBytes;
        CheckTrue(asjit::test::SaveModuleByteCode(builtPlain, savedPlainBytes),
                  "runtime/bytecode_save_load(plain)", "SaveByteCode(plain) failed");
        CheckResultParity("runtime/bytecode_save_load(plain)", "eager", ri,
                          runSaved("bc_plain_eager", &eagerCfg, savedPlainBytes, false));

        std::printf("%-38s ok (%zu / %zu bytes)\n", "runtime/bytecode_save_load",
                    savedJitBytes.size(), savedPlainBytes.size());
    }

    // Engine property matrix:
    // 1. asEP_BUILD_WITHOUT_LINE_CUES = true (removes SUSPEND)
    // 2. asEP_OPTIMIZE_BYTECODE = false (exercises unoptimized bytecode including asBC_ClrHi!)
    // 3. asEP_ALLOW_UNSAFE_REFERENCES = true
    // 4. asEP_DISABLE_SCRIPT_CLASS_GC = true
    // 5. asEP_MAX_CALL_STACK_SIZE = 20 (stack overflow exception parity)
    std::array<int, asBC_MAXBYTECODE> totalOpcodeCounts{};
    asjit::test::CollectEngineOpcodes(interpRig->engine, totalOpcodeCounts);

    auto runEnginePropMatrix = [&](const char* label,
                                   const std::function<void(asIScriptEngine*)>& cfgFn,
                                   const std::vector<std::string>& scriptFiles,
                                   bool collectOpcodes) {
        auto iRig = MakeRig("prop_interp", nullptr, cfgFn);
        auto tRig = MakeRig("prop_tiered", &tieredCfg, cfgFn);
        auto eRig = MakeRig("prop_eager", &eagerCfg, cfgFn);
        auto bRig = MakeRig("prop_baseline", &baselineCfg, cfgFn);
        if (!iRig || !tRig || !eRig || !bRig) {
            CheckTrue(false, label, "failed to create property rig");
            return;
        }
        for (const auto& rel : scriptFiles) {
            const auto codeOpt = asjit::test::LoadScriptFile(scriptRoot / rel);
            if (!codeOpt) {
                CheckTrue(false, label, "cannot load script");
                continue;
            }
            const std::string tag = std::string(label) + ":" + rel;
            const auto ri = asjit::test::BuildAndRun(iRig->engine, "p_" + rel, *codeOpt);
            for (EngineRig* jr : {tRig.get(), eRig.get(), bRig.get()}) {
                const auto rj = asjit::test::BuildAndRun(jr->engine, "p_" + rel, *codeOpt);
                CheckResultParity(tag.c_str(), jr->name, ri, rj);
            }
        }
        if (collectOpcodes) {
            asjit::test::CollectEngineOpcodes(iRig->engine, totalOpcodeCounts);
        }
        std::printf("%-38s ok\n", label);
    };

    runEnginePropMatrix("prop/BUILD_WITHOUT_LINE_CUES",
                        [](asIScriptEngine* e) { e->SetEngineProperty(asEP_BUILD_WITHOUT_LINE_CUES, 1); },
                        {"core/opcodes_complete.as", "core/jit_peephole_edges.as", "runtime/exceptions_deep.as"},
                        false);

    runEnginePropMatrix("prop/OPTIMIZE_BYTECODE=false",
                        [](asIScriptEngine* e) { e->SetEngineProperty(asEP_OPTIMIZE_BYTECODE, 0); },
                        {"core/opcodes_complete.as", "core/branch.as", "core/jit_peephole_edges.as"},
                        true);

    // asEP_ALLOW_UNSAFE_REFERENCES = true
    {
        auto cfgFn = [](asIScriptEngine* e) { e->SetEngineProperty(asEP_ALLOW_UNSAFE_REFERENCES, 1); };
        const std::string unsafeRefCode = R"AS(
            string g_out;
            void bumpRef(int &x, int delta) { x += delta; }
            int main() {
                int v = 10;
                for (int i = 0; i < 80; i++) bumpRef(v, i & 7);
                g_out += itos(v) + "\n";
                return v;
            }
        )AS";
        auto iRig = MakeRig("uref_interp", nullptr, cfgFn);
        const auto ri = asjit::test::BuildAndRun(iRig->engine, "uref", unsafeRefCode);
        for (const auto& [name, cfg] : std::vector<std::pair<const char*, const asjit::JitConfig*>>{
                 {"tiered", &tieredCfg}, {"eager", &eagerCfg}, {"baseline", &baselineCfg}}) {
            auto jr = MakeRig(name, cfg, cfgFn);
            const auto rj = asjit::test::BuildAndRun(jr->engine, "uref", unsafeRefCode);
            CheckResultParity("prop/ALLOW_UNSAFE_REFERENCES", name, ri, rj);
        }
        std::printf("%-38s ok\n", "prop/ALLOW_UNSAFE_REFERENCES");
    }

    // asEP_DISABLE_SCRIPT_CLASS_GC = true
    runEnginePropMatrix("prop/DISABLE_SCRIPT_CLASS_GC",
                        [](asIScriptEngine* e) { e->SetEngineProperty(asEP_DISABLE_SCRIPT_CLASS_GC, 1); },
                        {"oop/handles.as", "oop/lifetime_refs.as", "oop/classes_advanced.as"},
                        false);

    // asEP_MAX_CALL_STACK_SIZE = 20 (stack overflow exception parity)
    {
        auto cfgFn = [](asIScriptEngine* e) { e->SetEngineProperty(asEP_MAX_CALL_STACK_SIZE, 20); };
        const std::string ovfCode = R"AS(
            string g_out;
            int dive(int n) {
                if (n <= 0) return 0;
                return dive(n - 1) + 1;
            }
            int main() {
                return dive(100);
            }
        )AS";
        auto iRig = MakeRig("ovf_interp", nullptr, cfgFn);
        const auto ri = asjit::test::BuildAndRun(iRig->engine, "ovf", ovfCode);
        CheckTrue(ri.state == asEXECUTION_EXCEPTION, "prop/MAX_CALL_STACK_SIZE", "expected stack overflow in interp");
        for (const auto& [name, cfg] : std::vector<std::pair<const char*, const asjit::JitConfig*>>{
                 {"tiered", &tieredCfg}, {"eager", &eagerCfg}, {"baseline", &baselineCfg}}) {
            auto jr = MakeRig(name, cfg, cfgFn);
            const auto rj = asjit::test::BuildAndRun(jr->engine, "ovf", ovfCode);
            CheckResultParity("prop/MAX_CALL_STACK_SIZE", name, ri, rj);
        }
        std::printf("%-38s ok\n", "prop/MAX_CALL_STACK_SIZE");
    }

    // Verify JIT entries active
    {
        asIScriptModule* probe = asjit::test::BuildModule(eagerRig->engine, "jit_probe", "int main() { return 1; }");
        CheckTrue(asjit::test::ModuleHasJitFunctions(probe), "jit_probe", "expected active JitEntry");
    }

    // 100% Active AngelScript Bytecode Opcode Coverage Gate
    // (All 201 opcodes except deprecated asBC_STR and JIT-only asBC_JitEntry -> 199 active opcodes)
    {
        int activeTotal = 0;
        int activeCovered = 0;
        std::vector<int> missing;
        for (int op = 0; op < asBC_MAXBYTECODE; ++op) {
            if (op == asBC_STR || op == asBC_JitEntry) continue;
            activeTotal++;
            if (totalOpcodeCounts[op] > 0) {
                activeCovered++;
            } else {
                missing.push_back(op);
            }
        }
        std::printf("Active AngelScript bytecode coverage:  %d / %d (%.1f%%)\n",
                    activeCovered, activeTotal, 100.0 * activeCovered / activeTotal);
        if (!missing.empty()) {
            std::fprintf(stderr, "Uncovered active opcodes (%zu):", missing.size());
            for (int op : missing) {
                std::fprintf(stderr, " %d:%s", op, asBCInfo[op].name ? asBCInfo[op].name : "?");
            }
            std::fprintf(stderr, "\n");
        }
        CheckTrue(missing.empty(), "opcode_coverage_gate", "expected 100% active AngelScript opcode coverage");
    }

    if (g_failures == 0) {
        std::printf("\nALL %d CONSISTENCY CHECKS PASSED\n", g_checks);
        return 0;
    }
    std::fprintf(stderr, "\n%d / %d CONSISTENCY CHECKS FAILED\n", g_failures, g_checks);
    return 1;
}
