#include "script_runner.h"

#include <scriptbuilder.h>

#include <fstream>
#include <sstream>

namespace asjit::test {

std::optional<std::string> LoadScriptFile(const std::filesystem::path& path) {
    std::ifstream in(path, std::ios::binary);
    if (!in) return std::nullopt;
    std::ostringstream ss;
    ss << in.rdbuf();
    return ss.str();
}

asIScriptModule* BuildModule(asIScriptEngine* engine,
                             std::string_view name,
                             std::string_view code) {
    if (!engine) return nullptr;
    std::string nameStr(name);
    CScriptBuilder builder;
    if (builder.StartNewModule(engine, nameStr.c_str()) < 0) return nullptr;
    if (builder.AddSectionFromMemory(nameStr.c_str(), code.data(),
                                     static_cast<unsigned int>(code.size())) < 0) {
        return nullptr;
    }
    if (builder.BuildModule() < 0) return nullptr;
    return builder.GetModule();
}

namespace {

void CollectOutput(asIScriptModule* mod, RunResult& res) {
    if (!mod) return;
    const int idx = mod->GetGlobalVarIndexByName("g_out");
    if (idx >= 0) {
        if (void* ptr = mod->GetAddressOfGlobalVar(idx)) {
            res.out = *static_cast<std::string*>(ptr);
        }
    }
}

struct SuspendState {
    int interval = 1;
    int ticks    = 0;
    int suspends = 0;
};

void LineSuspendCallback(asIScriptContext* ctx, void* param) {
    auto* st = static_cast<SuspendState*>(param);
    if (++st->ticks % st->interval == 0) {
        st->suspends++;
        ctx->Suspend();
    }
}

} // namespace

RunResult RunMain(asIScriptModule* mod) {
    RunResult res;
    if (!mod) return res;

    asIScriptFunction* fn = mod->GetFunctionByName("main");
    if (!fn) return res;

    asIScriptContext* ctx = mod->GetEngine()->CreateContext();
    if (!ctx) return res;
    if (ctx->Prepare(fn) < 0) {
        ctx->Release();
        return res;
    }

    (void)ctx->Execute();
    res.state = ctx->GetState();
    res.ret = static_cast<int32_t>(ctx->GetReturnDWord());
    if (res.state == asEXECUTION_EXCEPTION) {
        const char* s = ctx->GetExceptionString();
        res.exc = s ? s : "";
    }
    ctx->Release();

    CollectOutput(mod, res);
    return res;
}

RunResult RunMainWithStepSuspend(asIScriptModule* mod, int suspendInterval, int& suspendCount) {
    RunResult res;
    suspendCount = 0;
    if (!mod) return res;

    asIScriptFunction* fn = mod->GetFunctionByName("main");
    if (!fn) return res;

    asIScriptContext* ctx = mod->GetEngine()->CreateContext();
    if (!ctx) return res;

    SuspendState st{.interval = suspendInterval > 0 ? suspendInterval : 1};
    ctx->SetLineCallback(asFUNCTION(LineSuspendCallback), &st, asCALL_CDECL);
    if (ctx->Prepare(fn) < 0) {
        ctx->Release();
        return res;
    }

    int r = ctx->Execute();
    while (r == asEXECUTION_SUSPENDED) {
        r = ctx->Execute();
    }

    res.state = ctx->GetState();
    res.ret = static_cast<int32_t>(ctx->GetReturnDWord());
    if (res.state == asEXECUTION_EXCEPTION) {
        const char* s = ctx->GetExceptionString();
        res.exc = s ? s : "";
    }
    ctx->Release();

    suspendCount = st.suspends;
    CollectOutput(mod, res);
    return res;
}

RunResult BuildAndRun(asIScriptEngine* engine,
                      std::string_view name,
                      std::string_view code) {
    return RunMain(BuildModule(engine, name, code));
}

RunResult BuildPairAndRun(asIScriptEngine* engine,
                          std::string_view providerName,
                          std::string_view providerCode,
                          std::string_view consumerName,
                          std::string_view consumerCode,
                          bool bindImports) {
    if (!BuildModule(engine, providerName, providerCode)) return {};
    asIScriptModule* consumer = BuildModule(engine, consumerName, consumerCode);
    if (!consumer) return {};
    if (bindImports && consumer->BindAllImportedFunctions() < 0) return {};
    return RunMain(consumer);
}

RunResult BuildImportedSystemAndRun(asIScriptEngine* engine,
                                    std::string_view name,
                                    std::string_view code,
                                    const char* hostDecl,
                                    const char* importDecl) {
    asIScriptModule* mod = BuildModule(engine, name, code);
    if (!mod) return {};
    asIScriptFunction* fn = engine->GetGlobalFunctionByDecl(hostDecl);
    const int idx = mod->GetImportedFunctionIndexByDecl(importDecl);
    if (!fn || idx < 0 || mod->BindImportedFunction(static_cast<asUINT>(idx), fn) < 0) {
        return {};
    }
    return RunMain(mod);
}

bool FunctionHasOpcode(asIScriptFunction* fn, asEBCInstr expected) {
    if (!fn) return false;
    asUINT len = 0;
    asDWORD* bc = fn->GetByteCode(&len);
    if (!bc) return false;
    asDWORD* p = bc;
    asDWORD* end = bc + len;
    while (p < end) {
        const auto op = static_cast<asEBCInstr>(*p & 0xFFu);
        if (op == expected) return true;
        p += asBCTypeSize[asBCInfo[op].type];
    }
    return false;
}

bool ModuleHasOpcode(asIScriptModule* mod, asEBCInstr expected) {
    if (!mod) return false;
    for (asUINT i = 0; i < mod->GetFunctionCount(); ++i) {
        if (FunctionHasOpcode(mod->GetFunctionByIndex(i), expected)) return true;
    }
    return false;
}

bool ModuleHasJitFunctions(asIScriptModule* mod) {
    if (!mod) return false;
    for (asUINT i = 0; i < mod->GetFunctionCount(); ++i) {
        asIScriptFunction* f = mod->GetFunctionByIndex(i);
        asUINT len = 0;
        asDWORD* bc = f->GetByteCode(&len);
        if (!bc) continue;
        asDWORD* p = bc;
        asDWORD* end = bc + len;
        while (p < end) {
            const auto op = static_cast<asEBCInstr>(*p & 0xFFu);
            if (op == asBC_JitEntry && *reinterpret_cast<asPWORD*>(p + 1) != 0) {
                return true;
            }
            p += asBCTypeSize[asBCInfo[op].type];
        }
    }
    return false;
}

} // namespace asjit::test
