#include "script_runner.h"

#include <as_scriptengine.h>
#include <as_scriptfunction.h>
#include <scriptbuilder.h>

#include <cstring>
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

struct AbortState {
    int limit = 1;
    int ticks = 0;
};

void LineAbortCallback(asIScriptContext* ctx, void* param) {
    auto* st = static_cast<AbortState*>(param);
    if (++st->ticks >= st->limit) {
        ctx->Abort();
    }
}

struct ExcCallbackState {
    int         count = 0;
    std::string msg;
};

void ExceptionCallbackFn(asIScriptContext* ctx, void* param) {
    auto* st = static_cast<ExcCallbackState*>(param);
    st->count++;
    const char* s = ctx->GetExceptionString();
    st->msg = s ? s : "";
}

class MemoryBinaryStream final : public asIBinaryStream {
public:
    explicit MemoryBinaryStream(std::vector<uint8_t>& buf) : buf_(buf) {}
    int Read(void* ptr, asUINT size) override {
        if (pos_ + size > buf_.size()) return -1;
        std::memcpy(ptr, buf_.data() + pos_, size);
        pos_ += size;
        return 0;
    }
    int Write(const void* ptr, asUINT size) override {
        const auto* bytes = static_cast<const uint8_t*>(ptr);
        buf_.insert(buf_.end(), bytes, bytes + size);
        return 0;
    }

private:
    std::vector<uint8_t>& buf_;
    size_t                pos_ = 0;
};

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

RunResult RunMainWithAbort(asIScriptModule* mod, int abortAfterLines, int& linesExecuted) {
    RunResult res;
    linesExecuted = 0;
    if (!mod) return res;

    asIScriptFunction* fn = mod->GetFunctionByName("main");
    if (!fn) return res;

    asIScriptContext* ctx = mod->GetEngine()->CreateContext();
    if (!ctx) return res;

    AbortState st{.limit = abortAfterLines > 0 ? abortAfterLines : 1};
    ctx->SetLineCallback(asFUNCTION(LineAbortCallback), &st, asCALL_CDECL);
    if (ctx->Prepare(fn) < 0) {
        ctx->Release();
        return res;
    }

    (void)ctx->Execute();
    res.state = ctx->GetState();
    linesExecuted = st.ticks;
    ctx->Release();

    CollectOutput(mod, res);
    return res;
}

RunResult RunMainWithExceptionCallback(asIScriptModule* mod, int& excCallbackCount, std::string& excCallbackMsg) {
    RunResult res;
    excCallbackCount = 0;
    excCallbackMsg.clear();
    if (!mod) return res;

    asIScriptFunction* fn = mod->GetFunctionByName("main");
    if (!fn) return res;

    asIScriptContext* ctx = mod->GetEngine()->CreateContext();
    if (!ctx) return res;

    ExcCallbackState st{};
    ctx->SetExceptionCallback(asFUNCTION(ExceptionCallbackFn), &st, asCALL_CDECL);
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

    excCallbackCount = st.count;
    excCallbackMsg = std::move(st.msg);
    CollectOutput(mod, res);
    return res;
}

RunResult RunCoroutinesInterleaved(asIScriptModule* mod,
                                   const char* fnA,
                                   const char* fnB,
                                   int suspendInterval,
                                   int& totalSuspends) {
    RunResult res;
    totalSuspends = 0;
    if (!mod) return res;

    asIScriptFunction* fa = mod->GetFunctionByName(fnA);
    asIScriptFunction* fb = mod->GetFunctionByName(fnB);
    if (!fa || !fb) return res;

    asIScriptContext* ctxA = mod->GetEngine()->CreateContext();
    asIScriptContext* ctxB = mod->GetEngine()->CreateContext();
    if (!ctxA || !ctxB) {
        if (ctxA) ctxA->Release();
        if (ctxB) ctxB->Release();
        return res;
    }

    SuspendState stA{.interval = suspendInterval > 0 ? suspendInterval : 1};
    SuspendState stB{.interval = suspendInterval > 0 ? suspendInterval : 1};
    ctxA->SetLineCallback(asFUNCTION(LineSuspendCallback), &stA, asCALL_CDECL);
    ctxB->SetLineCallback(asFUNCTION(LineSuspendCallback), &stB, asCALL_CDECL);
    ctxA->Prepare(fa);
    ctxB->Prepare(fb);

    int rA = asEXECUTION_SUSPENDED;
    int rB = asEXECUTION_SUSPENDED;
    while (rA == asEXECUTION_SUSPENDED || rB == asEXECUTION_SUSPENDED) {
        if (rA == asEXECUTION_SUSPENDED) rA = ctxA->Execute();
        if (rB == asEXECUTION_SUSPENDED) rB = ctxB->Execute();
    }

    res.state = (rA == asEXECUTION_FINISHED && rB == asEXECUTION_FINISHED)
                    ? asEXECUTION_FINISHED
                    : (rA != asEXECUTION_FINISHED ? rA : rB);
    if (res.state == asEXECUTION_FINISHED) {
        res.ret = static_cast<int32_t>(ctxA->GetReturnDWord() + ctxB->GetReturnDWord());
    }
    totalSuspends = stA.suspends + stB.suspends;

    ctxA->Release();
    ctxB->Release();
    CollectOutput(mod, res);
    return res;
}

bool SaveModuleByteCode(asIScriptModule* mod, std::vector<uint8_t>& outBytes) {
    if (!mod) return false;
    outBytes.clear();
    MemoryBinaryStream stream(outBytes);
    return mod->SaveByteCode(&stream, false) >= 0;
}

asIScriptModule* LoadModuleByteCode(asIScriptEngine* engine,
                                    std::string_view name,
                                    const std::vector<uint8_t>& bytes) {
    if (!engine || bytes.empty()) return nullptr;
    std::string nameStr(name);
    asIScriptModule* mod = engine->GetModule(nameStr.c_str(), asGM_ALWAYS_CREATE);
    if (!mod) return nullptr;
    std::vector<uint8_t> copy = bytes;
    MemoryBinaryStream stream(copy);
    if (mod->LoadByteCode(&stream, nullptr) < 0) return nullptr;
    return mod;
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

void CollectEngineOpcodes(asIScriptEngine* engine, std::array<int, asBC_MAXBYTECODE>& counts) {
    if (!engine) return;
    auto* impl = static_cast<asCScriptEngine*>(engine);
    for (asUINT i = 0; i < impl->scriptFunctions.GetLength(); ++i) {
        asCScriptFunction* fn = impl->scriptFunctions[i];
        if (!fn || !fn->scriptData) continue;
        asUINT len = 0;
        asDWORD* bc = fn->GetByteCode(&len);
        if (!bc || len == 0) continue;
        asDWORD* p = bc;
        asDWORD* end = bc + len;
        while (p < end) {
            const auto op = static_cast<asEBCInstr>(*reinterpret_cast<const asBYTE*>(p));
            if (op < asBC_MAXBYTECODE) {
                counts[op]++;
            }
            const int sz = asBCTypeSize[asBCInfo[op].type];
            if (sz <= 0) break;
            p += sz;
        }
    }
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
