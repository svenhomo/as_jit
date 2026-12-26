#pragma once

#include "codegen/target_backend.h"
#include "compiler/code_cache.h"
#include "hotspot/profile_data.h"

#include <asjit/config.hpp>

#include <optional>

class asCScriptFunction;

namespace asjit::compiler {

struct PipelineOutput {
    asJITFunction fn           = nullptr;
    size_t        codeBytes    = 0;
    double        compileMs    = 0.0;
    uint32_t      devirtCount  = 0;
};

class CompilePipeline {
public:
    CompilePipeline(CodeCache& cache, const JitConfig& config) noexcept;

    [[nodiscard]] std::optional<PipelineOutput> Compile(
        asCScriptFunction* fn,
        hotspot::FunctionEntry* entry,
        hotspot::CompileTier tier,
        const hotspot::ProfileSnapshot* profile) const;

private:
    CodeCache& cache_;
    JitConfig  config_;
};

} // namespace asjit::compiler
