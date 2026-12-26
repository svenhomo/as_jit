#pragma once

#include <angelscript.h>
#include <asjit/config.hpp>

#include <atomic>
#include <cstdint>

namespace asjit::hotspot {

class HotspotPolicy {
public:
    explicit HotspotPolicy(JitConfig config) noexcept;

    [[nodiscard]] const JitConfig& Config() const noexcept { return config_; }

    [[nodiscard]] bool ShouldCompileEagerly() const noexcept {
        return config_.mode == CompileMode::EagerOpt;
    }

    [[nodiscard]] bool AllowsTier2() const noexcept {
        return config_.mode != CompileMode::BaselineOnly;
    }

    [[nodiscard]] uint32_t EntryWeight(asPWORD jitArg) const noexcept {
        return jitArg == 1 ? config_.callWeight : config_.backedgeWeight;
    }

    [[nodiscard]] bool ShouldPromoteToTier1(uint32_t heat) const noexcept {
        if (config_.mode == CompileMode::EagerOpt) return true;
        return heat >= config_.tier1Threshold;
    }

    [[nodiscard]] bool ShouldPromoteToTier2(uint32_t heat) const noexcept {
        if (!AllowsTier2()) return false;
        if (config_.mode == CompileMode::EagerOpt) return true;
        return heat >= config_.tier2Threshold;
    }

    void OnFunctionRegistered() noexcept { functionsRegistered_.fetch_add(1, std::memory_order_relaxed); }
    void OnTier1Compiled(double elapsedMs) noexcept;
    void OnTier2Compiled(double elapsedMs) noexcept;
    void OnOsrTransition() noexcept { osrTransitions_.fetch_add(1, std::memory_order_relaxed); }
    void OnPgoDevirtHit() noexcept { pgoDevirtHits_.fetch_add(1, std::memory_order_relaxed); }

    [[nodiscard]] JitStats SnapshotStats(uint64_t codeBytesAllocated) const noexcept;

private:
    static JitConfig NormalizeConfig(JitConfig config) noexcept;

    JitConfig             config_;
    std::atomic<uint64_t> functionsRegistered_{0};
    std::atomic<uint64_t> tier1Compiles_{0};
    std::atomic<uint64_t> tier2Compiles_{0};
    std::atomic<uint64_t> osrTransitions_{0};
    std::atomic<uint64_t> pgoDevirtHits_{0};
    std::atomic<uint64_t> totalCompileTimeNs_{0};
};

} // namespace asjit::hotspot
