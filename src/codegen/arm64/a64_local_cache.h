#pragma once

#include "analysis/function_analysis.h"

#include <asmjit/a64.h>

#include <cstdint>
#include <vector>

namespace asjit::codegen::a64be {

// Manages typed local variable register caching for AArch64 (GP + FP/SIMD slots).
class A64LocalCache {
public:
    A64LocalCache(asmjit::a64::Compiler& cc,
                  const asmjit::a64::Gp& fp,
                  const analysis::LocalSlotPlan& plan);

    [[nodiscard]] bool Enabled() const noexcept { return plan_.enabled; }

    [[nodiscard]] const asmjit::a64::Gp*  TryGp32(int32_t offset) const noexcept;
    [[nodiscard]] const asmjit::a64::Gp*  TryGp64(int32_t offset) const noexcept;
    [[nodiscard]] const asmjit::a64::Vec* TryFloat(int32_t offset) const noexcept;
    [[nodiscard]] const asmjit::a64::Vec* TryDouble(int32_t offset) const noexcept;

    void LoadEntryFromFrame();
    void LoadAllFromFrame();
    void FlushAll();
    void ReloadAll();

    void Load32(int32_t offset, const asmjit::a64::Gp& dstW) const;
    void Store32(int32_t offset, const asmjit::a64::Gp& srcW) const;

    void Load64Gp(int32_t offset, const asmjit::a64::Gp& dstX) const;
    void Store64Gp(int32_t offset, const asmjit::a64::Gp& srcX) const;

    void LoadPtr(int32_t offset, const asmjit::a64::Gp& dstX) const;
    void StorePtr(int32_t offset, const asmjit::a64::Gp& srcX) const;

    void LoadFloat(int32_t offset, const asmjit::a64::Vec& dstS) const;
    void StoreFloat(int32_t offset, const asmjit::a64::Vec& srcS) const;

    void LoadDouble(int32_t offset, const asmjit::a64::Vec& dstD) const;
    void StoreDouble(int32_t offset, const asmjit::a64::Vec& srcD) const;

private:
    asmjit::a64::Compiler&         cc_;
    asmjit::a64::Gp                fp_;
    const analysis::LocalSlotPlan& plan_;

    std::vector<asmjit::a64::Gp>   gpRegs_;
    std::vector<asmjit::a64::Vec>  fpRegs_;
};

} // namespace asjit::codegen::a64be
