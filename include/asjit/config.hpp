#pragma once

#include <cstdint>
#include <string_view>

namespace asjit {

enum class Arch : uint8_t {
    X86   = 0,
    X64   = 1,
    Arm64 = 2,
};

enum class CompileMode : uint8_t {
    Tiered       = 0, // Tier0 (cold counter) -> Tier1 (baseline + IC) -> Tier2 (opt + OSR)
    EagerOpt     = 1, // Direct Tier2 optimizing compilation
    BaselineOnly = 2, // Tier1 baseline JIT only
};

struct JitConfig {
    CompileMode mode            = CompileMode::Tiered;
    uint32_t    tier1Threshold  = 16;
    uint32_t    tier2Threshold  = 512;
    uint32_t    callWeight      = 4;
    uint32_t    backedgeWeight  = 1;
    bool        enableOsr       = true;
    bool        enableSimd      = true;
    bool        enableAvx2      = false;
    bool        enableInlining  = true;
    bool        enablePgoDevirt = true;
};

struct JitStats {
    uint64_t functionsRegistered = 0;
    uint64_t tier1Compiles       = 0;
    uint64_t tier2Compiles       = 0;
    uint64_t osrTransitions      = 0;
    uint64_t pgoDevirtHits       = 0;
    uint64_t codeBytesAllocated  = 0;
    double   totalCompileTimeMs  = 0.0;
};

struct CpuSupport {
    bool             supported = false;
    Arch             arch      = Arch::X64;
    bool             hasSse2   = false;
    bool             hasAvx2   = false;
    bool             hasNeon   = false;
    std::string_view error     = {};
};

[[nodiscard]] constexpr std::string_view ArchName(Arch arch) noexcept {
    switch (arch) {
    case Arch::X86:   return "x86";
    case Arch::X64:   return "x64";
    case Arch::Arm64: return "arm64";
    }
    return "unknown";
}

[[nodiscard]] constexpr std::string_view CompileModeName(CompileMode mode) noexcept {
    switch (mode) {
    case CompileMode::Tiered:       return "tiered";
    case CompileMode::EagerOpt:     return "eager";
    case CompileMode::BaselineOnly: return "baseline";
    }
    return "unknown";
}

} // namespace asjit
