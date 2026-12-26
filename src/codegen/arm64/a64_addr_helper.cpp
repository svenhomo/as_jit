#include "codegen/arm64/a64_addr_helper.h"

namespace asjit::codegen::a64be {

namespace {

constexpr bool FitsScaledUnsigned(int64_t disp, int64_t align) noexcept {
    return disp >= 0 && (disp % align) == 0 && disp <= (4095 * align);
}

constexpr bool FitsUnscaledSigned(int64_t disp) noexcept {
    return disp >= -256 && disp <= 255;
}

asmjit::a64::Gp MaterializeAddr(asmjit::a64::Compiler& cc,
                                const asmjit::a64::Gp& base,
                                int64_t disp) {
    asmjit::a64::Gp addr = cc.new_gp64("ea");
    AddImm64(cc, addr, base, disp);
    return addr;
}

} // namespace

void AddImm64(asmjit::a64::Compiler& cc, const asmjit::a64::Gp& dst, const asmjit::a64::Gp& src, int64_t imm) {
    using namespace asmjit;
    if (imm == 0) {
        if (dst != src) cc.mov(dst, src);
        return;
    }
    if (imm > 0 && imm <= 4095) {
        cc.add(dst, src, Imm(imm));
        return;
    }
    if (imm < 0 && imm >= -4095) {
        cc.sub(dst, src, Imm(-imm));
        return;
    }
    a64::Gp tmp = cc.new_gp64("imm64");
    cc.mov(tmp, Imm(imm));
    cc.add(dst, src, tmp);
}

void SubImm64(asmjit::a64::Compiler& cc, const asmjit::a64::Gp& dst, const asmjit::a64::Gp& src, int64_t imm) {
    AddImm64(cc, dst, src, -imm);
}

void AddImm32(asmjit::a64::Compiler& cc, const asmjit::a64::Gp& dst, const asmjit::a64::Gp& src, int32_t imm) {
    using namespace asmjit;
    if (imm == 0) {
        if (dst != src) cc.mov(dst, src);
        return;
    }
    if (imm > 0 && imm <= 4095) {
        cc.add(dst, src, Imm(imm));
        return;
    }
    if (imm < 0 && imm >= -4095) {
        cc.sub(dst, src, Imm(-imm));
        return;
    }
    a64::Gp tmp = cc.new_gp32("imm32");
    cc.mov(tmp, Imm(imm));
    cc.add(dst, src, tmp);
}

void SubImm32(asmjit::a64::Compiler& cc, const asmjit::a64::Gp& dst, const asmjit::a64::Gp& src, int32_t imm) {
    using namespace asmjit;
    if (imm == 0) {
        if (dst != src) cc.mov(dst, src);
        return;
    }
    if (imm > 0 && imm <= 4095) {
        cc.sub(dst, src, Imm(imm));
        return;
    }
    if (imm < 0 && imm >= -4095) {
        cc.add(dst, src, Imm(-imm));
        return;
    }
    a64::Gp tmp = cc.new_gp32("imm32");
    cc.mov(tmp, Imm(imm));
    cc.sub(dst, src, tmp);
}

void CmpImm32(asmjit::a64::Compiler& cc, const asmjit::a64::Gp& regW, int32_t imm) {
    using namespace asmjit;
    if (imm >= 0 && imm <= 4095) {
        cc.cmp(regW, Imm(imm));
        return;
    }
    a64::Gp tmp = cc.new_gp32("cmp32");
    cc.mov(tmp, Imm(imm));
    cc.cmp(regW, tmp);
}

void CmpImmU32(asmjit::a64::Compiler& cc, const asmjit::a64::Gp& regW, uint32_t imm) {
    using namespace asmjit;
    if (imm <= 4095u) {
        cc.cmp(regW, Imm(imm));
        return;
    }
    a64::Gp tmp = cc.new_gp32("cmpU32");
    cc.mov(tmp, Imm(imm));
    cc.cmp(regW, tmp);
}

void CmpImm64(asmjit::a64::Compiler& cc, const asmjit::a64::Gp& regX, int64_t imm) {
    using namespace asmjit;
    if (imm >= 0 && imm <= 4095) {
        cc.cmp(regX, Imm(imm));
        return;
    }
    a64::Gp tmp = cc.new_gp64("cmp64");
    cc.mov(tmp, Imm(imm));
    cc.cmp(regX, tmp);
}

void Load8Z(asmjit::a64::Compiler& cc, const asmjit::a64::Gp& base, int64_t disp, const asmjit::a64::Gp& dstW) {
    using namespace asmjit;
    if (FitsScaledUnsigned(disp, 1)) {
        cc.ldrb(dstW, a64::ptr(base, static_cast<int32_t>(disp)));
    } else if (FitsUnscaledSigned(disp)) {
        cc.ldurb(dstW, a64::ptr(base, static_cast<int32_t>(disp)));
    } else {
        a64::Gp ea = MaterializeAddr(cc, base, disp);
        cc.ldrb(dstW, a64::ptr(ea));
    }
}

void Store8(asmjit::a64::Compiler& cc, const asmjit::a64::Gp& base, int64_t disp, const asmjit::a64::Gp& srcW) {
    using namespace asmjit;
    if (FitsScaledUnsigned(disp, 1)) {
        cc.strb(srcW, a64::ptr(base, static_cast<int32_t>(disp)));
    } else if (FitsUnscaledSigned(disp)) {
        cc.sturb(srcW, a64::ptr(base, static_cast<int32_t>(disp)));
    } else {
        a64::Gp ea = MaterializeAddr(cc, base, disp);
        cc.strb(srcW, a64::ptr(ea));
    }
}

void Load16Z(asmjit::a64::Compiler& cc, const asmjit::a64::Gp& base, int64_t disp, const asmjit::a64::Gp& dstW) {
    using namespace asmjit;
    if (FitsScaledUnsigned(disp, 2)) {
        cc.ldrh(dstW, a64::ptr(base, static_cast<int32_t>(disp)));
    } else if (FitsUnscaledSigned(disp)) {
        cc.ldurh(dstW, a64::ptr(base, static_cast<int32_t>(disp)));
    } else {
        a64::Gp ea = MaterializeAddr(cc, base, disp);
        cc.ldrh(dstW, a64::ptr(ea));
    }
}

void Store16(asmjit::a64::Compiler& cc, const asmjit::a64::Gp& base, int64_t disp, const asmjit::a64::Gp& srcW) {
    using namespace asmjit;
    if (FitsScaledUnsigned(disp, 2)) {
        cc.strh(srcW, a64::ptr(base, static_cast<int32_t>(disp)));
    } else if (FitsUnscaledSigned(disp)) {
        cc.sturh(srcW, a64::ptr(base, static_cast<int32_t>(disp)));
    } else {
        a64::Gp ea = MaterializeAddr(cc, base, disp);
        cc.strh(srcW, a64::ptr(ea));
    }
}

void Load32(asmjit::a64::Compiler& cc, const asmjit::a64::Gp& base, int64_t disp, const asmjit::a64::Gp& dstW) {
    using namespace asmjit;
    if (FitsScaledUnsigned(disp, 4)) {
        cc.ldr(dstW, a64::ptr(base, static_cast<int32_t>(disp)));
    } else if (FitsUnscaledSigned(disp)) {
        cc.ldur(dstW, a64::ptr(base, static_cast<int32_t>(disp)));
    } else {
        a64::Gp ea = MaterializeAddr(cc, base, disp);
        cc.ldr(dstW, a64::ptr(ea));
    }
}

void Store32(asmjit::a64::Compiler& cc, const asmjit::a64::Gp& base, int64_t disp, const asmjit::a64::Gp& srcW) {
    using namespace asmjit;
    if (FitsScaledUnsigned(disp, 4)) {
        cc.str(srcW, a64::ptr(base, static_cast<int32_t>(disp)));
    } else if (FitsUnscaledSigned(disp)) {
        cc.stur(srcW, a64::ptr(base, static_cast<int32_t>(disp)));
    } else {
        a64::Gp ea = MaterializeAddr(cc, base, disp);
        cc.str(srcW, a64::ptr(ea));
    }
}

void StoreZero32(asmjit::a64::Compiler& cc, const asmjit::a64::Gp& base, int64_t disp) {
    Store32(cc, base, disp, asmjit::a64::wzr);
}

void Load64(asmjit::a64::Compiler& cc, const asmjit::a64::Gp& base, int64_t disp, const asmjit::a64::Gp& dstX) {
    using namespace asmjit;
    if (FitsScaledUnsigned(disp, 8)) {
        cc.ldr(dstX, a64::ptr(base, static_cast<int32_t>(disp)));
    } else if (FitsUnscaledSigned(disp)) {
        cc.ldur(dstX, a64::ptr(base, static_cast<int32_t>(disp)));
    } else {
        a64::Gp ea = MaterializeAddr(cc, base, disp);
        cc.ldr(dstX, a64::ptr(ea));
    }
}

void Store64(asmjit::a64::Compiler& cc, const asmjit::a64::Gp& base, int64_t disp, const asmjit::a64::Gp& srcX) {
    using namespace asmjit;
    if (FitsScaledUnsigned(disp, 8)) {
        cc.str(srcX, a64::ptr(base, static_cast<int32_t>(disp)));
    } else if (FitsUnscaledSigned(disp)) {
        cc.stur(srcX, a64::ptr(base, static_cast<int32_t>(disp)));
    } else {
        a64::Gp ea = MaterializeAddr(cc, base, disp);
        cc.str(srcX, a64::ptr(ea));
    }
}

void StoreZero64(asmjit::a64::Compiler& cc, const asmjit::a64::Gp& base, int64_t disp) {
    Store64(cc, base, disp, asmjit::a64::xzr);
}

void StoreImmPtr(asmjit::a64::Compiler& cc, const asmjit::a64::Gp& base, int64_t disp, const void* ptr) {
    if (!ptr) {
        StoreZero64(cc, base, disp);
        return;
    }
    asmjit::a64::Gp tmp = cc.new_gp64("immPtr");
    MovImmPtr(cc, tmp, ptr);
    Store64(cc, base, disp, tmp);
}

void LoadFloat(asmjit::a64::Compiler& cc, const asmjit::a64::Gp& base, int64_t disp, const asmjit::a64::Vec& dstS) {
    using namespace asmjit;
    if (FitsScaledUnsigned(disp, 4)) {
        cc.ldr(dstS, a64::ptr(base, static_cast<int32_t>(disp)));
    } else if (FitsUnscaledSigned(disp)) {
        cc.ldur(dstS, a64::ptr(base, static_cast<int32_t>(disp)));
    } else {
        a64::Gp ea = MaterializeAddr(cc, base, disp);
        cc.ldr(dstS, a64::ptr(ea));
    }
}

void StoreFloat(asmjit::a64::Compiler& cc, const asmjit::a64::Gp& base, int64_t disp, const asmjit::a64::Vec& srcS) {
    using namespace asmjit;
    if (FitsScaledUnsigned(disp, 4)) {
        cc.str(srcS, a64::ptr(base, static_cast<int32_t>(disp)));
    } else if (FitsUnscaledSigned(disp)) {
        cc.stur(srcS, a64::ptr(base, static_cast<int32_t>(disp)));
    } else {
        a64::Gp ea = MaterializeAddr(cc, base, disp);
        cc.str(srcS, a64::ptr(ea));
    }
}

void LoadDouble(asmjit::a64::Compiler& cc, const asmjit::a64::Gp& base, int64_t disp, const asmjit::a64::Vec& dstD) {
    using namespace asmjit;
    if (FitsScaledUnsigned(disp, 8)) {
        cc.ldr(dstD, a64::ptr(base, static_cast<int32_t>(disp)));
    } else if (FitsUnscaledSigned(disp)) {
        cc.ldur(dstD, a64::ptr(base, static_cast<int32_t>(disp)));
    } else {
        a64::Gp ea = MaterializeAddr(cc, base, disp);
        cc.ldr(dstD, a64::ptr(ea));
    }
}

void StoreDouble(asmjit::a64::Compiler& cc, const asmjit::a64::Gp& base, int64_t disp, const asmjit::a64::Vec& srcD) {
    using namespace asmjit;
    if (FitsScaledUnsigned(disp, 8)) {
        cc.str(srcD, a64::ptr(base, static_cast<int32_t>(disp)));
    } else if (FitsUnscaledSigned(disp)) {
        cc.stur(srcD, a64::ptr(base, static_cast<int32_t>(disp)));
    } else {
        a64::Gp ea = MaterializeAddr(cc, base, disp);
        cc.str(srcD, a64::ptr(ea));
    }
}

void LoadVec128(asmjit::a64::Compiler& cc, const asmjit::a64::Gp& base, int64_t disp, const asmjit::a64::Vec& dstQ) {
    using namespace asmjit;
    if (FitsScaledUnsigned(disp, 16)) {
        cc.ldr(dstQ, a64::ptr(base, static_cast<int32_t>(disp)));
    } else if (FitsUnscaledSigned(disp)) {
        cc.ldur(dstQ, a64::ptr(base, static_cast<int32_t>(disp)));
    } else {
        a64::Gp ea = MaterializeAddr(cc, base, disp);
        cc.ldr(dstQ, a64::ptr(ea));
    }
}

void StoreVec128(asmjit::a64::Compiler& cc, const asmjit::a64::Gp& base, int64_t disp, const asmjit::a64::Vec& srcQ) {
    using namespace asmjit;
    if (FitsScaledUnsigned(disp, 16)) {
        cc.str(srcQ, a64::ptr(base, static_cast<int32_t>(disp)));
    } else if (FitsUnscaledSigned(disp)) {
        cc.stur(srcQ, a64::ptr(base, static_cast<int32_t>(disp)));
    } else {
        a64::Gp ea = MaterializeAddr(cc, base, disp);
        cc.str(srcQ, a64::ptr(ea));
    }
}

} // namespace asjit::codegen::a64be
