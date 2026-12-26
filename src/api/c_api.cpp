#include <asjit/c_api.h>
#include <asjit/jit_engine.hpp>

#include <cstring>
#include <memory>

struct asjit_engine {
    std::unique_ptr<asjit::JitEngine> engine;
};

extern "C" {

void asjit_default_config(asjit_config* out_config) {
    if (!out_config) return;
    constexpr asjit::JitConfig def{};
    out_config->struct_size       = sizeof(asjit_config);
    out_config->mode              = static_cast<asjit_compile_mode>(def.mode);
    out_config->tier1_threshold   = def.tier1Threshold;
    out_config->tier2_threshold   = def.tier2Threshold;
    out_config->call_weight       = def.callWeight;
    out_config->backedge_weight   = def.backedgeWeight;
    out_config->enable_osr        = def.enableOsr ? 1u : 0u;
    out_config->enable_simd       = def.enableSimd ? 1u : 0u;
    out_config->enable_avx2       = def.enableAvx2 ? 1u : 0u;
    out_config->enable_inlining   = def.enableInlining ? 1u : 0u;
    out_config->enable_pgo_devirt = def.enablePgoDevirt ? 1u : 0u;
}

const char* asjit_check_cpu_support(int require_avx2) {
    const asjit::CpuSupport support = asjit::CheckCpuSupport(require_avx2 != 0);
    return support.supported ? nullptr : support.error.data();
}

asjit_engine* asjit_create_engine(asIScriptEngine* engine, const asjit_config* config) {
    if (!engine) return nullptr;
    asjit::JitConfig cfg{};
    if (config) {
        if (config->struct_size != 0 && config->struct_size < sizeof(asjit_config)) {
            return nullptr;
        }
        cfg.mode            = static_cast<asjit::CompileMode>(config->mode);
        cfg.tier1Threshold  = config->tier1_threshold;
        cfg.tier2Threshold  = config->tier2_threshold;
        cfg.callWeight      = config->call_weight;
        cfg.backedgeWeight  = config->backedge_weight;
        cfg.enableOsr       = config->enable_osr != 0;
        cfg.enableSimd      = config->enable_simd != 0;
        cfg.enableAvx2      = config->enable_avx2 != 0;
        cfg.enableInlining  = config->enable_inlining != 0;
        cfg.enablePgoDevirt = config->enable_pgo_devirt != 0;
    }

    auto jit = asjit::JitEngine::Create(*engine, cfg);
    if (!jit) return nullptr;
    try {
        return new asjit_engine{std::move(jit)};
    } catch (...) {
        return nullptr;
    }
}

void asjit_destroy_engine(asjit_engine* jit) {
    delete jit;
}

int asjit_get_stats(const asjit_engine* jit, asjit_stats* out_stats) {
    if (!jit || !jit->engine || !out_stats) return 0;
    const asjit::JitStats s = jit->engine->Stats();
    out_stats->functions_registered  = s.functionsRegistered;
    out_stats->tier1_compiles        = s.tier1Compiles;
    out_stats->tier2_compiles        = s.tier2Compiles;
    out_stats->osr_transitions       = s.osrTransitions;
    out_stats->pgo_devirt_hits       = s.pgoDevirtHits;
    out_stats->code_bytes_allocated  = s.codeBytesAllocated;
    out_stats->total_compile_time_ms = s.totalCompileTimeMs;
    return 1;
}

} // extern "C"
