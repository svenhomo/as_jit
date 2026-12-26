#include "codegen/arm64/a64_local_cache.h"
#include "codegen/arm64/a64_addr_helper.h"

namespace asjit::codegen::a64be {

A64LocalCache::A64LocalCache(asmjit::a64::Compiler& cc,
                             const asmjit::a64::Gp& fp,
                             const analysis::LocalSlotPlan& plan)
    : cc_(cc), fp_(fp), plan_(plan) {
    if (!plan_.enabled) return;

    gpRegs_.reserve(plan_.gpSlots.size());
    for (const auto& s : plan_.gpSlots) {
        if (s.kind == analysis::SlotKind::Int64 || s.kind == analysis::SlotKind::Pointer) {
            gpRegs_.push_back(cc_.new_gp64("loc64"));
        } else {
            gpRegs_.push_back(cc_.new_gp32("loc32"));
        }
    }

    fpRegs_.reserve(plan_.fpSlots.size());
    for (const auto& s : plan_.fpSlots) {
        if (s.kind == analysis::SlotKind::Float64) {
            fpRegs_.push_back(cc_.new_vec_d("locD"));
        } else {
            fpRegs_.push_back(cc_.new_vec_s("locF"));
        }
    }
}

void A64LocalCache::LoadEntryFromFrame() {
    if (!plan_.enabled) return;
    for (size_t i = 0; i < plan_.gpSlots.size(); ++i) {
        const auto& s = plan_.gpSlots[i];
        if (s.offset > 0) {
            cc_.mov(gpRegs_[i], 0);
            continue;
        }
        const int64_t disp = -static_cast<int64_t>(s.offset) * 4;
        if (s.kind == analysis::SlotKind::Int64 || s.kind == analysis::SlotKind::Pointer) {
            a64be::Load64(cc_, fp_, disp, gpRegs_[i]);
        } else {
            a64be::Load32(cc_, fp_, disp, gpRegs_[i]);
        }
    }
    for (size_t i = 0; i < plan_.fpSlots.size(); ++i) {
        const auto& s = plan_.fpSlots[i];
        if (s.offset > 0) {
            if (s.kind == analysis::SlotKind::Float64) cc_.fmov(fpRegs_[i].d(), asmjit::a64::xzr);
            else                                       cc_.fmov(fpRegs_[i].s(), asmjit::a64::wzr);
            continue;
        }
        const int64_t disp = -static_cast<int64_t>(s.offset) * 4;
        if (s.kind == analysis::SlotKind::Float64) {
            a64be::LoadDouble(cc_, fp_, disp, fpRegs_[i]);
        } else {
            a64be::LoadFloat(cc_, fp_, disp, fpRegs_[i]);
        }
    }
}

void A64LocalCache::LoadAllFromFrame() {
    if (!plan_.enabled) return;
    for (size_t i = 0; i < plan_.gpSlots.size(); ++i) {
        const auto& s = plan_.gpSlots[i];
        const int64_t disp = -static_cast<int64_t>(s.offset) * 4;
        if (s.kind == analysis::SlotKind::Int64 || s.kind == analysis::SlotKind::Pointer) {
            a64be::Load64(cc_, fp_, disp, gpRegs_[i]);
        } else {
            a64be::Load32(cc_, fp_, disp, gpRegs_[i]);
        }
    }
    for (size_t i = 0; i < plan_.fpSlots.size(); ++i) {
        const auto& s = plan_.fpSlots[i];
        const int64_t disp = -static_cast<int64_t>(s.offset) * 4;
        if (s.kind == analysis::SlotKind::Float64) {
            a64be::LoadDouble(cc_, fp_, disp, fpRegs_[i]);
        } else {
            a64be::LoadFloat(cc_, fp_, disp, fpRegs_[i]);
        }
    }
}

void A64LocalCache::FlushAll() {
    if (!plan_.enabled) return;
    for (size_t i = 0; i < plan_.gpSlots.size(); ++i) {
        const auto& s = plan_.gpSlots[i];
        const int64_t disp = -static_cast<int64_t>(s.offset) * 4;
        if (s.kind == analysis::SlotKind::Int64 || s.kind == analysis::SlotKind::Pointer) {
            a64be::Store64(cc_, fp_, disp, gpRegs_[i]);
        } else {
            a64be::Store32(cc_, fp_, disp, gpRegs_[i]);
        }
    }
    for (size_t i = 0; i < plan_.fpSlots.size(); ++i) {
        const auto& s = plan_.fpSlots[i];
        const int64_t disp = -static_cast<int64_t>(s.offset) * 4;
        if (s.kind == analysis::SlotKind::Float64) {
            a64be::StoreDouble(cc_, fp_, disp, fpRegs_[i]);
        } else {
            a64be::StoreFloat(cc_, fp_, disp, fpRegs_[i]);
        }
    }
}

void A64LocalCache::ReloadAll() {
    LoadAllFromFrame();
}

const asmjit::a64::Gp* A64LocalCache::TryGp32(int32_t offset) const noexcept {
    const int32_t idx = plan_.FindGpSlot(offset);
    if (idx >= 0 && plan_.gpSlots[static_cast<size_t>(idx)].kind == analysis::SlotKind::Int32) {
        return &gpRegs_[static_cast<size_t>(idx)];
    }
    return nullptr;
}

const asmjit::a64::Gp* A64LocalCache::TryGp64(int32_t offset) const noexcept {
    const int32_t idx = plan_.FindGpSlot(offset);
    if (idx >= 0 && plan_.gpSlots[static_cast<size_t>(idx)].kind == analysis::SlotKind::Int64) {
        return &gpRegs_[static_cast<size_t>(idx)];
    }
    return nullptr;
}

const asmjit::a64::Vec* A64LocalCache::TryFloat(int32_t offset) const noexcept {
    const int32_t idx = plan_.FindFpSlot(offset);
    if (idx >= 0 && plan_.fpSlots[static_cast<size_t>(idx)].kind == analysis::SlotKind::Float32) {
        return &fpRegs_[static_cast<size_t>(idx)];
    }
    return nullptr;
}

const asmjit::a64::Vec* A64LocalCache::TryDouble(int32_t offset) const noexcept {
    const int32_t idx = plan_.FindFpSlot(offset);
    if (idx >= 0 && plan_.fpSlots[static_cast<size_t>(idx)].kind == analysis::SlotKind::Float64) {
        return &fpRegs_[static_cast<size_t>(idx)];
    }
    return nullptr;
}

void A64LocalCache::Load32(int32_t offset, const asmjit::a64::Gp& dstW) const {
    if (const int32_t idx = plan_.FindGpSlot(offset); idx >= 0) {
        cc_.mov(dstW, gpRegs_[static_cast<size_t>(idx)].w());
        return;
    }
    if (const int32_t fidx = plan_.FindFpSlot(offset);
        fidx >= 0 && plan_.fpSlots[static_cast<size_t>(fidx)].kind == analysis::SlotKind::Float32) {
        cc_.fmov(dstW, fpRegs_[static_cast<size_t>(fidx)].s());
        return;
    }
    a64be::Load32(cc_, fp_, -static_cast<int64_t>(offset) * 4, dstW);
}

void A64LocalCache::Store32(int32_t offset, const asmjit::a64::Gp& srcW) const {
    if (const int32_t idx = plan_.FindGpSlot(offset); idx >= 0) {
        cc_.mov(gpRegs_[static_cast<size_t>(idx)].w(), srcW);
        return;
    }
    if (const int32_t fidx = plan_.FindFpSlot(offset);
        fidx >= 0 && plan_.fpSlots[static_cast<size_t>(fidx)].kind == analysis::SlotKind::Float32) {
        cc_.fmov(fpRegs_[static_cast<size_t>(fidx)].s(), srcW);
        return;
    }
    a64be::Store32(cc_, fp_, -static_cast<int64_t>(offset) * 4, srcW);
}

void A64LocalCache::Load64Gp(int32_t offset, const asmjit::a64::Gp& dstX) const {
    if (const int32_t idx = plan_.FindGpSlot(offset); idx >= 0) {
        cc_.mov(dstX, gpRegs_[static_cast<size_t>(idx)].x());
        return;
    }
    if (const int32_t fidx = plan_.FindFpSlot(offset);
        fidx >= 0 && plan_.fpSlots[static_cast<size_t>(fidx)].kind == analysis::SlotKind::Float64) {
        cc_.fmov(dstX, fpRegs_[static_cast<size_t>(fidx)].d());
        return;
    }
    a64be::Load64(cc_, fp_, -static_cast<int64_t>(offset) * 4, dstX);
}

void A64LocalCache::Store64Gp(int32_t offset, const asmjit::a64::Gp& srcX) const {
    if (const int32_t idx = plan_.FindGpSlot(offset); idx >= 0) {
        cc_.mov(gpRegs_[static_cast<size_t>(idx)].x(), srcX);
        return;
    }
    if (const int32_t fidx = plan_.FindFpSlot(offset);
        fidx >= 0 && plan_.fpSlots[static_cast<size_t>(fidx)].kind == analysis::SlotKind::Float64) {
        cc_.fmov(fpRegs_[static_cast<size_t>(fidx)].d(), srcX);
        return;
    }
    a64be::Store64(cc_, fp_, -static_cast<int64_t>(offset) * 4, srcX);
}

void A64LocalCache::LoadPtr(int32_t offset, const asmjit::a64::Gp& dstX) const {
    Load64Gp(offset, dstX);
}

void A64LocalCache::StorePtr(int32_t offset, const asmjit::a64::Gp& srcX) const {
    Store64Gp(offset, srcX);
}

void A64LocalCache::LoadFloat(int32_t offset, const asmjit::a64::Vec& dstS) const {
    if (const int32_t fidx = plan_.FindFpSlot(offset);
        fidx >= 0 && plan_.fpSlots[static_cast<size_t>(fidx)].kind == analysis::SlotKind::Float32) {
        cc_.fmov(dstS, fpRegs_[static_cast<size_t>(fidx)].s());
        return;
    }
    if (const int32_t gidx = plan_.FindGpSlot(offset); gidx >= 0) {
        cc_.fmov(dstS, gpRegs_[static_cast<size_t>(gidx)].w());
        return;
    }
    a64be::LoadFloat(cc_, fp_, -static_cast<int64_t>(offset) * 4, dstS);
}

void A64LocalCache::StoreFloat(int32_t offset, const asmjit::a64::Vec& srcS) const {
    if (const int32_t fidx = plan_.FindFpSlot(offset);
        fidx >= 0 && plan_.fpSlots[static_cast<size_t>(fidx)].kind == analysis::SlotKind::Float32) {
        cc_.fmov(fpRegs_[static_cast<size_t>(fidx)].s(), srcS);
        return;
    }
    if (const int32_t gidx = plan_.FindGpSlot(offset); gidx >= 0) {
        cc_.fmov(gpRegs_[static_cast<size_t>(gidx)].w(), srcS);
        return;
    }
    a64be::StoreFloat(cc_, fp_, -static_cast<int64_t>(offset) * 4, srcS);
}

void A64LocalCache::LoadDouble(int32_t offset, const asmjit::a64::Vec& dstD) const {
    if (const int32_t fidx = plan_.FindFpSlot(offset);
        fidx >= 0 && plan_.fpSlots[static_cast<size_t>(fidx)].kind == analysis::SlotKind::Float64) {
        cc_.fmov(dstD, fpRegs_[static_cast<size_t>(fidx)].d());
        return;
    }
    if (const int32_t gidx = plan_.FindGpSlot(offset); gidx >= 0) {
        cc_.fmov(dstD, gpRegs_[static_cast<size_t>(gidx)].x());
        return;
    }
    a64be::LoadDouble(cc_, fp_, -static_cast<int64_t>(offset) * 4, dstD);
}

void A64LocalCache::StoreDouble(int32_t offset, const asmjit::a64::Vec& srcD) const {
    if (const int32_t fidx = plan_.FindFpSlot(offset);
        fidx >= 0 && plan_.fpSlots[static_cast<size_t>(fidx)].kind == analysis::SlotKind::Float64) {
        cc_.fmov(fpRegs_[static_cast<size_t>(fidx)].d(), srcD);
        return;
    }
    if (const int32_t gidx = plan_.FindGpSlot(offset); gidx >= 0) {
        cc_.fmov(gpRegs_[static_cast<size_t>(gidx)].x(), srcD);
        return;
    }
    a64be::StoreDouble(cc_, fp_, -static_cast<int64_t>(offset) * 4, srcD);
}

} // namespace asjit::codegen::a64be
