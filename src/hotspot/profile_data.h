#pragma once

#include <angelscript.h>

#include <atomic>
#include <cstdint>
#include <memory>
#include <mutex>
#include <unordered_map>
#include <vector>

class asCScriptFunction;

namespace asjit::hotspot {

enum class CompileTier : uint8_t {
    Tier0Cold     = 0,
    Tier1Baseline = 1,
    Tier2Opt      = 2,
};

enum class IcState : uint8_t {
    Empty       = 0,
    Monomorphic = 1,
    Polymorphic = 2,
};

struct CallSiteProfile {
    std::atomic<void*>    target{nullptr};
    std::atomic<uint32_t> hits{0};
    std::atomic<uint8_t>  state{static_cast<uint8_t>(IcState::Empty)};

    CallSiteProfile() noexcept = default;
    CallSiteProfile(const CallSiteProfile&) = delete;
    CallSiteProfile& operator=(const CallSiteProfile&) = delete;

    void Record(void* observed) noexcept {
        if (!observed) [[unlikely]] return;
        const auto curState = static_cast<IcState>(state.load(std::memory_order_relaxed));
        if (curState == IcState::Polymorphic) return;

        void* existing = target.load(std::memory_order_acquire);
        if (existing == observed) [[likely]] {
            const uint32_t h = hits.load(std::memory_order_relaxed);
            if (h < 0xFFFFu) {
                hits.store(h + 1u, std::memory_order_relaxed);
            }
            return;
        }
        if (existing == nullptr) {
            void* expected = nullptr;
            if (target.compare_exchange_strong(expected, observed, std::memory_order_acq_rel)) {
                state.store(static_cast<uint8_t>(IcState::Monomorphic), std::memory_order_release);
                hits.store(1u, std::memory_order_relaxed);
                return;
            }
            if (expected == observed) {
                hits.fetch_add(1u, std::memory_order_relaxed);
                return;
            }
        }
        state.store(static_cast<uint8_t>(IcState::Polymorphic), std::memory_order_release);
    }
};

struct CallSiteSnapshot {
    uint32_t instrIndex = 0;
    void*    monoTarget = nullptr;
    uint32_t hits       = 0;
    IcState  state      = IcState::Empty;
};

struct ProfileSnapshot {
    uint32_t heat = 0;
    std::unordered_map<uint32_t, CallSiteSnapshot> callSites; // keyed by instruction index

    [[nodiscard]] const CallSiteSnapshot* FindCallSite(uint32_t instrIndex) const noexcept {
        const auto it = callSites.find(instrIndex);
        return it != callSites.end() ? &it->second : nullptr;
    }
};

struct FunctionEntry {
    asCScriptFunction* function   = nullptr;
    uint32_t           entryCount = 0;

    std::atomic<uint32_t>      heat{0};
    std::atomic<uint8_t>       tier{static_cast<uint8_t>(CompileTier::Tier0Cold)};
    std::atomic<asJITFunction> activeFn{nullptr};
    std::atomic<bool>          promoting{false};
    std::atomic<bool>          compileFailed{false};

    std::mutex compileMutex;

    // Allocated once before Tier 1 compilation; stable addresses while FunctionEntry lives.
    std::vector<uint32_t>                         callSiteInstrIndices;
    std::vector<std::unique_ptr<CallSiteProfile>> callSites;

    // Machine code blocks retired on tier upgrade (released only when function/engine is destroyed).
    std::vector<void*> retiredCode;

    [[nodiscard]] ProfileSnapshot SnapshotProfile() const {
        ProfileSnapshot snap;
        snap.heat = heat.load(std::memory_order_relaxed);
        snap.callSites.reserve(callSites.size());
        for (size_t i = 0; i < callSites.size(); ++i) {
            const auto& cs = *callSites[i];
            const auto st = static_cast<IcState>(cs.state.load(std::memory_order_acquire));
            snap.callSites.emplace(callSiteInstrIndices[i], CallSiteSnapshot{
                .instrIndex = callSiteInstrIndices[i],
                .monoTarget = (st == IcState::Monomorphic) ? cs.target.load(std::memory_order_acquire) : nullptr,
                .hits       = cs.hits.load(std::memory_order_relaxed),
                .state      = st,
            });
        }
        return snap;
    }

    [[nodiscard]] CallSiteProfile* FindCallSiteProfile(uint32_t instrIndex) const noexcept {
        for (size_t i = 0; i < callSiteInstrIndices.size(); ++i) {
            if (callSiteInstrIndices[i] == instrIndex) {
                return callSites[i].get();
            }
        }
        return nullptr;
    }
};

} // namespace asjit::hotspot
