#ifndef ASJIT_C_API_H
#define ASJIT_C_API_H

#include <asjit/export.hpp>
#include <stdint.h>

#ifdef __cplusplus
class asIScriptEngine;
extern "C" {
#else
typedef struct asIScriptEngine asIScriptEngine;
#endif

typedef struct asjit_engine asjit_engine;

typedef enum asjit_compile_mode {
    ASJIT_MODE_TIERED        = 0,
    ASJIT_MODE_EAGER_OPT     = 1,
    ASJIT_MODE_BASELINE_ONLY = 2
} asjit_compile_mode;

typedef struct asjit_config {
    uint32_t           struct_size;
    asjit_compile_mode mode;
    uint32_t           tier1_threshold;
    uint32_t           tier2_threshold;
    uint32_t           call_weight;
    uint32_t           backedge_weight;
    uint8_t            enable_osr;
    uint8_t            enable_simd;
    uint8_t            enable_avx2;
    uint8_t            enable_inlining;
    uint8_t            enable_pgo_devirt;
} asjit_config;

typedef struct asjit_stats {
    uint64_t functions_registered;
    uint64_t tier1_compiles;
    uint64_t tier2_compiles;
    uint64_t osr_transitions;
    uint64_t pgo_devirt_hits;
    uint64_t code_bytes_allocated;
    double   total_compile_time_ms;
} asjit_stats;

ASJIT_API void          asjit_default_config(asjit_config* out_config);
ASJIT_API const char*   asjit_check_cpu_support(int require_avx2);
ASJIT_API asjit_engine* asjit_create_engine(asIScriptEngine* engine, const asjit_config* config);
ASJIT_API void          asjit_destroy_engine(asjit_engine* jit);
ASJIT_API int           asjit_get_stats(const asjit_engine* jit, asjit_stats* out_stats);

#ifdef __cplusplus
}
#endif

#endif
