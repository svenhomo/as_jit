#pragma once

#include "analysis/function_analysis.h"
#include "hotspot/profile_data.h"

#include <asjit/config.hpp>
#include <asmjit/core.h>

#include <cstddef>
#include <optional>

namespace asjit::codegen {

struct CompileRequest {
    hotspot::CompileTier            tier      = hotspot::CompileTier::Tier1Baseline;
    const analysis::FunctionAnalysis& analysis;
    hotspot::FunctionEntry*         entry     = nullptr;
    const JitConfig&                config;
    const analysis::ArchBudget&     budget;
};

struct CompiledArtifact {
    asJITFunction fn        = nullptr;
    size_t        codeBytes = 0;
    uint32_t      devirtCount = 0;
};

// Queries the active target backend's register & SIMD budget given config & host features.
[[nodiscard]] analysis::ArchBudget QueryTargetBudget(const JitConfig& config,
                                                     const asmjit::CpuFeatures& features) noexcept;

// Compiles a single AngelScript function for the requested tier using the active target backend.
[[nodiscard]] std::optional<CompiledArtifact> CompileTargetFunction(
    asmjit::JitRuntime& runtime,
    const CompileRequest& request);

} // namespace asjit::codegen
