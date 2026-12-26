#include "api/cpu_support.h"
#include <asjit/jit_engine.hpp>

namespace asjit::detail {

CpuSupport EvaluateCpuSupport(const asmjit::CpuFeatures& features, bool requireAvx2) noexcept {
    CpuSupport info{};

#if defined(ASJIT_ARCH_ARM64)
    info.arch = Arch::Arm64;
    info.hasNeon = features.arm().has_asimd();
    // On AArch64 ASIMD/NEON is architecturally baseline; allow if reported or fallback cleanly
    if (!info.hasNeon) {
        info.supported = false;
        info.error = "ARM64 ASIMD (NEON) support is required by asjit";
        return info;
    }
    if (requireAvx2) {
        info.supported = false;
        info.error = "AVX2 is only available on x86/x64 architectures";
        return info;
    }
    info.supported = true;
    return info;
#else
#  if defined(ASJIT_ARCH_X64)
    info.arch = Arch::X64;
#  else
    info.arch = Arch::X86;
#  endif
    info.hasSse2 = features.x86().has_sse2();
    info.hasAvx2 = features.x86().has_avx2();
    if (!info.hasSse2) {
        info.supported = false;
        info.error = "SSE2 CPU support is required by asjit";
        return info;
    }
#  if defined(ASJIT_BUILD_AVX2) && ASJIT_BUILD_AVX2
    (void)requireAvx2;
    const bool needAvx2 = true;
#  else
    const bool needAvx2 = requireAvx2;
#  endif
    if (needAvx2 && !info.hasAvx2) {
        info.supported = false;
        info.error = "AVX2 CPU and operating system support is required by this configuration";
        return info;
    }
    info.supported = true;
    return info;
#endif
}

} // namespace asjit::detail

namespace asjit {

CpuSupport CheckCpuSupport(bool requireAvx2) noexcept {
    return detail::EvaluateCpuSupport(asmjit::CpuInfo::host().features(), requireAvx2);
}

} // namespace asjit
