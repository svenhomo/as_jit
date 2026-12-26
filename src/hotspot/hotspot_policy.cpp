#include "hotspot/hotspot_policy.h"

#include <algorithm>
#include <cstdlib>
#include <cstring>

namespace asjit::hotspot {

JitConfig HotspotPolicy::NormalizeConfig(JitConfig config) noexcept {
    if (const char* envMode = std::getenv("ASJIT_MODE")) {
        if (std::strcmp(envMode, "tiered") == 0)        config.mode = CompileMode::Tiered;
        else if (std::strcmp(envMode, "eager") == 0)    config.mode = CompileMode::EagerOpt;
        else if (std::strcmp(envMode, "baseline") == 0) config.mode = CompileMode::BaselineOnly;
    }

    if (config.callWeight == 0)     config.callWeight = 1;
    if (config.backedgeWeight == 0) config.backedgeWeight = 1;
    if (config.mode == CompileMode::Tiered) {
        if (config.tier1Threshold == 0) config.tier1Threshold = 1;
        if (config.tier2Threshold <= config.tier1Threshold) {
            config.tier2Threshold = config.tier1Threshold + 1;
        }
    }
    return config;
}

HotspotPolicy::HotspotPolicy(JitConfig config) noexcept
    : config_(NormalizeConfig(config)) {}

void HotspotPolicy::OnTier1Compiled(double elapsedMs) noexcept {
    tier1Compiles_.fetch_add(1, std::memory_order_relaxed);
    totalCompileTimeNs_.fetch_add(static_cast<uint64_t>(std::max(0.0, elapsedMs) * 1e6),
                                  std::memory_order_relaxed);
}

void HotspotPolicy::OnTier2Compiled(double elapsedMs) noexcept {
    tier2Compiles_.fetch_add(1, std::memory_order_relaxed);
    totalCompileTimeNs_.fetch_add(static_cast<uint64_t>(std::max(0.0, elapsedMs) * 1e6),
                                  std::memory_order_relaxed);
}

JitStats HotspotPolicy::SnapshotStats(uint64_t codeBytesAllocated) const noexcept {
    return JitStats{
        .functionsRegistered = functionsRegistered_.load(std::memory_order_relaxed),
        .tier1Compiles       = tier1Compiles_.load(std::memory_order_relaxed),
        .tier2Compiles       = tier2Compiles_.load(std::memory_order_relaxed),
        .osrTransitions      = osrTransitions_.load(std::memory_order_relaxed),
        .pgoDevirtHits       = pgoDevirtHits_.load(std::memory_order_relaxed),
        .codeBytesAllocated  = codeBytesAllocated,
        .totalCompileTimeMs  = static_cast<double>(totalCompileTimeNs_.load(std::memory_order_relaxed)) / 1e6,
    };
}

} // namespace asjit::hotspot
