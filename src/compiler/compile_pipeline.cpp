#include "compiler/compile_pipeline.h"

#include "analysis/catch_analyzer.h"
#include "analysis/cfg_analyzer.h"
#include "analysis/inline_planner.h"
#include "analysis/local_slot_analyzer.h"
#include "analysis/peephole_analyzer.h"
#include "bytecode/bc_decoder.h"

#include <as_scriptengine.h>
#include <as_scriptfunction.h>

#include <chrono>
#include <mutex>

namespace asjit::compiler {

CompilePipeline::CompilePipeline(CodeCache& cache, const JitConfig& config) noexcept
    : cache_(cache), config_(config) {}

std::optional<PipelineOutput> CompilePipeline::Compile(
    asCScriptFunction* fn,
    hotspot::FunctionEntry* entry,
    hotspot::CompileTier tier,
    const hotspot::ProfileSnapshot* profile) const {
    if (!fn || !fn->scriptData) {
        return std::nullopt;
    }

    const auto startTime = std::chrono::steady_clock::now();

    asUINT bcLen = 0;
    asDWORD* rawBc = fn->GetByteCode(&bcLen);
    if (!rawBc || bcLen == 0) {
        return std::nullopt;
    }

    auto decoded = bc::DecodeFunction(std::span<const asDWORD>(rawBc, bcLen));
    if (!decoded) {
        return std::nullopt;
    }

    analysis::FunctionAnalysis fa;
    fa.function = fn;
    fa.decoded = std::move(*decoded);
    fa.inlineFieldMemory = fa.decoded.instructions.size() <= 512;

    if (!analysis::AnalyzeCfg(fa.decoded, fa.cfg)) {
        return std::nullopt;
    }
    if (!analysis::AnalyzeCatches(fn, fa.decoded, fa.cfg, fa.catches)) {
        return std::nullopt;
    }

    // Lazily allocate stable CallSiteProfile slots before Tier 1 compilation
    if (tier == hotspot::CompileTier::Tier1Baseline && entry && entry->callSites.empty() &&
        !fa.cfg.callSiteInstrIndices.empty()) {
        entry->callSiteInstrIndices = fa.cfg.callSiteInstrIndices;
        entry->callSites.reserve(entry->callSiteInstrIndices.size());
        for (size_t i = 0; i < entry->callSiteInstrIndices.size(); ++i) {
            entry->callSites.push_back(std::make_unique<hotspot::CallSiteProfile>());
        }
    }

    const analysis::ArchBudget budget =
        codegen::QueryTargetBudget(config_, cache_.Runtime().cpu_features());

    if (tier == hotspot::CompileTier::Tier2Opt) {
        if (!analysis::AnalyzePeepholes(fa.decoded, fa.cfg, budget, fa.inlineFieldMemory, fa.peephole)) {
            return std::nullopt;
        }
        analysis::AnalyzeLocalSlots(fn, fa.decoded, fa.cfg, fa.peephole, budget, fa.locals);
        analysis::PlanInlinesAndDevirt(fn->engine, fn, fa.decoded, profile, config_, fa.inlines);
    } else {
        // Tier 1 baseline: skip heavy passes; populate empty plans of matching size
        const size_t n = fa.decoded.instructions.size();
        fa.peephole.cmpFusions.assign(n, analysis::CmpBranchFusion{});
        fa.peephole.skipByCmpFusion.assign(n, 0);
        fa.peephole.vrForwardSpan.assign(n, 0);
        fa.peephole.vrForwardConsume.assign(n, 0);
        fa.peephole.vrForwardDead.assign(n, 0);
        fa.peephole.refCopySpan.assign(n, 0);
        fa.peephole.refCopySkip.assign(n, 0);
        fa.peephole.simdWindows.assign(n, analysis::SimdWindow{});
        fa.inlines.sites.assign(n, analysis::CallSitePlan{});
    }

    std::optional<codegen::CompiledArtifact> artifact;
    {
        std::lock_guard rtLock(cache_.RuntimeMutex());
        artifact = codegen::CompileTargetFunction(cache_.Runtime(), codegen::CompileRequest{
            .tier     = tier,
            .analysis = fa,
            .entry    = entry,
            .config   = config_,
            .budget   = budget,
        });
    }

    if (!artifact || !artifact->fn) {
        return std::nullopt;
    }

    cache_.TrackAllocation(reinterpret_cast<void*>(artifact->fn), artifact->codeBytes);

    const auto endTime = std::chrono::steady_clock::now();
    const double ms = std::chrono::duration<double, std::milli>(endTime - startTime).count();

    return PipelineOutput{
        .fn          = artifact->fn,
        .codeBytes   = artifact->codeBytes,
        .compileMs   = ms,
        .devirtCount = artifact->devirtCount,
    };
}

} // namespace asjit::compiler
