#include "compiler/jit_compiler_v2.h"

#include "bytecode/bc_decoder.h"
#include "hotspot/osr_dispatcher.h"

#include <as_scriptfunction.h>

#include <mutex>

namespace asjit::compiler {

JitCompilerV2::JitCompilerV2(JitConfig config)
    : policy_(config),
      pipeline_(codeCache_, policy_.Config()) {}

JitCompilerV2::~JitCompilerV2() {
    DetachAllFunctions();
}

void JitCompilerV2::NewFunction(asIScriptFunction* scriptFunc) {
    if (!scriptFunc) return;
    auto* fn = static_cast<asCScriptFunction*>(scriptFunc);
    if (fn->funcType != asFUNC_SCRIPT || !fn->scriptData) return;

    asUINT bcLen = 0;
    asDWORD* rawBc = fn->GetByteCode(&bcLen);
    if (!rawBc || bcLen == 0) return;

    const uint32_t entryCount = bc::AssignJitEntryIds(std::span<asDWORD>(rawBc, bcLen));
    if (entryCount == 0) return;

    hotspot::FunctionEntry* entry = registry_.Register(fn, entryCount);
    policy_.OnFunctionRegistered();

    const CompileMode mode = policy_.Config().mode;
    if (mode == CompileMode::EagerOpt) {
        (void)PromoteFunction(entry, hotspot::CompileTier::Tier2Opt);
    } else if (mode == CompileMode::BaselineOnly) {
        (void)PromoteFunction(entry, hotspot::CompileTier::Tier1Baseline);
    } else {
        // Tier 0: zero per-function machine code, install shared cold counter trampoline
        entry->activeFn.store(&hotspot::HotspotColdTrampoline, std::memory_order_release);
        entry->tier.store(static_cast<uint8_t>(hotspot::CompileTier::Tier0Cold), std::memory_order_release);
        fn->SetJITFunction(&hotspot::HotspotColdTrampoline);
    }
}

void JitCompilerV2::CleanFunction(asIScriptFunction* scriptFunc, asJITFunction jitFunc) {
    auto* fn = static_cast<asCScriptFunction*>(scriptFunc);
    hotspot::FunctionEntry* entry = fn ? registry_.Find(fn) : nullptr;

    if (entry && entry->promoting.load(std::memory_order_acquire)) {
        // Mid-tier-promotion replacement: retire old code safely until true destruction.
        if (jitFunc && jitFunc != &hotspot::HotspotColdTrampoline) {
            entry->retiredCode.push_back(reinterpret_cast<void*>(jitFunc));
        }
        return;
    }

    std::unique_ptr<hotspot::FunctionEntry> owned = fn ? registry_.Unregister(fn) : nullptr;
    if (owned) {
        std::lock_guard lock(owned->compileMutex);
        codeCache_.ReleaseBatch(owned->retiredCode);
    }
    if (jitFunc && jitFunc != &hotspot::HotspotColdTrampoline) {
        codeCache_.ReleaseNow(reinterpret_cast<void*>(jitFunc));
    }
}

asJITFunction JitCompilerV2::PromoteFunction(hotspot::FunctionEntry* entry,
                                             hotspot::CompileTier targetTier) {
    if (!entry || !entry->function) return nullptr;

    std::lock_guard lock(entry->compileMutex);

    const auto currentTier = static_cast<hotspot::CompileTier>(entry->tier.load(std::memory_order_acquire));
    if (currentTier >= targetTier || entry->compileFailed.load(std::memory_order_acquire)) {
        return entry->activeFn.load(std::memory_order_acquire);
    }

    std::optional<hotspot::ProfileSnapshot> snapshot;
    if (targetTier == hotspot::CompileTier::Tier2Opt &&
        currentTier == hotspot::CompileTier::Tier1Baseline &&
        policy_.Config().enablePgoDevirt) {
        snapshot = entry->SnapshotProfile();
    }

    const auto compiled = pipeline_.Compile(
        entry->function,
        entry,
        targetTier,
        snapshot ? &(*snapshot) : nullptr);

    if (!compiled || !compiled->fn) {
        entry->compileFailed.store(true, std::memory_order_release);
        return entry->activeFn.load(std::memory_order_acquire);
    }

    if (targetTier == hotspot::CompileTier::Tier1Baseline) {
        policy_.OnTier1Compiled(compiled->compileMs);
    } else if (targetTier == hotspot::CompileTier::Tier2Opt) {
        policy_.OnTier2Compiled(compiled->compileMs);
        for (uint32_t d = 0; d < compiled->devirtCount; ++d) {
            policy_.OnPgoDevirtHit();
        }
    }

    entry->promoting.store(true, std::memory_order_release);
    entry->function->SetJITFunction(compiled->fn);
    entry->activeFn.store(compiled->fn, std::memory_order_release);
    entry->tier.store(static_cast<uint8_t>(targetTier), std::memory_order_release);
    entry->promoting.store(false, std::memory_order_release);

    return compiled->fn;
}

void JitCompilerV2::DetachAllFunctions() {
    auto entries = registry_.ClearAll();
    for (auto& entry : entries) {
        if (!entry) continue;
        std::lock_guard lock(entry->compileMutex);
        asJITFunction live = nullptr;
        if (entry->function && entry->function->scriptData) {
            live = entry->function->scriptData->jitFunction;
            entry->function->scriptData->jitFunction = nullptr;
        }
        codeCache_.ReleaseBatch(entry->retiredCode);
        if (live && live != &hotspot::HotspotColdTrampoline) {
            codeCache_.ReleaseNow(reinterpret_cast<void*>(live));
        }
        entry->activeFn.store(nullptr, std::memory_order_release);
    }
}

JitStats JitCompilerV2::Stats() const noexcept {
    return policy_.SnapshotStats(codeCache_.TotalCodeBytes());
}

} // namespace asjit::compiler
