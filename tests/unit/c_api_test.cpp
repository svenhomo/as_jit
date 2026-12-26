#include <asjit/c_api.h>
#include <angelscript.h>

#include <cstdio>

int main() {
    if (const char* err = asjit_check_cpu_support(0); err != nullptr) {
        std::fprintf(stderr, "asjit_check_cpu_support failed: %s\n", err);
        return 1;
    }

    asjit_config cfg{};
    asjit_default_config(&cfg);
    cfg.mode = ASJIT_MODE_TIERED;
    cfg.tier1_threshold = 20;
    cfg.tier2_threshold = 100;

    asIScriptEngine* engine = asCreateScriptEngine(ANGELSCRIPT_VERSION);
    if (!engine) return 1;

    asjit_engine* jit = asjit_create_engine(engine, &cfg);
    if (!jit) {
        std::fprintf(stderr, "asjit_create_engine failed\n");
        engine->Release();
        return 1;
    }

    asIScriptModule* mod = engine->GetModule("capi", asGM_ALWAYS_CREATE);
    mod->AddScriptSection("s", "int main() { int s = 0; for (int i = 0; i < 500; i++) s += i; return s; }");
    if (mod->Build() < 0) return 1;

    asIScriptContext* ctx = engine->CreateContext();
    ctx->Prepare(mod->GetFunctionByName("main"));
    const int r = ctx->Execute();
    const int ret = static_cast<int>(ctx->GetReturnDWord());
    ctx->Release();

    asjit_stats st{};
    const int statsOk = asjit_get_stats(jit, &st);
    std::printf("[c_api] ret=%d t1=%llu t2=%llu osr=%llu bytes=%llu\n",
                ret,
                static_cast<unsigned long long>(st.tier1_compiles),
                static_cast<unsigned long long>(st.tier2_compiles),
                static_cast<unsigned long long>(st.osr_transitions),
                static_cast<unsigned long long>(st.code_bytes_allocated));

    asjit_destroy_engine(jit);
    engine->Release();

    if (!statsOk || r != asEXECUTION_FINISHED || ret != 124750 || st.tier2_compiles < 1) {
        std::fprintf(stderr, "C API TEST FAILED\n");
        return 1;
    }
    std::printf("C API TEST PASSED\n");
    return 0;
}
