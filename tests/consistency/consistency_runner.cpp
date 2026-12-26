#include "script_runner.h"
#include "test_host.h"

#include <asjit.hpp>

#include <cstdio>
#include <filesystem>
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
    const char*                    name   = nullptr;
    asIScriptEngine*               engine = nullptr;
    std::unique_ptr<asjit::JitEngine> jit;

    ~EngineRig() {
        jit.reset();
        if (engine) engine->ShutDownAndRelease();
    }
};

std::unique_ptr<EngineRig> MakeRig(const char* name, const asjit::JitConfig* cfg) {
    auto rig = std::make_unique<EngineRig>();
    rig->name = name;
    rig->engine = asCreateScriptEngine(ANGELSCRIPT_VERSION);
    if (!rig->engine) return nullptr;
    rig->engine->SetMessageCallback(asFUNCTION(asjit::test::MessageCallback), nullptr, asCALL_CDECL);
    if (!asjit::test::RegisterStandardTestHost(rig->engine)) return nullptr;
    if (cfg) {
        rig->jit = asjit::JitEngine::Create(*rig->engine, *cfg);
        if (!rig->jit) return nullptr;
    }
    return rig;
}

} // namespace

int main(int argc, char** argv) {
    std::setvbuf(stdout, nullptr, _IONBF, 0);
    std::filesystem::path scriptRoot = (argc > 1) ? std::filesystem::path(argv[1])
                                                  : std::filesystem::path("scripts");

    const asjit::JitConfig tieredCfg{
        .mode           = asjit::CompileMode::Tiered,
        .tier1Threshold = 10,
        .tier2Threshold = 60,
        .enableOsr      = true,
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
        // types
        "types/types.as",
        "types/string.as",
        "types/globals.as",
        "types/init_lists_advanced.as",
        "types/value_types_abi.as",
        "types/sys_calls.as",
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
        // as238_239
        "as238_239/foreach_loops.as",
        "as238_239/syntax_238_239.as",
    };

    for (const auto& rel : scripts) {
        const auto codeOpt = asjit::test::LoadScriptFile(scriptRoot / rel);
        if (!codeOpt) {
            std::fprintf(stderr, "Cannot open script: %s\n", (scriptRoot / rel).string().c_str());
            return 1;
        }
        const std::string modName = "m_" + rel;

        asjit::test::ResetTrackedBoxCounters();
        const auto ri = asjit::test::BuildAndRun(interpRig->engine, modName, *codeOpt);
        CheckTrue(asjit::test::GetTrackedBoxLiveCount() == 0, rel.c_str(), "interp TrackedBox leak");

        for (EngineRig* jr : jitRigs) {
            asjit::test::ResetTrackedBoxCounters();
            const auto rj = asjit::test::BuildAndRun(jr->engine, modName, *codeOpt);
            CheckResultParity(rel.c_str(), jr->name, ri, rj);
            CheckTrue(asjit::test::GetTrackedBoxLiveCount() == 0, rel.c_str(), "jit TrackedBox leak");
        }

        if (rel == "types/string.as") {
            CheckTrue(asjit::test::ModuleHasOpcode(eagerRig->engine->GetModule(modName.c_str()), asBC_Thiscall1),
                      "types/string.as", "expected asBC_Thiscall1 opcode");
        }
        std::printf("%-34s ok (interp vs tiered/eager/baseline)\n", rel.c_str());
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
        std::printf("%-34s ok (suspends=%d)\n", "runtime/suspend_resume(step)", interpSuspends);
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
        std::printf("%-34s ok\n", "runtime/imports_pair");
    }

    // Imported host system function (CALLBND)
    {
        const std::string code =
            "string g_out; import int hostAdd(int, int) from 'host'; "
            "int main() { int total = 0; for (int i = 0; i < 10; i++) total += hostAdd(i, 7); "
            "g_out += itos(total) + '\\n'; return total; }";
        const auto ri = asjit::test::BuildImportedSystemAndRun(
            interpRig->engine, "imp_sys", code, "int add2(int, int)", "int hostAdd(int, int)");
        for (EngineRig* jr : jitRigs) {
            const auto rj = asjit::test::BuildImportedSystemAndRun(
                jr->engine, "imp_sys", code, "int add2(int, int)", "int hostAdd(int, int)");
            CheckResultParity("runtime/imported_system", jr->name, ri, rj);
        }
        CheckTrue(asjit::test::ModuleHasOpcode(eagerRig->engine->GetModule("imp_sys"), asBC_CALLBND),
                  "runtime/imported_system", "expected asBC_CALLBND opcode");
        std::printf("%-34s ok\n", "runtime/imported_system");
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
        std::printf("%-34s ok\n", "runtime/external_shared");
    }

    // Verify JIT entries active
    {
        asIScriptModule* probe = asjit::test::BuildModule(eagerRig->engine, "jit_probe", "int main() { return 1; }");
        CheckTrue(asjit::test::ModuleHasJitFunctions(probe), "jit_probe", "expected active JitEntry");
    }

    if (g_failures == 0) {
        std::printf("\nALL %d CONSISTENCY CHECKS PASSED\n", g_checks);
        return 0;
    }
    std::fprintf(stderr, "\n%d / %d CONSISTENCY CHECKS FAILED\n", g_failures, g_checks);
    return 1;
}
