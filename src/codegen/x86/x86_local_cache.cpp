#include "codegen/x86/x86_local_cache.h"
#include "codegen/x86/x86_emit_context.h"

namespace asjit::codegen::x86be {

X86LocalCache::X86LocalCache(asmjit::x86::Compiler& cc,
                             const asmjit::x86::Gp& fp,
                             const analysis::LocalSlotPlan& plan,
                             bool useAvx)
    : cc_(cc), fp_(fp), plan_(plan), useAvx_(useAvx) {
    if (!plan_.enabled) return;

    gpRegs_.reserve(plan_.gpSlots.size());
    for (const auto& slot : plan_.gpSlots) {
        if constexpr (kIs64) {
            if (slot.kind == analysis::SlotKind::Int64) {
                gpRegs_.push_back(cc_.new_gp64("loc64"));
                continue;
            }
        }
        gpRegs_.push_back(cc_.new_gp32("loc32"));
    }

    fpRegs_.reserve(plan_.fpSlots.size());
    for (const auto& slot : plan_.fpSlots) {
        if (slot.kind == analysis::SlotKind::Float64) {
            fpRegs_.push_back(cc_.new_xmm_sd("locF64"));
        } else {
            fpRegs_.push_back(cc_.new_xmm_ss("locF32"));
        }
    }
}

void X86LocalCache::LoadEntryFromFrame() {
    if (!plan_.enabled) return;
    for (size_t i = 0; i < gpRegs_.size(); ++i) {
        const auto& slot = plan_.gpSlots[i];
        if (slot.offset > 0) {
            // 0-latency zero-idiom defines vreg for RA without reading uninitialized stack frame
            cc_.xor_(gpRegs_[i].r32(), gpRegs_[i].r32());
            continue;
        }
        if constexpr (kIs64) {
            if (slot.kind == analysis::SlotKind::Int64) {
                cc_.mov(gpRegs_[i], asmjit::x86::qword_ptr(fp_, -slot.offset * 4));
                continue;
            }
        }
        cc_.mov(gpRegs_[i], asmjit::x86::dword_ptr(fp_, -slot.offset * 4));
    }
    for (size_t i = 0; i < fpRegs_.size(); ++i) {
        const auto& slot = plan_.fpSlots[i];
        if (slot.offset > 0) {
            if (useAvx_) cc_.vxorps(fpRegs_[i], fpRegs_[i], fpRegs_[i]);
            else         cc_.xorps(fpRegs_[i], fpRegs_[i]);
            continue;
        }
        if (slot.kind == analysis::SlotKind::Float64) {
            const auto mem = asmjit::x86::qword_ptr(fp_, -slot.offset * 4);
            if (useAvx_) cc_.vmovsd(fpRegs_[i], mem);
            else         cc_.movsd(fpRegs_[i], mem);
        } else {
            const auto mem = asmjit::x86::dword_ptr(fp_, -slot.offset * 4);
            if (useAvx_) cc_.vmovss(fpRegs_[i], mem);
            else         cc_.movss(fpRegs_[i], mem);
        }
    }
}

void X86LocalCache::LoadAllFromFrame() {
    ReloadAll();
}

void X86LocalCache::FlushAll() {
    if (!plan_.enabled) return;
    for (size_t i = 0; i < gpRegs_.size(); ++i) {
        const auto& slot = plan_.gpSlots[i];
        if constexpr (kIs64) {
            if (slot.kind == analysis::SlotKind::Int64) {
                cc_.mov(asmjit::x86::qword_ptr(fp_, -slot.offset * 4), gpRegs_[i]);
                continue;
            }
        }
        cc_.mov(asmjit::x86::dword_ptr(fp_, -slot.offset * 4), gpRegs_[i]);
    }
    for (size_t i = 0; i < fpRegs_.size(); ++i) {
        const auto& slot = plan_.fpSlots[i];
        if (slot.kind == analysis::SlotKind::Float64) {
            const auto mem = asmjit::x86::qword_ptr(fp_, -slot.offset * 4);
            if (useAvx_) cc_.vmovsd(mem, fpRegs_[i]);
            else         cc_.movsd(mem, fpRegs_[i]);
        } else {
            const auto mem = asmjit::x86::dword_ptr(fp_, -slot.offset * 4);
            if (useAvx_) cc_.vmovss(mem, fpRegs_[i]);
            else         cc_.movss(mem, fpRegs_[i]);
        }
    }
}

void X86LocalCache::ReloadAll() {
    if (!plan_.enabled) return;
    for (size_t i = 0; i < gpRegs_.size(); ++i) {
        const auto& slot = plan_.gpSlots[i];
        if constexpr (kIs64) {
            if (slot.kind == analysis::SlotKind::Int64) {
                cc_.mov(gpRegs_[i], asmjit::x86::qword_ptr(fp_, -slot.offset * 4));
                continue;
            }
        }
        cc_.mov(gpRegs_[i], asmjit::x86::dword_ptr(fp_, -slot.offset * 4));
    }
    for (size_t i = 0; i < fpRegs_.size(); ++i) {
        const auto& slot = plan_.fpSlots[i];
        if (slot.kind == analysis::SlotKind::Float64) {
            const auto mem = asmjit::x86::qword_ptr(fp_, -slot.offset * 4);
            if (useAvx_) cc_.vmovsd(fpRegs_[i], mem);
            else         cc_.movsd(fpRegs_[i], mem);
        } else {
            const auto mem = asmjit::x86::dword_ptr(fp_, -slot.offset * 4);
            if (useAvx_) cc_.vmovss(fpRegs_[i], mem);
            else         cc_.movss(fpRegs_[i], mem);
        }
    }
}

const asmjit::x86::Gp* X86LocalCache::TryGp32(int32_t offset) const noexcept {
    const int32_t idx = plan_.FindGpSlot(offset);
    if (idx >= 0 && plan_.gpSlots[static_cast<size_t>(idx)].kind == analysis::SlotKind::Int32) {
        return &gpRegs_[static_cast<size_t>(idx)];
    }
    return nullptr;
}

const asmjit::x86::Gp* X86LocalCache::TryGp64(int32_t offset) const noexcept {
    if constexpr (kIs64) {
        const int32_t idx = plan_.FindGpSlot(offset);
        if (idx >= 0 && plan_.gpSlots[static_cast<size_t>(idx)].kind == analysis::SlotKind::Int64) {
            return &gpRegs_[static_cast<size_t>(idx)];
        }
    }
    return nullptr;
}

const asmjit::x86::Vec* X86LocalCache::TryFloat(int32_t offset) const noexcept {
    const int32_t idx = plan_.FindFpSlot(offset);
    if (idx >= 0 && plan_.fpSlots[static_cast<size_t>(idx)].kind == analysis::SlotKind::Float32) {
        return &fpRegs_[static_cast<size_t>(idx)];
    }
    return nullptr;
}

const asmjit::x86::Vec* X86LocalCache::TryDouble(int32_t offset) const noexcept {
    const int32_t idx = plan_.FindFpSlot(offset);
    if (idx >= 0 && plan_.fpSlots[static_cast<size_t>(idx)].kind == analysis::SlotKind::Float64) {
        return &fpRegs_[static_cast<size_t>(idx)];
    }
    return nullptr;
}

void X86LocalCache::Load32(int32_t offset, const asmjit::x86::Gp& dst) const {
    if (const int32_t idx = plan_.FindGpSlot(offset); idx >= 0) {
        cc_.mov(dst, gpRegs_[static_cast<size_t>(idx)].r32());
        return;
    }
    if (const int32_t fidx = plan_.FindFpSlot(offset);
        fidx >= 0 && plan_.fpSlots[static_cast<size_t>(fidx)].kind == analysis::SlotKind::Float32) {
        if (useAvx_) cc_.vmovd(dst, fpRegs_[static_cast<size_t>(fidx)]);
        else         cc_.movd(dst, fpRegs_[static_cast<size_t>(fidx)]);
        return;
    }
    cc_.mov(dst, asmjit::x86::dword_ptr(fp_, -offset * 4));
}

void X86LocalCache::Store32(int32_t offset, const asmjit::x86::Gp& src) const {
    if (const int32_t idx = plan_.FindGpSlot(offset); idx >= 0) {
        cc_.mov(gpRegs_[static_cast<size_t>(idx)].r32(), src);
        return;
    }
    if (const int32_t fidx = plan_.FindFpSlot(offset);
        fidx >= 0 && plan_.fpSlots[static_cast<size_t>(fidx)].kind == analysis::SlotKind::Float32) {
        if (useAvx_) cc_.vmovd(fpRegs_[static_cast<size_t>(fidx)], src);
        else         cc_.movd(fpRegs_[static_cast<size_t>(fidx)], src);
        return;
    }
    cc_.mov(asmjit::x86::dword_ptr(fp_, -offset * 4), src);
}

void X86LocalCache::Load64Gp(int32_t offset, const asmjit::x86::Gp& dst64) const {
    if constexpr (kIs64) {
        if (const int32_t idx = plan_.FindGpSlot(offset); idx >= 0) {
            cc_.mov(dst64, gpRegs_[static_cast<size_t>(idx)]);
            return;
        }
        if (const int32_t fidx = plan_.FindFpSlot(offset);
            fidx >= 0 && plan_.fpSlots[static_cast<size_t>(fidx)].kind == analysis::SlotKind::Float64) {
            if (useAvx_) cc_.vmovq(dst64, fpRegs_[static_cast<size_t>(fidx)]);
            else         cc_.movq(dst64, fpRegs_[static_cast<size_t>(fidx)]);
            return;
        }
        cc_.mov(dst64, asmjit::x86::qword_ptr(fp_, -offset * 4));
    }
}

void X86LocalCache::Store64Gp(int32_t offset, const asmjit::x86::Gp& src64) const {
    if constexpr (kIs64) {
        if (const int32_t idx = plan_.FindGpSlot(offset); idx >= 0) {
            cc_.mov(gpRegs_[static_cast<size_t>(idx)], src64);
            return;
        }
        if (const int32_t fidx = plan_.FindFpSlot(offset);
            fidx >= 0 && plan_.fpSlots[static_cast<size_t>(fidx)].kind == analysis::SlotKind::Float64) {
            if (useAvx_) cc_.vmovq(fpRegs_[static_cast<size_t>(fidx)], src64);
            else         cc_.movq(fpRegs_[static_cast<size_t>(fidx)], src64);
            return;
        }
        cc_.mov(asmjit::x86::qword_ptr(fp_, -offset * 4), src64);
    }
}

void X86LocalCache::Load64Split(int32_t offset,
                                const asmjit::x86::Gp& dstLo,
                                const asmjit::x86::Gp& dstHi) const {
    if (const int32_t fidx = plan_.FindFpSlot(offset);
        fidx >= 0 && plan_.fpSlots[static_cast<size_t>(fidx)].kind == analysis::SlotKind::Float64) {
        const auto& r = fpRegs_[static_cast<size_t>(fidx)];
        asmjit::x86::Vec hi = cc_.new_xmm("hi64");
        if (useAvx_) {
            cc_.vmovd(dstLo, r);
            cc_.vpshufd(hi, r, 1);
            cc_.vmovd(dstHi, hi);
        } else {
            cc_.movd(dstLo, r);
            cc_.pshufd(hi, r, 1);
            cc_.movd(dstHi, hi);
        }
        return;
    }
    Load32(offset, dstLo);
    Load32(offset - 1, dstHi);
}

void X86LocalCache::Store64Split(int32_t offset,
                                 const asmjit::x86::Gp& srcLo,
                                 const asmjit::x86::Gp& srcHi) const {
    if (const int32_t fidx = plan_.FindFpSlot(offset);
        fidx >= 0 && plan_.fpSlots[static_cast<size_t>(fidx)].kind == analysis::SlotKind::Float64) {
        const auto& r = fpRegs_[static_cast<size_t>(fidx)];
        asmjit::x86::Vec lo = cc_.new_xmm("lo64");
        asmjit::x86::Vec hi = cc_.new_xmm("hi64");
        if (useAvx_) {
            cc_.vmovd(lo, srcLo);
            cc_.vmovd(hi, srcHi);
            cc_.vpunpckldq(r, lo, hi);
        } else {
            cc_.movd(lo, srcLo);
            cc_.movd(hi, srcHi);
            cc_.punpckldq(lo, hi);
            cc_.movapd(r, lo);
        }
        return;
    }
    Store32(offset, srcLo);
    Store32(offset - 1, srcHi);
}

void X86LocalCache::LoadPtr(int32_t offset, const asmjit::x86::Gp& dstPtr) const {
    if constexpr (kIs64) {
        Load64Gp(offset, dstPtr);
    } else {
        Load32(offset, dstPtr);
    }
}

void X86LocalCache::StorePtr(int32_t offset, const asmjit::x86::Gp& srcPtr) const {
    if constexpr (kIs64) {
        Store64Gp(offset, srcPtr);
    } else {
        Store32(offset, srcPtr);
    }
}

void X86LocalCache::LoadFloat(int32_t offset, const asmjit::x86::Vec& dstXmm) const {
    if (const int32_t fidx = plan_.FindFpSlot(offset); fidx >= 0) {
        if (useAvx_) cc_.vmovaps(dstXmm, fpRegs_[static_cast<size_t>(fidx)]);
        else         cc_.movaps(dstXmm, fpRegs_[static_cast<size_t>(fidx)]);
        return;
    }
    if (const int32_t gidx = plan_.FindGpSlot(offset); gidx >= 0) {
        if (useAvx_) cc_.vmovd(dstXmm, gpRegs_[static_cast<size_t>(gidx)].r32());
        else         cc_.movd(dstXmm, gpRegs_[static_cast<size_t>(gidx)].r32());
        return;
    }
    const auto mem = asmjit::x86::dword_ptr(fp_, -offset * 4);
    if (useAvx_) cc_.vmovss(dstXmm, mem);
    else         cc_.movss(dstXmm, mem);
}

void X86LocalCache::StoreFloat(int32_t offset, const asmjit::x86::Vec& srcXmm) const {
    if (const int32_t fidx = plan_.FindFpSlot(offset); fidx >= 0) {
        if (useAvx_) cc_.vmovaps(fpRegs_[static_cast<size_t>(fidx)], srcXmm);
        else         cc_.movaps(fpRegs_[static_cast<size_t>(fidx)], srcXmm);
        return;
    }
    if (const int32_t gidx = plan_.FindGpSlot(offset); gidx >= 0) {
        if (useAvx_) cc_.vmovd(gpRegs_[static_cast<size_t>(gidx)].r32(), srcXmm);
        else         cc_.movd(gpRegs_[static_cast<size_t>(gidx)].r32(), srcXmm);
        return;
    }
    const auto mem = asmjit::x86::dword_ptr(fp_, -offset * 4);
    if (useAvx_) cc_.vmovss(mem, srcXmm);
    else         cc_.movss(mem, srcXmm);
}

void X86LocalCache::LoadDouble(int32_t offset, const asmjit::x86::Vec& dstXmm) const {
    if (const int32_t fidx = plan_.FindFpSlot(offset); fidx >= 0) {
        if (useAvx_) cc_.vmovapd(dstXmm, fpRegs_[static_cast<size_t>(fidx)]);
        else         cc_.movapd(dstXmm, fpRegs_[static_cast<size_t>(fidx)]);
        return;
    }
    if constexpr (kIs64) {
        if (const int32_t gidx = plan_.FindGpSlot(offset); gidx >= 0) {
            if (useAvx_) cc_.vmovq(dstXmm, gpRegs_[static_cast<size_t>(gidx)]);
            else         cc_.movq(dstXmm, gpRegs_[static_cast<size_t>(gidx)]);
            return;
        }
    }
    const auto mem = asmjit::x86::qword_ptr(fp_, -offset * 4);
    if (useAvx_) cc_.vmovsd(dstXmm, mem);
    else         cc_.movsd(dstXmm, mem);
}

void X86LocalCache::StoreDouble(int32_t offset, const asmjit::x86::Vec& srcXmm) const {
    if (const int32_t fidx = plan_.FindFpSlot(offset); fidx >= 0) {
        if (useAvx_) cc_.vmovapd(fpRegs_[static_cast<size_t>(fidx)], srcXmm);
        else         cc_.movapd(fpRegs_[static_cast<size_t>(fidx)], srcXmm);
        return;
    }
    if constexpr (kIs64) {
        if (const int32_t gidx = plan_.FindGpSlot(offset); gidx >= 0) {
            if (useAvx_) cc_.vmovq(gpRegs_[static_cast<size_t>(gidx)], srcXmm);
            else         cc_.movq(gpRegs_[static_cast<size_t>(gidx)], srcXmm);
            return;
        }
    }
    const auto mem = asmjit::x86::qword_ptr(fp_, -offset * 4);
    if (useAvx_) cc_.vmovsd(mem, srcXmm);
    else         cc_.movsd(mem, srcXmm);
}

} // namespace asjit::codegen::x86be
