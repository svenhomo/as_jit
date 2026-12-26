#include "hotspot/osr_dispatcher.h"

#include "bytecode/bc_helpers.h"
#include "compiler/jit_compiler_v2.h"

#include <as_context.h>
#include <as_scriptengine.h>
#include <as_scriptfunction.h>

namespace asjit::hotspot {

namespace {

inline void StepPastJitEntry(asSVMRegisters* regs) noexcept {
    regs->programPointer += (1 + AS_PTR_SIZE);
}

} // namespace

void HotspotColdTrampoline(asSVMRegisters* regs, asPWORD jitArg) {
    auto* ctx = static_cast<asCContext*>(regs->ctx);
    asCScriptEngine* engine = ctx->m_engine;
    asCScriptFunction* fn = ctx->m_currentFunction;
    if (!engine || !engine->jitCompiler || !fn) [[unlikely]] {
        StepPastJitEntry(regs);
        return;
    }

    auto* compiler = static_cast<compiler::JitCompilerV2*>(engine->jitCompiler);
    FunctionEntry* entry = compiler->Registry().Find(fn);
    if (!entry || entry->compileFailed.load(std::memory_order_acquire)) [[unlikely]] {
        StepPastJitEntry(regs);
        return;
    }

    // If another thread already promoted this function, jump directly into it.
    const auto curTier = static_cast<CompileTier>(entry->tier.load(std::memory_order_acquire));
    if (curTier != CompileTier::Tier0Cold) [[unlikely]] {
        if (asJITFunction target = entry->activeFn.load(std::memory_order_acquire);
            target && target != &HotspotColdTrampoline) {
            target(regs, jitArg);
            return;
        }
    }

    const auto& policy = compiler->Policy();
    const uint32_t weight = policy.EntryWeight(jitArg);
    const uint32_t newHeat = entry->heat.fetch_add(weight, std::memory_order_relaxed) + weight;

    if (!policy.ShouldPromoteToTier1(newHeat)) [[likely]] {
        StepPastJitEntry(regs);
        return;
    }

    // If OSR is disabled, only promote on function entry (jitArg == 1)
    if (!policy.Config().enableOsr && jitArg != 1) {
        StepPastJitEntry(regs);
        return;
    }

    const CompileTier targetTier = policy.ShouldPromoteToTier2(newHeat)
                                       ? CompileTier::Tier2Opt
                                       : CompileTier::Tier1Baseline;
    asJITFunction compiled = compiler->PromoteFunction(entry, targetTier);
    if (!compiled || compiled == &HotspotColdTrampoline) [[unlikely]] {
        StepPastJitEntry(regs);
        return;
    }

    if (jitArg > 1) {
        compiler->Policy().OnOsrTransition();
    }
    compiled(regs, jitArg);
}

int OnTier1HotspotPromote(asSVMRegisters* regs, FunctionEntry* entry, asPWORD jitArg) {
    if (!regs || !entry) [[unlikely]] {
        return bc::kJitBcContinue;
    }
    auto* ctx = static_cast<asCContext*>(regs->ctx);
    asCScriptEngine* engine = ctx ? ctx->m_engine : nullptr;
    if (!engine || !engine->jitCompiler) [[unlikely]] {
        return bc::kJitBcContinue;
    }

    auto* compiler = static_cast<compiler::JitCompilerV2*>(engine->jitCompiler);
    if (!compiler->Policy().AllowsTier2()) {
        return bc::kJitBcContinue;
    }
    if (!compiler->Policy().Config().enableOsr && jitArg != 1) {
        return bc::kJitBcContinue;
    }

    asJITFunction tier2Fn = compiler->PromoteFunction(entry, CompileTier::Tier2Opt);
    if (!tier2Fn ||
        static_cast<CompileTier>(entry->tier.load(std::memory_order_acquire)) != CompileTier::Tier2Opt) {
        entry->heat.store(0, std::memory_order_relaxed);
        return bc::kJitBcContinue;
    }

    if (jitArg > 1) {
        compiler->Policy().OnOsrTransition();
    }
    // Execute Tier 2 immediately from this exact JitEntry (OSR); Tier 1 will exit cleanly afterward.
    tier2Fn(regs, jitArg);
    return bc::kJitBcExit;
}

} // namespace asjit::hotspot
