#pragma once

#include "analysis/function_analysis.h"

#include <asmjit/x86.h>

#include <cstdint>
#include <vector>

namespace asjit::codegen::x86be {

class X86LocalCache {
public:
    X86LocalCache(asmjit::x86::Compiler& cc,
                  const asmjit::x86::Gp& fp,
                  const analysis::LocalSlotPlan& plan,
                  bool useAvx);

    void LoadEntryFromFrame();
    void LoadAllFromFrame();
    void FlushAll();
    void ReloadAll();

    [[nodiscard]] bool Enabled() const noexcept { return plan_.enabled; }
    [[nodiscard]] bool IsCached(int32_t offset) const noexcept { return plan_.IsOffsetCached(offset); }

    [[nodiscard]] const asmjit::x86::Gp*  TryGp32(int32_t offset) const noexcept;
    [[nodiscard]] const asmjit::x86::Gp*  TryGp64(int32_t offset) const noexcept;
    [[nodiscard]] const asmjit::x86::Vec* TryFloat(int32_t offset) const noexcept;
    [[nodiscard]] const asmjit::x86::Vec* TryDouble(int32_t offset) const noexcept;

    void Load32(int32_t offset, const asmjit::x86::Gp& dst) const;
    void Store32(int32_t offset, const asmjit::x86::Gp& src) const;

    void Load64Gp(int32_t offset, const asmjit::x86::Gp& dst64) const;
    void Store64Gp(int32_t offset, const asmjit::x86::Gp& src64) const;

    void Load64Split(int32_t offset, const asmjit::x86::Gp& dstLo, const asmjit::x86::Gp& dstHi) const;
    void Store64Split(int32_t offset, const asmjit::x86::Gp& srcLo, const asmjit::x86::Gp& srcHi) const;

    void LoadPtr(int32_t offset, const asmjit::x86::Gp& dstPtr) const;
    void StorePtr(int32_t offset, const asmjit::x86::Gp& srcPtr) const;

    void LoadFloat(int32_t offset, const asmjit::x86::Vec& dstXmm) const;
    void StoreFloat(int32_t offset, const asmjit::x86::Vec& srcXmm) const;

    void LoadDouble(int32_t offset, const asmjit::x86::Vec& dstXmm) const;
    void StoreDouble(int32_t offset, const asmjit::x86::Vec& srcXmm) const;

private:
    asmjit::x86::Compiler&         cc_;
    asmjit::x86::Gp                fp_;
    const analysis::LocalSlotPlan& plan_;
    bool                           useAvx_ = false;

    std::vector<asmjit::x86::Gp>   gpRegs_;
    std::vector<asmjit::x86::Vec>  fpRegs_;
};

} // namespace asjit::codegen::x86be
