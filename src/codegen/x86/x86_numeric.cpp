#include "codegen/x86/x86_emit_context.h"
#include "codegen/x86/x86_local_cache.h"

#include <as_texts.h>

#include <cmath>
#include <cstdint>
#include <cstring>

namespace asjit::codegen::x86be {

namespace {

[[maybe_unused]] void DivI64Helper(asDWORD aLo, asDWORD aHi, asDWORD bLo, asDWORD bHi, asDWORD* out) noexcept {
    const int64_t a = static_cast<int64_t>(asQWORD(aLo) | (asQWORD(aHi) << 32));
    const int64_t b = static_cast<int64_t>(asQWORD(bLo) | (asQWORD(bHi) << 32));
    const auto r = static_cast<asQWORD>(a / b);
    out[0] = static_cast<asDWORD>(r);
    out[1] = static_cast<asDWORD>(r >> 32);
}

[[maybe_unused]] void ModI64Helper(asDWORD aLo, asDWORD aHi, asDWORD bLo, asDWORD bHi, asDWORD* out) noexcept {
    const int64_t a = static_cast<int64_t>(asQWORD(aLo) | (asQWORD(aHi) << 32));
    const int64_t b = static_cast<int64_t>(asQWORD(bLo) | (asQWORD(bHi) << 32));
    const auto r = static_cast<asQWORD>(a % b);
    out[0] = static_cast<asDWORD>(r);
    out[1] = static_cast<asDWORD>(r >> 32);
}

[[maybe_unused]] void DivU64Helper(asDWORD aLo, asDWORD aHi, asDWORD bLo, asDWORD bHi, asDWORD* out) noexcept {
    const asQWORD a = asQWORD(aLo) | (asQWORD(aHi) << 32);
    const asQWORD b = asQWORD(bLo) | (asQWORD(bHi) << 32);
    const asQWORD r = a / b;
    out[0] = static_cast<asDWORD>(r);
    out[1] = static_cast<asDWORD>(r >> 32);
}

[[maybe_unused]] void ModU64Helper(asDWORD aLo, asDWORD aHi, asDWORD bLo, asDWORD bHi, asDWORD* out) noexcept {
    const asQWORD a = asQWORD(aLo) | (asQWORD(aHi) << 32);
    const asQWORD b = asQWORD(bLo) | (asQWORD(bHi) << 32);
    const asQWORD r = a % b;
    out[0] = static_cast<asDWORD>(r);
    out[1] = static_cast<asDWORD>(r >> 32);
}

asDWORD ModFloatBits(asDWORD aBits, asDWORD bBits) noexcept {
    float a = 0.0f;
    float b = 0.0f;
    std::memcpy(&a, &aBits, sizeof(a));
    std::memcpy(&b, &bBits, sizeof(b));
    const float r = std::fmod(a, b);
    asDWORD out = 0;
    std::memcpy(&out, &r, sizeof(out));
    return out;
}

bool EmitFusedBranchAfterCmp(X86EmitContext& ctx, size_t cmpIndex, bool isUnsigned) {
    using namespace asmjit;
    auto& cc = ctx.cc;
    const auto& fusion = ctx.fa.peephole.cmpFusions[cmpIndex];
    const size_t branchIndex = cmpIndex + fusion.branchDelta;
    asEBCInstr branchOp = ctx.fa.decoded.instructions[branchIndex].op;

    if (fusion.invert) {
        switch (branchOp) {
        case asBC_JZ:     branchOp = asBC_JNZ; break;
        case asBC_JNZ:    branchOp = asBC_JZ; break;
        case asBC_JLowZ:  branchOp = asBC_JLowNZ; break;
        case asBC_JLowNZ: branchOp = asBC_JLowZ; break;
        default: break;
        }
    }

    const int32_t targetIdx = ctx.fa.decoded.BranchTargetIndex(branchIndex);
    if (targetIdx < 0) return false;
    const Label& dst = ctx.labels[static_cast<size_t>(targetIdx)];

    switch (branchOp) {
    case asBC_JZ:
    case asBC_JLowZ:  cc.jz(dst); break;
    case asBC_JNZ:
    case asBC_JLowNZ: cc.jnz(dst); break;
    case asBC_JS:     isUnsigned ? cc.jb(dst)  : cc.jl(dst); break;
    case asBC_JNS:    isUnsigned ? cc.jae(dst) : cc.jge(dst); break;
    case asBC_JP:     isUnsigned ? cc.ja(dst)  : cc.jg(dst); break;
    case asBC_JNP:    isUnsigned ? cc.jbe(dst) : cc.jle(dst); break;
    default:          return false;
    }

    if (fusion.fallValue != 2) {
        cc.mov(x86::dword_ptr(ctx.regs, bc::kRegValueRegister), Imm(fusion.fallValue));
    }
    return true;
}

// Assumes ucomiss/ucomisd(right, left) (swapped operands!) was just emitted.
// AS semantics: equal -> 0, left < right -> -1, left > right or NaN -> +1.
bool EmitFusedBranchAfterFloatCmp(X86EmitContext& ctx, size_t cmpIndex) {
    using namespace asmjit;
    auto& cc = ctx.cc;
    const auto& fusion = ctx.fa.peephole.cmpFusions[cmpIndex];
    const size_t branchIndex = cmpIndex + fusion.branchDelta;
    asEBCInstr branchOp = ctx.fa.decoded.instructions[branchIndex].op;

    if (fusion.invert) {
        switch (branchOp) {
        case asBC_JZ:     branchOp = asBC_JNZ; break;
        case asBC_JNZ:    branchOp = asBC_JZ; break;
        case asBC_JLowZ:  branchOp = asBC_JLowNZ; break;
        case asBC_JLowNZ: branchOp = asBC_JLowZ; break;
        default: break;
        }
    }

    const int32_t targetIdx = ctx.fa.decoded.BranchTargetIndex(branchIndex);
    if (targetIdx < 0) return false;
    const Label& dst = ctx.labels[static_cast<size_t>(targetIdx)];

    switch (branchOp) {
    case asBC_JZ:
    case asBC_JLowZ: {
        Label notEq = cc.new_label();
        cc.jp(notEq);
        cc.je(dst);
        cc.bind(notEq);
        break;
    }
    case asBC_JNZ:
    case asBC_JLowNZ:
        cc.jp(dst);
        cc.jne(dst);
        break;
    case asBC_JS:  cc.ja(dst); break;  // ordered left < right  (right > left)
    case asBC_JNS: cc.jbe(dst); break; // left >= right or NaN
    case asBC_JP:  cc.jb(dst); break;  // left > right or NaN
    case asBC_JNP: cc.jae(dst); break; // ordered left <= right
    default:       return false;
    }

    if (fusion.fallValue != 2) {
        cc.mov(x86::dword_ptr(ctx.regs, bc::kRegValueRegister), Imm(fusion.fallValue));
    }
    return true;
}

} // namespace

EmitStatus EmitNumeric(X86EmitContext& ctx,
                       size_t index,
                       const bc::Instruction& inst,
                       const asDWORD* ip) {
    using namespace asmjit;
    auto& cc = ctx.cc;
    const auto& lc = ctx.locals;

    switch (inst.op) {
    // ---- 32-bit Integer Arithmetic & Bitwise ----
    case asBC_ADDi:
    case asBC_SUBi:
    case asBC_MULi:
    case asBC_BAND:
    case asBC_BOR:
    case asBC_BXOR:
    case asBC_BSLL:
    case asBC_BSRL:
    case asBC_BSRA: {
        const int32_t dstOff = asBC_SWORDARG0(ip);
        const int32_t lhsOff = asBC_SWORDARG1(ip);
        const int32_t rhsOff = asBC_SWORDARG2(ip);
        const auto* dstR = (dstOff == lhsOff) ? lc.TryGp32(dstOff) : nullptr;
        const auto* rhsR = lc.TryGp32(rhsOff);
        if (dstR && rhsR && inst.op != asBC_BSLL && inst.op != asBC_BSRL && inst.op != asBC_BSRA) {
            switch (inst.op) {
            case asBC_ADDi: cc.add(*dstR, *rhsR); break;
            case asBC_SUBi: cc.sub(*dstR, *rhsR); break;
            case asBC_MULi: cc.imul(*dstR, *rhsR); break;
            case asBC_BAND: cc.and_(*dstR, *rhsR); break;
            case asBC_BOR:  cc.or_(*dstR, *rhsR); break;
            case asBC_BXOR: cc.xor_(*dstR, *rhsR); break;
            default: break;
            }
            return EmitStatus::Success;
        }
        x86::Gp x = cc.new_gp32("x");
        x86::Gp y = cc.new_gp32("y");
        lc.Load32(lhsOff, x);
        lc.Load32(rhsOff, y);
        switch (inst.op) {
        case asBC_ADDi: cc.add(x, y); break;
        case asBC_SUBi: cc.sub(x, y); break;
        case asBC_MULi: cc.imul(x, y); break;
        case asBC_BAND: cc.and_(x, y); break;
        case asBC_BOR:  cc.or_(x, y); break;
        case asBC_BXOR: cc.xor_(x, y); break;
        case asBC_BSLL: cc.shl(x, y); break;
        case asBC_BSRL: cc.shr(x, y); break;
        case asBC_BSRA: cc.sar(x, y); break;
        default: break;
        }
        lc.Store32(dstOff, x);
        return EmitStatus::Success;
    }

    case asBC_ADDIi:
    case asBC_SUBIi:
    case asBC_MULIi: {
        const int32_t dstOff = asBC_SWORDARG0(ip);
        const int32_t srcOff = asBC_SWORDARG1(ip);
        const int32_t imm = asBC_INTARG(ip + 1);
        if (dstOff == srcOff) {
            if (const auto* r = lc.TryGp32(dstOff)) {
                if (inst.op == asBC_ADDIi)      cc.add(*r, imm);
                else if (inst.op == asBC_SUBIi) cc.sub(*r, imm);
                else                            cc.imul(*r, *r, imm);
                return EmitStatus::Success;
            }
        }
        x86::Gp x = cc.new_gp32("x");
        lc.Load32(srcOff, x);
        if (inst.op == asBC_ADDIi)      cc.add(x, imm);
        else if (inst.op == asBC_SUBIi) cc.sub(x, imm);
        else                            cc.imul(x, x, imm);
        lc.Store32(dstOff, x);
        return EmitStatus::Success;
    }

    case asBC_NEGi:
    case asBC_BNOT:
    case asBC_IncVi:
    case asBC_DecVi: {
        const int32_t off = asBC_SWORDARG0(ip);
        if (const auto* r = lc.TryGp32(off)) {
            if (inst.op == asBC_NEGi)       cc.neg(*r);
            else if (inst.op == asBC_BNOT)  cc.not_(*r);
            else if (inst.op == asBC_IncVi) cc.inc(*r);
            else                            cc.dec(*r);
            return EmitStatus::Success;
        }
        x86::Gp v = cc.new_gp32("v");
        lc.Load32(off, v);
        if (inst.op == asBC_NEGi)       cc.neg(v);
        else if (inst.op == asBC_BNOT)  cc.not_(v);
        else if (inst.op == asBC_IncVi) cc.inc(v);
        else                            cc.dec(v);
        lc.Store32(off, v);
        return EmitStatus::Success;
    }

    case asBC_NOT: {
        const int32_t off = asBC_SWORDARG0(ip);
        x86::Gp v = cc.new_gp32("v");
        lc.Load32(off, v);
        cc.test(v.r8(), v.r8());
        cc.set(x86::CondCode::kEqual, v.r8());
        cc.movzx(v, v.r8());
        lc.Store32(off, v);
        return EmitStatus::Success;
    }

    case asBC_DIVi:
    case asBC_MODi: {
        x86::Gp dividend = cc.new_gp32("dividend");
        x86::Gp divisor = cc.new_gp32("divisor");
        x86::Gp hi = cc.new_gp32("hi");
        Label divZero = cc.new_label();
        Label doDiv = cc.new_label();
        Label done = cc.new_label();

        lc.Load32(asBC_SWORDARG1(ip), dividend);
        lc.Load32(asBC_SWORDARG2(ip), divisor);
        cc.test(divisor, divisor);
        cc.jz(divZero);
        cc.cmp(divisor, -1);
        cc.jne(doDiv);
        cc.cmp(dividend, Imm(INT32_MIN));
        cc.jne(doDiv);
        if (!ctx.EmitInternalException(index, ip, TXT_DIVIDE_OVERFLOW)) return EmitStatus::Error;
        cc.bind(doDiv);
        cc.mov(hi, dividend);
        cc.sar(hi, 31);
        cc.idiv(hi, dividend, divisor);
        lc.Store32(asBC_SWORDARG0(ip), inst.op == asBC_DIVi ? dividend : hi);
        cc.jmp(done);
        cc.bind(divZero);
        if (!ctx.EmitInternalException(index, ip, TXT_DIVIDE_BY_ZERO)) return EmitStatus::Error;
        cc.bind(done);
        return EmitStatus::Success;
    }

    case asBC_DIVu:
    case asBC_MODu: {
        x86::Gp dividend = cc.new_gp32("dividend");
        x86::Gp divisor = cc.new_gp32("divisor");
        x86::Gp hi = cc.new_gp32("hi");
        Label doDiv = cc.new_label();
        lc.Load32(asBC_SWORDARG1(ip), dividend);
        lc.Load32(asBC_SWORDARG2(ip), divisor);
        cc.test(divisor, divisor);
        cc.jnz(doDiv);
        if (!ctx.EmitInternalException(index, ip, TXT_DIVIDE_BY_ZERO)) return EmitStatus::Error;
        cc.bind(doDiv);
        cc.xor_(hi, hi);
        cc.div(hi, dividend, divisor);
        lc.Store32(asBC_SWORDARG0(ip), inst.op == asBC_DIVu ? dividend : hi);
        return EmitStatus::Success;
    }

    // ---- 64-bit Integer Arithmetic & Bitwise ----
    case asBC_ADDi64:
    case asBC_SUBi64:
    case asBC_BAND64:
    case asBC_BOR64:
    case asBC_BXOR64: {
        if constexpr (kIs64) {
            x86::Gp a = cc.new_gp64("a64");
            x86::Gp b = cc.new_gp64("b64");
            lc.Load64Gp(asBC_SWORDARG1(ip), a);
            lc.Load64Gp(asBC_SWORDARG2(ip), b);
            switch (inst.op) {
            case asBC_ADDi64: cc.add(a, b); break;
            case asBC_SUBi64: cc.sub(a, b); break;
            case asBC_BAND64: cc.and_(a, b); break;
            case asBC_BOR64:  cc.or_(a, b); break;
            case asBC_BXOR64: cc.xor_(a, b); break;
            default: break;
            }
            lc.Store64Gp(asBC_SWORDARG0(ip), a);
        } else {
            x86::Gp aLo = cc.new_gp32("aLo"), aHi = cc.new_gp32("aHi");
            x86::Gp bLo = cc.new_gp32("bLo"), bHi = cc.new_gp32("bHi");
            lc.Load64Split(asBC_SWORDARG1(ip), aLo, aHi);
            lc.Load64Split(asBC_SWORDARG2(ip), bLo, bHi);
            switch (inst.op) {
            case asBC_ADDi64: cc.add(aLo, bLo); cc.adc(aHi, bHi); break;
            case asBC_SUBi64: cc.sub(aLo, bLo); cc.sbb(aHi, bHi); break;
            case asBC_BAND64: cc.and_(aLo, bLo); cc.and_(aHi, bHi); break;
            case asBC_BOR64:  cc.or_(aLo, bLo); cc.or_(aHi, bHi); break;
            case asBC_BXOR64: cc.xor_(aLo, bLo); cc.xor_(aHi, bHi); break;
            default: break;
            }
            lc.Store64Split(asBC_SWORDARG0(ip), aLo, aHi);
        }
        return EmitStatus::Success;
    }

    case asBC_MULi64: {
        if constexpr (kIs64) {
            x86::Gp a = cc.new_gp64("a64");
            x86::Gp b = cc.new_gp64("b64");
            lc.Load64Gp(asBC_SWORDARG1(ip), a);
            lc.Load64Gp(asBC_SWORDARG2(ip), b);
            cc.imul(a, b);
            lc.Store64Gp(asBC_SWORDARG0(ip), a);
        } else {
            x86::Gp aLo = cc.new_gp32("aLo"), aHi = cc.new_gp32("aHi");
            x86::Gp bLo = cc.new_gp32("bLo"), bHi = cc.new_gp32("bHi");
            x86::Gp lo = cc.new_gp32("lo"), hi = cc.new_gp32("hi"), t = cc.new_gp32("t");
            lc.Load64Split(asBC_SWORDARG1(ip), aLo, aHi);
            lc.Load64Split(asBC_SWORDARG2(ip), bLo, bHi);
            cc.mov(lo, aLo);
            cc.mul(hi, lo, bLo);
            cc.mov(t, aHi);
            cc.imul(t, bLo);
            cc.add(hi, t);
            cc.mov(t, bHi);
            cc.imul(t, aLo);
            cc.add(hi, t);
            lc.Store64Split(asBC_SWORDARG0(ip), lo, hi);
        }
        return EmitStatus::Success;
    }

    case asBC_NEGi64:
    case asBC_BNOT64: {
        const int32_t off = asBC_SWORDARG0(ip);
        if constexpr (kIs64) {
            x86::Gp v = cc.new_gp64("v64");
            lc.Load64Gp(off, v);
            if (inst.op == asBC_NEGi64) cc.neg(v);
            else                        cc.not_(v);
            lc.Store64Gp(off, v);
        } else {
            x86::Gp lo = cc.new_gp32("lo"), hi = cc.new_gp32("hi");
            lc.Load64Split(off, lo, hi);
            if (inst.op == asBC_NEGi64) {
                cc.neg(lo);
                cc.adc(hi, 0);
                cc.neg(hi);
            } else {
                cc.not_(lo);
                cc.not_(hi);
            }
            lc.Store64Split(off, lo, hi);
        }
        return EmitStatus::Success;
    }

    case asBC_DIVi64:
    case asBC_MODi64: {
        if constexpr (kIs64) {
            x86::Gp a = cc.new_gp64("a64");
            x86::Gp b = cc.new_gp64("b64");
            x86::Gp hi = cc.new_gp64("hi64");
            x86::Gp min64 = cc.new_gp64("min64");
            Label divZero = cc.new_label();
            Label doDiv = cc.new_label();
            Label done = cc.new_label();
            lc.Load64Gp(asBC_SWORDARG1(ip), a);
            lc.Load64Gp(asBC_SWORDARG2(ip), b);
            cc.test(b, b);
            cc.jz(divZero);
            cc.cmp(b, -1);
            cc.jne(doDiv);
            cc.mov(min64, Imm(INT64_MIN));
            cc.cmp(a, min64);
            cc.jne(doDiv);
            if (!ctx.EmitInternalException(index, ip, TXT_DIVIDE_OVERFLOW)) return EmitStatus::Error;
            cc.bind(doDiv);
            cc.mov(hi, a);
            cc.sar(hi, 63);
            cc.idiv(hi, a, b);
            lc.Store64Gp(asBC_SWORDARG0(ip), inst.op == asBC_DIVi64 ? a : hi);
            cc.jmp(done);
            cc.bind(divZero);
            if (!ctx.EmitInternalException(index, ip, TXT_DIVIDE_BY_ZERO)) return EmitStatus::Error;
            cc.bind(done);
        } else {
            x86::Gp aLo = cc.new_gp32("aLo"), aHi = cc.new_gp32("aHi");
            x86::Gp bLo = cc.new_gp32("bLo"), bHi = cc.new_gp32("bHi");
            x86::Gp tmp = cc.new_gp32("tmp"), outPtr = cc.new_gp32("outPtr");
            x86::Mem outMem = cc.new_stack(8, 4);
            Label divZero = cc.new_label(), divOvf = cc.new_label(), doDiv = cc.new_label(), done = cc.new_label();
            lc.Load64Split(asBC_SWORDARG1(ip), aLo, aHi);
            lc.Load64Split(asBC_SWORDARG2(ip), bLo, bHi);
            cc.mov(tmp, bLo);
            cc.or_(tmp, bHi);
            cc.jz(divZero);
            cc.cmp(bLo, -1);
            cc.jne(doDiv);
            cc.cmp(bHi, -1);
            cc.jne(doDiv);
            cc.test(aLo, aLo);
            cc.jnz(doDiv);
            cc.cmp(aHi, Imm(INT32_MIN));
            cc.je(divOvf);
            cc.bind(doDiv);
            cc.lea(outPtr, outMem);
            InvokeNode* inv = nullptr;
            const auto target = (inst.op == asBC_DIVi64) ? &DivI64Helper : &ModI64Helper;
            if (ctx.InvokeNoFlush(Out(inv), Imm(reinterpret_cast<intptr_t>(target)),
                                  FuncSignature::build<void, asDWORD, asDWORD, asDWORD, asDWORD, asDWORD*>()) != Error::kOk) {
                return EmitStatus::Error;
            }
            inv->set_arg(0, aLo);
            inv->set_arg(1, aHi);
            inv->set_arg(2, bLo);
            inv->set_arg(3, bHi);
            inv->set_arg(4, outPtr);
            x86::Gp rLo = cc.new_gp32("rLo"), rHi = cc.new_gp32("rHi");
            cc.mov(rLo, x86::dword_ptr(outPtr));
            cc.mov(rHi, x86::dword_ptr(outPtr, 4));
            lc.Store64Split(asBC_SWORDARG0(ip), rLo, rHi);
            cc.jmp(done);
            cc.bind(divZero);
            if (!ctx.EmitInternalException(index, ip, TXT_DIVIDE_BY_ZERO)) return EmitStatus::Error;
            cc.bind(divOvf);
            if (!ctx.EmitInternalException(index, ip, TXT_DIVIDE_OVERFLOW)) return EmitStatus::Error;
            cc.bind(done);
        }
        return EmitStatus::Success;
    }

    case asBC_DIVu64:
    case asBC_MODu64: {
        if constexpr (kIs64) {
            x86::Gp a = cc.new_gp64("a64");
            x86::Gp b = cc.new_gp64("b64");
            x86::Gp hi = cc.new_gp64("hi64");
            Label doDiv = cc.new_label();
            lc.Load64Gp(asBC_SWORDARG1(ip), a);
            lc.Load64Gp(asBC_SWORDARG2(ip), b);
            cc.test(b, b);
            cc.jnz(doDiv);
            if (!ctx.EmitInternalException(index, ip, TXT_DIVIDE_BY_ZERO)) return EmitStatus::Error;
            cc.bind(doDiv);
            cc.xor_(hi.r32(), hi.r32());
            cc.div(hi, a, b);
            lc.Store64Gp(asBC_SWORDARG0(ip), inst.op == asBC_DIVu64 ? a : hi);
        } else {
            x86::Gp aLo = cc.new_gp32("aLo"), aHi = cc.new_gp32("aHi");
            x86::Gp bLo = cc.new_gp32("bLo"), bHi = cc.new_gp32("bHi");
            x86::Gp tmp = cc.new_gp32("tmp"), outPtr = cc.new_gp32("outPtr");
            x86::Mem outMem = cc.new_stack(8, 4);
            Label divZero = cc.new_label(), done = cc.new_label();
            lc.Load64Split(asBC_SWORDARG1(ip), aLo, aHi);
            lc.Load64Split(asBC_SWORDARG2(ip), bLo, bHi);
            cc.mov(tmp, bLo);
            cc.or_(tmp, bHi);
            cc.jz(divZero);
            cc.lea(outPtr, outMem);
            InvokeNode* inv = nullptr;
            const auto target = (inst.op == asBC_DIVu64) ? &DivU64Helper : &ModU64Helper;
            if (ctx.InvokeNoFlush(Out(inv), Imm(reinterpret_cast<intptr_t>(target)),
                                  FuncSignature::build<void, asDWORD, asDWORD, asDWORD, asDWORD, asDWORD*>()) != Error::kOk) {
                return EmitStatus::Error;
            }
            inv->set_arg(0, aLo);
            inv->set_arg(1, aHi);
            inv->set_arg(2, bLo);
            inv->set_arg(3, bHi);
            inv->set_arg(4, outPtr);
            x86::Gp rLo = cc.new_gp32("rLo"), rHi = cc.new_gp32("rHi");
            cc.mov(rLo, x86::dword_ptr(outPtr));
            cc.mov(rHi, x86::dword_ptr(outPtr, 4));
            lc.Store64Split(asBC_SWORDARG0(ip), rLo, rHi);
            cc.jmp(done);
            cc.bind(divZero);
            if (!ctx.EmitInternalException(index, ip, TXT_DIVIDE_BY_ZERO)) return EmitStatus::Error;
            cc.bind(done);
        }
        return EmitStatus::Success;
    }

    case asBC_BSLL64:
    case asBC_BSRL64:
    case asBC_BSRA64: {
        if constexpr (kIs64) {
            x86::Gp val = cc.new_gp64("val64");
            x86::Gp cnt = cc.new_gp32("cnt");
            lc.Load64Gp(asBC_SWORDARG1(ip), val);
            lc.Load32(asBC_SWORDARG2(ip), cnt);
            if (inst.op == asBC_BSLL64)      cc.shl(val, cnt);
            else if (inst.op == asBC_BSRL64) cc.shr(val, cnt);
            else                             cc.sar(val, cnt);
            lc.Store64Gp(asBC_SWORDARG0(ip), val);
        } else {
            x86::Gp lo = cc.new_gp32("lo"), hi = cc.new_gp32("hi"), cnt = cc.new_gp32("cnt");
            Label big = cc.new_label(), done = cc.new_label();
            lc.Load64Split(asBC_SWORDARG1(ip), lo, hi);
            lc.Load32(asBC_SWORDARG2(ip), cnt);
            cc.test(cnt, 32);
            cc.jnz(big);
            if (inst.op == asBC_BSLL64) {
                cc.shld(hi, lo, cnt);
                cc.shl(lo, cnt);
            } else {
                cc.shrd(lo, hi, cnt);
                if (inst.op == asBC_BSRL64) cc.shr(hi, cnt);
                else                        cc.sar(hi, cnt);
            }
            cc.jmp(done);
            cc.bind(big);
            if (inst.op == asBC_BSLL64) {
                cc.mov(hi, lo);
                cc.shl(hi, cnt);
                cc.xor_(lo, lo);
            } else if (inst.op == asBC_BSRL64) {
                cc.mov(lo, hi);
                cc.shr(lo, cnt);
                cc.xor_(hi, hi);
            } else {
                cc.mov(lo, hi);
                cc.sar(lo, cnt);
                cc.sar(hi, 31);
            }
            cc.bind(done);
            lc.Store64Split(asBC_SWORDARG0(ip), lo, hi);
        }
        return EmitStatus::Success;
    }

    // ---- Integer Conversions ----
    case asBC_i64TOi: {
        x86::Gp v = cc.new_gp32("v");
        if constexpr (kIs64) {
            x86::Gp src = cc.new_gp64("src64");
            lc.Load64Gp(asBC_SWORDARG1(ip), src);
            cc.mov(v, src.r32());
        } else {
            lc.Load32(asBC_SWORDARG1(ip), v);
        }
        lc.Store32(asBC_SWORDARG0(ip), v);
        return EmitStatus::Success;
    }
    case asBC_uTOi64: {
        if constexpr (kIs64) {
            x86::Gp src = cc.new_gp32("u32");
            lc.Load32(asBC_SWORDARG1(ip), src);
            // Writing to r32 zero-extends into r64
            lc.Store64Gp(asBC_SWORDARG0(ip), src.r64());
        } else {
            x86::Gp lo = cc.new_gp32("lo"), hi = cc.new_gp32("hi");
            lc.Load32(asBC_SWORDARG1(ip), lo);
            cc.xor_(hi, hi);
            lc.Store64Split(asBC_SWORDARG0(ip), lo, hi);
        }
        return EmitStatus::Success;
    }
    case asBC_iTOi64: {
        if constexpr (kIs64) {
            x86::Gp src = cc.new_gp32("i32");
            x86::Gp dst = cc.new_gp64("i64");
            lc.Load32(asBC_SWORDARG1(ip), src);
            cc.movsxd(dst, src);
            lc.Store64Gp(asBC_SWORDARG0(ip), dst);
        } else {
            x86::Gp lo = cc.new_gp32("lo"), hi = cc.new_gp32("hi");
            lc.Load32(asBC_SWORDARG1(ip), lo);
            cc.mov(hi, lo);
            cc.sar(hi, 31);
            lc.Store64Split(asBC_SWORDARG0(ip), lo, hi);
        }
        return EmitStatus::Success;
    }

    // ---- Float / Double Arithmetic ----
    case asBC_ADDf:
    case asBC_SUBf:
    case asBC_MULf: {
        x86::Vec a = cc.new_xmm_ss("fa");
        x86::Vec b = cc.new_xmm_ss("fb");
        lc.LoadFloat(asBC_SWORDARG1(ip), a);
        lc.LoadFloat(asBC_SWORDARG2(ip), b);
        if (ctx.UseAvx()) {
            if (inst.op == asBC_ADDf)      cc.vaddss(a, a, b);
            else if (inst.op == asBC_SUBf) cc.vsubss(a, a, b);
            else                           cc.vmulss(a, a, b);
        } else {
            if (inst.op == asBC_ADDf)      cc.addss(a, b);
            else if (inst.op == asBC_SUBf) cc.subss(a, b);
            else                           cc.mulss(a, b);
        }
        lc.StoreFloat(asBC_SWORDARG0(ip), a);
        return EmitStatus::Success;
    }

    case asBC_ADDIf:
    case asBC_SUBIf:
    case asBC_MULIf: {
        const int32_t dstOff = asBC_SWORDARG0(ip);
        const int32_t srcOff = asBC_SWORDARG1(ip);
        const x86::Mem imm = cc.new_uint32_const(ConstPoolScope::kLocal, asBC_DWORDARG(ip + 1));
        if (const auto* dstR = lc.TryFloat(dstOff)) {
            if (const auto* srcR = lc.TryFloat(srcOff)) {
                if (ctx.UseAvx()) {
                    if (inst.op == asBC_ADDIf)      cc.vaddss(*dstR, *srcR, imm);
                    else if (inst.op == asBC_SUBIf) cc.vsubss(*dstR, *srcR, imm);
                    else                            cc.vmulss(*dstR, *srcR, imm);
                    return EmitStatus::Success;
                } else if (dstOff == srcOff) {
                    if (inst.op == asBC_ADDIf)      cc.addss(*dstR, imm);
                    else if (inst.op == asBC_SUBIf) cc.subss(*dstR, imm);
                    else                            cc.mulss(*dstR, imm);
                    return EmitStatus::Success;
                }
            }
        }
        x86::Vec a = cc.new_xmm_ss("fa");
        lc.LoadFloat(srcOff, a);
        if (ctx.UseAvx()) {
            if (inst.op == asBC_ADDIf)      cc.vaddss(a, a, imm);
            else if (inst.op == asBC_SUBIf) cc.vsubss(a, a, imm);
            else                            cc.vmulss(a, a, imm);
        } else {
            if (inst.op == asBC_ADDIf)      cc.addss(a, imm);
            else if (inst.op == asBC_SUBIf) cc.subss(a, imm);
            else                            cc.mulss(a, imm);
        }
        lc.StoreFloat(dstOff, a);
        return EmitStatus::Success;
    }

    case asBC_DIVf: {
        x86::Gp bits = cc.new_gp32("divBits");
        Label divZero = cc.new_label(), done = cc.new_label();
        lc.Load32(asBC_SWORDARG2(ip), bits);
        cc.and_(bits, 0x7FFFFFFFu);
        cc.jz(divZero);
        {
            x86::Vec a = cc.new_xmm_ss("fa");
            x86::Vec b = cc.new_xmm_ss("fb");
            lc.LoadFloat(asBC_SWORDARG1(ip), a);
            lc.LoadFloat(asBC_SWORDARG2(ip), b);
            if (ctx.UseAvx()) cc.vdivss(a, a, b);
            else              cc.divss(a, b);
            lc.StoreFloat(asBC_SWORDARG0(ip), a);
        }
        cc.jmp(done);
        cc.bind(divZero);
        if (!ctx.EmitInternalException(index, ip, TXT_DIVIDE_BY_ZERO)) return EmitStatus::Error;
        cc.bind(done);
        return EmitStatus::Success;
    }

    case asBC_MODf: {
        x86::Gp bits = cc.new_gp32("divBits");
        Label divZero = cc.new_label(), done = cc.new_label();
        lc.Load32(asBC_SWORDARG2(ip), bits);
        cc.and_(bits, 0x7FFFFFFFu);
        cc.jz(divZero);
        {
            x86::Gp aBits = cc.new_gp32("aBits");
            x86::Gp bBits = cc.new_gp32("bBits");
            x86::Gp rBits = cc.new_gp32("rBits");
            lc.Load32(asBC_SWORDARG1(ip), aBits);
            lc.Load32(asBC_SWORDARG2(ip), bBits);
            InvokeNode* inv = nullptr;
            if (ctx.InvokeNoFlush(Out(inv), Imm(reinterpret_cast<intptr_t>(&ModFloatBits)),
                                  FuncSignature::build<asDWORD, asDWORD, asDWORD>()) != Error::kOk) {
                return EmitStatus::Error;
            }
            inv->set_arg(0, aBits);
            inv->set_arg(1, bBits);
            inv->set_ret(0, rBits);
            lc.Store32(asBC_SWORDARG0(ip), rBits);
        }
        cc.jmp(done);
        cc.bind(divZero);
        if (!ctx.EmitInternalException(index, ip, TXT_DIVIDE_BY_ZERO)) return EmitStatus::Error;
        cc.bind(done);
        return EmitStatus::Success;
    }

    case asBC_ADDd:
    case asBC_SUBd:
    case asBC_MULd: {
        x86::Vec a = cc.new_xmm_sd("da");
        x86::Vec b = cc.new_xmm_sd("db");
        lc.LoadDouble(asBC_SWORDARG1(ip), a);
        lc.LoadDouble(asBC_SWORDARG2(ip), b);
        if (ctx.UseAvx()) {
            if (inst.op == asBC_ADDd)      cc.vaddsd(a, a, b);
            else if (inst.op == asBC_SUBd) cc.vsubsd(a, a, b);
            else                           cc.vmulsd(a, a, b);
        } else {
            if (inst.op == asBC_ADDd)      cc.addsd(a, b);
            else if (inst.op == asBC_SUBd) cc.subsd(a, b);
            else                           cc.mulsd(a, b);
        }
        lc.StoreDouble(asBC_SWORDARG0(ip), a);
        return EmitStatus::Success;
    }

    case asBC_DIVd: {
        Label divZero = cc.new_label(), done = cc.new_label();
        if constexpr (kIs64) {
            x86::Gp bits = cc.new_gp64("dBits");
            x86::Gp mask = cc.new_gp64("dMask");
            lc.Load64Gp(asBC_SWORDARG2(ip), bits);
            cc.mov(mask, Imm(0x7FFFFFFFFFFFFFFFLL));
            cc.test(bits, mask);
            cc.jz(divZero);
        } else {
            x86::Gp lo = cc.new_gp32("dLo"), hi = cc.new_gp32("dHi");
            lc.Load64Split(asBC_SWORDARG2(ip), lo, hi);
            cc.and_(hi, 0x7FFFFFFFu);
            cc.or_(lo, hi);
            cc.jz(divZero);
        }
        {
            x86::Vec a = cc.new_xmm_sd("da");
            x86::Vec b = cc.new_xmm_sd("db");
            lc.LoadDouble(asBC_SWORDARG1(ip), a);
            lc.LoadDouble(asBC_SWORDARG2(ip), b);
            if (ctx.UseAvx()) cc.vdivsd(a, a, b);
            else              cc.divsd(a, b);
            lc.StoreDouble(asBC_SWORDARG0(ip), a);
        }
        cc.jmp(done);
        cc.bind(divZero);
        if (!ctx.EmitInternalException(index, ip, TXT_DIVIDE_BY_ZERO)) return EmitStatus::Error;
        cc.bind(done);
        return EmitStatus::Success;
    }

    case asBC_NEGf: {
        const int32_t off = asBC_SWORDARG0(ip);
        x86::Vec v = cc.new_xmm_ss("negf");
        const x86::Mem signMask = cc.new_uint32_const(ConstPoolScope::kLocal, 0x80000000u);
        lc.LoadFloat(off, v);
        if (ctx.UseAvx()) {
            x86::Vec m = cc.new_xmm_ss("negfm");
            cc.vmovss(m, signMask);
            cc.vxorps(v, v, m);
        } else {
            x86::Vec m = cc.new_xmm_ss("negfm");
            cc.movss(m, signMask);
            cc.xorps(v, m);
        }
        lc.StoreFloat(off, v);
        return EmitStatus::Success;
    }

    case asBC_NEGd: {
        const int32_t off = asBC_SWORDARG0(ip);
        x86::Vec v = cc.new_xmm_sd("negd");
        const x86::Mem signMask = cc.new_uint64_const(ConstPoolScope::kLocal, 0x8000000000000000ULL);
        lc.LoadDouble(off, v);
        if (ctx.UseAvx()) {
            x86::Vec m = cc.new_xmm_sd("negdm");
            cc.vmovsd(m, signMask);
            cc.vxorpd(v, v, m);
        } else {
            x86::Vec m = cc.new_xmm_sd("negdm");
            cc.movsd(m, signMask);
            cc.xorpd(v, m);
        }
        lc.StoreDouble(off, v);
        return EmitStatus::Success;
    }

    // ---- Float / Double Conversions ----
    case asBC_iTOf: {
        const int32_t off = asBC_SWORDARG0(ip);
        x86::Gp bits = cc.new_gp32("i");
        x86::Vec v = cc.new_xmm_ss("f");
        lc.Load32(off, bits);
        if (ctx.UseAvx()) cc.vcvtsi2ss(v, v, bits);
        else              cc.cvtsi2ss(v, bits);
        lc.StoreFloat(off, v);
        return EmitStatus::Success;
    }
    case asBC_fTOi: {
        const int32_t off = asBC_SWORDARG0(ip);
        x86::Gp bits = cc.new_gp32("i");
        x86::Vec v = cc.new_xmm_ss("f");
        lc.LoadFloat(off, v);
        if (ctx.UseAvx()) cc.vcvttss2si(bits, v);
        else              cc.cvttss2si(bits, v);
        lc.Store32(off, bits);
        return EmitStatus::Success;
    }
    case asBC_uTOf: {
        const int32_t off = asBC_SWORDARG0(ip);
        x86::Vec v = cc.new_xmm_ss("f");
        if constexpr (kIs64) {
            x86::Gp bits = cc.new_gp32("u");
            lc.Load32(off, bits);
            if (ctx.UseAvx()) cc.vcvtsi2ss(v, v, bits.r64());
            else              cc.cvtsi2ss(v, bits.r64());
        } else {
            x86::Gp bits = cc.new_gp32("u"), odd = cc.new_gp32("odd"), half = cc.new_gp32("half");
            Label neg = cc.new_label(), done = cc.new_label();
            lc.Load32(off, bits);
            cc.test(bits, bits);
            cc.js(neg);
            if (ctx.UseAvx()) cc.vcvtsi2ss(v, v, bits);
            else              cc.cvtsi2ss(v, bits);
            cc.jmp(done);
            cc.bind(neg);
            cc.mov(odd, bits);
            cc.and_(odd, 1);
            cc.mov(half, bits);
            cc.shr(half, 1);
            cc.or_(half, odd);
            if (ctx.UseAvx()) { cc.vcvtsi2ss(v, v, half); cc.vaddss(v, v, v); }
            else              { cc.cvtsi2ss(v, half); cc.addss(v, v); }
            cc.bind(done);
        }
        lc.StoreFloat(off, v);
        return EmitStatus::Success;
    }
    case asBC_fTOu: {
        if constexpr (kIs64) {
            // int64 covers both [-2^31, 0) and [0, 2^32 - 1] exactly; low 32 bits match AS 2.39+ semantics
            const int32_t off = asBC_SWORDARG0(ip);
            x86::Vec v = cc.new_xmm_ss("f");
            x86::Gp wide = cc.new_gp64("wide");
            lc.LoadFloat(off, v);
            if (ctx.UseAvx()) cc.vcvttss2si(wide, v);
            else              cc.cvttss2si(wide, v);
            lc.Store32(off, wide.r32());
            return EmitStatus::Success;
        } else {
            return EmitStatus::Unhandled;
        }
    }
    case asBC_iTOd: {
        x86::Gp i = cc.new_gp32("i");
        x86::Vec d = cc.new_xmm_sd("d");
        lc.Load32(asBC_SWORDARG1(ip), i);
        if (ctx.UseAvx()) cc.vcvtsi2sd(d, d, i);
        else              cc.cvtsi2sd(d, i);
        lc.StoreDouble(asBC_SWORDARG0(ip), d);
        return EmitStatus::Success;
    }
    case asBC_uTOd: {
        if constexpr (kIs64) {
            x86::Gp u = cc.new_gp32("u");
            x86::Vec d = cc.new_xmm_sd("d");
            lc.Load32(asBC_SWORDARG1(ip), u);
            if (ctx.UseAvx()) cc.vcvtsi2sd(d, d, u.r64());
            else              cc.cvtsi2sd(d, u.r64());
            lc.StoreDouble(asBC_SWORDARG0(ip), d);
            return EmitStatus::Success;
        } else {
            return EmitStatus::Unhandled;
        }
    }
    case asBC_dTOi: {
        x86::Gp i = cc.new_gp32("i");
        x86::Vec d = cc.new_xmm_sd("d");
        lc.LoadDouble(asBC_SWORDARG1(ip), d);
        if (ctx.UseAvx()) cc.vcvttsd2si(i, d);
        else              cc.cvttsd2si(i, d);
        lc.Store32(asBC_SWORDARG0(ip), i);
        return EmitStatus::Success;
    }
    case asBC_dTOu: {
        if constexpr (kIs64) {
            x86::Vec d = cc.new_xmm_sd("d");
            x86::Gp wide = cc.new_gp64("wide");
            lc.LoadDouble(asBC_SWORDARG1(ip), d);
            if (ctx.UseAvx()) cc.vcvttsd2si(wide, d);
            else              cc.cvttsd2si(wide, d);
            lc.Store32(asBC_SWORDARG0(ip), wide.r32());
            return EmitStatus::Success;
        } else {
            return EmitStatus::Unhandled;
        }
    }
    case asBC_dTOf: {
        x86::Vec d = cc.new_xmm_sd("d");
        x86::Vec f = cc.new_xmm_ss("f");
        lc.LoadDouble(asBC_SWORDARG1(ip), d);
        if (ctx.UseAvx()) cc.vcvtsd2ss(f, d, d);
        else              cc.cvtsd2ss(f, d);
        lc.StoreFloat(asBC_SWORDARG0(ip), f);
        return EmitStatus::Success;
    }
    case asBC_fTOd: {
        x86::Vec f = cc.new_xmm_ss("f");
        x86::Vec d = cc.new_xmm_sd("d");
        lc.LoadFloat(asBC_SWORDARG1(ip), f);
        if (ctx.UseAvx()) cc.vcvtss2sd(d, f, f);
        else              cc.cvtss2sd(d, f);
        lc.StoreDouble(asBC_SWORDARG0(ip), d);
        return EmitStatus::Success;
    }
    case asBC_fTOi64: {
        if constexpr (kIs64) {
            x86::Vec f = cc.new_xmm_ss("f");
            x86::Gp r = cc.new_gp64("i64");
            lc.LoadFloat(asBC_SWORDARG1(ip), f);
            if (ctx.UseAvx()) cc.vcvttss2si(r, f);
            else              cc.cvttss2si(r, f);
            lc.Store64Gp(asBC_SWORDARG0(ip), r);
            return EmitStatus::Success;
        } else {
            return EmitStatus::Unhandled;
        }
    }
    case asBC_dTOi64: {
        if constexpr (kIs64) {
            const int32_t off = asBC_SWORDARG0(ip);
            x86::Vec d = cc.new_xmm_sd("d");
            x86::Gp r = cc.new_gp64("i64");
            lc.LoadDouble(off, d);
            if (ctx.UseAvx()) cc.vcvttsd2si(r, d);
            else              cc.cvttsd2si(r, d);
            lc.Store64Gp(off, r);
            return EmitStatus::Success;
        } else {
            return EmitStatus::Unhandled;
        }
    }
    case asBC_i64TOf: {
        if constexpr (kIs64) {
            x86::Gp v = cc.new_gp64("i64");
            x86::Vec f = cc.new_xmm_ss("f");
            lc.Load64Gp(asBC_SWORDARG1(ip), v);
            if (ctx.UseAvx()) cc.vcvtsi2ss(f, f, v);
            else              cc.cvtsi2ss(f, v);
            lc.StoreFloat(asBC_SWORDARG0(ip), f);
            return EmitStatus::Success;
        } else {
            return EmitStatus::Unhandled;
        }
    }
    case asBC_i64TOd: {
        if constexpr (kIs64) {
            const int32_t off = asBC_SWORDARG0(ip);
            x86::Gp v = cc.new_gp64("i64");
            x86::Vec d = cc.new_xmm_sd("d");
            lc.Load64Gp(off, v);
            if (ctx.UseAvx()) cc.vcvtsi2sd(d, d, v);
            else              cc.cvtsi2sd(d, v);
            lc.StoreDouble(off, d);
            return EmitStatus::Success;
        } else {
            return EmitStatus::Unhandled;
        }
    }

    // ---- Comparisons & Tests ----
    case asBC_CMPi:
    case asBC_CMPIi:
    case asBC_CMPu:
    case asBC_CMPIu:
    case asBC_CmpPtr: {
        const bool isUnsigned = (inst.op == asBC_CMPu || inst.op == asBC_CMPIu || inst.op == asBC_CmpPtr);
        const bool isPtrCmp = (inst.op == asBC_CmpPtr);
        const bool isFused = ctx.fa.peephole.cmpFusions[index].branchDelta != 0;

        x86::Gp gt, lt;
        if (!isFused) {
            gt = cc.new_gp32("gt");
            lt = cc.new_gp32("lt");
            cc.xor_(gt, gt);
            cc.xor_(lt, lt);
        }

        if (isPtrCmp) {
            x86::Gp x = cc.new_gp_ptr("px");
            x86::Gp y = cc.new_gp_ptr("py");
            lc.LoadPtr(asBC_SWORDARG0(ip), x);
            lc.LoadPtr(asBC_SWORDARG1(ip), y);
            cc.cmp(x, y);
        } else {
            x86::Gp x = cc.new_gp32("cx");
            lc.Load32(asBC_SWORDARG0(ip), x);
            if (inst.op == asBC_CMPi || inst.op == asBC_CMPu) {
                x86::Gp y = cc.new_gp32("cy");
                lc.Load32(asBC_SWORDARG1(ip), y);
                cc.cmp(x, y);
            } else if (inst.op == asBC_CMPIu) {
                cc.cmp(x, Imm(static_cast<uint32_t>(asBC_DWORDARG(ip))));
            } else {
                cc.cmp(x, Imm(asBC_INTARG(ip)));
            }
        }

        if (isFused) {
            return EmitFusedBranchAfterCmp(ctx, index, isUnsigned) ? EmitStatus::Success : EmitStatus::Error;
        }

        cc.set(isUnsigned ? x86::CondCode::kUnsignedGT : x86::CondCode::kSignedGT, gt.r8());
        cc.set(isUnsigned ? x86::CondCode::kUnsignedLT : x86::CondCode::kSignedLT, lt.r8());
        cc.sub(gt, lt);
        cc.mov(x86::dword_ptr(ctx.regs, bc::kRegValueRegister), gt);
        return EmitStatus::Success;
    }

    case asBC_CMPi64:
    case asBC_CMPu64: {
        const bool isUnsigned = (inst.op == asBC_CMPu64);
        if constexpr (kIs64) {
            const bool isFused = ctx.fa.peephole.cmpFusions[index].branchDelta != 0;
            x86::Gp gt, lt;
            if (!isFused) {
                gt = cc.new_gp32("gt");
                lt = cc.new_gp32("lt");
                cc.xor_(gt, gt);
                cc.xor_(lt, lt);
            }
            x86::Gp a = cc.new_gp64("a64");
            x86::Gp b = cc.new_gp64("b64");
            lc.Load64Gp(asBC_SWORDARG0(ip), a);
            lc.Load64Gp(asBC_SWORDARG1(ip), b);
            cc.cmp(a, b);
            if (isFused) {
                return EmitFusedBranchAfterCmp(ctx, index, isUnsigned) ? EmitStatus::Success : EmitStatus::Error;
            }
            cc.set(isUnsigned ? x86::CondCode::kUnsignedGT : x86::CondCode::kSignedGT, gt.r8());
            cc.set(isUnsigned ? x86::CondCode::kUnsignedLT : x86::CondCode::kSignedLT, lt.r8());
            cc.sub(gt, lt);
            cc.mov(x86::dword_ptr(ctx.regs, bc::kRegValueRegister), gt);
        } else {
            x86::Gp aLo = cc.new_gp32("aLo"), aHi = cc.new_gp32("aHi");
            x86::Gp bLo = cc.new_gp32("bLo"), bHi = cc.new_gp32("bHi");
            x86::Gp res = cc.new_gp32("res");
            Label less = cc.new_label(), greater = cc.new_label(), store = cc.new_label();
            lc.Load64Split(asBC_SWORDARG0(ip), aLo, aHi);
            lc.Load64Split(asBC_SWORDARG1(ip), bLo, bHi);
            cc.cmp(aHi, bHi);
            isUnsigned ? cc.jb(less) : cc.jl(less);
            isUnsigned ? cc.ja(greater) : cc.jg(greater);
            cc.cmp(aLo, bLo);
            cc.jb(less);
            cc.ja(greater);
            cc.xor_(res, res);
            cc.jmp(store);
            cc.bind(less);
            cc.mov(res, -1);
            cc.jmp(store);
            cc.bind(greater);
            cc.mov(res, 1);
            cc.bind(store);
            if (ctx.fa.peephole.cmpFusions[index].branchDelta != 0) {
                cc.cmp(res, 0);
                return EmitFusedBranchAfterCmp(ctx, index, false) ? EmitStatus::Success : EmitStatus::Error;
            }
            cc.mov(x86::dword_ptr(ctx.regs, bc::kRegValueRegister), res);
        }
        return EmitStatus::Success;
    }

    case asBC_CMPf:
    case asBC_CMPd:
    case asBC_CMPIf: {
        const bool isFused = ctx.fa.peephole.cmpFusions[index].branchDelta != 0;
        x86::Gp gt, lt;
        if (!isFused) {
            gt = cc.new_gp32("fgt");
            lt = cc.new_gp32("flt");
            cc.xor_(gt, gt);
            cc.xor_(lt, lt);
        }

        // Emit swapped ucomi(right, left) so AS NaN->+1 semantics map cleanly to single flags
        x86::Vec left  = (inst.op == asBC_CMPd) ? cc.new_xmm_sd("l") : cc.new_xmm_ss("l");
        x86::Vec right = (inst.op == asBC_CMPd) ? cc.new_xmm_sd("r") : cc.new_xmm_ss("r");
        if (inst.op == asBC_CMPd) {
            lc.LoadDouble(asBC_SWORDARG0(ip), left);
            lc.LoadDouble(asBC_SWORDARG1(ip), right);
            if (ctx.UseAvx()) cc.vucomisd(right, left);
            else              cc.ucomisd(right, left);
        } else {
            lc.LoadFloat(asBC_SWORDARG0(ip), left);
            if (inst.op == asBC_CMPf) {
                lc.LoadFloat(asBC_SWORDARG1(ip), right);
            } else {
                const x86::Mem imm = cc.new_uint32_const(ConstPoolScope::kLocal, asBC_DWORDARG(ip));
                if (ctx.UseAvx()) cc.vmovss(right, imm);
                else              cc.movss(right, imm);
            }
            if (ctx.UseAvx()) cc.vucomiss(right, left);
            else              cc.ucomiss(right, left);
        }

        if (isFused) {
            return EmitFusedBranchAfterFloatCmp(ctx, index) ? EmitStatus::Success : EmitStatus::Error;
        }

        // Branchless AS semantics from ucomi(right, left): CF=1 (> or NaN) -> +1; CF=0&ZF=0 (<) -> -1; == -> 0
        cc.setb(gt.r8());
        cc.seta(lt.r8());
        cc.sub(gt, lt);
        cc.mov(x86::dword_ptr(ctx.regs, bc::kRegValueRegister), gt);
        return EmitStatus::Success;
    }

    case asBC_TZ:
    case asBC_TNZ:
    case asBC_TS:
    case asBC_TNS:
    case asBC_TP:
    case asBC_TNP: {
        x86::Gp v = cc.new_gp32("tv");
        cc.mov(v, x86::dword_ptr(ctx.regs, bc::kRegValueRegister));
        cc.cmp(v, 0);
        x86::CondCode cond = x86::CondCode::kEqual;
        switch (inst.op) {
        case asBC_TNZ: cond = x86::CondCode::kNotEqual; break;
        case asBC_TS:  cond = x86::CondCode::kSignedLT; break;
        case asBC_TNS: cond = x86::CondCode::kSignedGE; break;
        case asBC_TP:  cond = x86::CondCode::kSignedGT; break;
        case asBC_TNP: cond = x86::CondCode::kSignedLE; break;
        default: break;
        }
        cc.set(cond, v.r8());
        cc.movzx(v, v.r8());
        if constexpr (kIs64) {
            cc.mov(x86::qword_ptr(ctx.regs, bc::kRegValueRegister), v.r64());
        } else {
            cc.mov(x86::dword_ptr(ctx.regs, bc::kRegValueRegister), v);
            cc.mov(x86::dword_ptr(ctx.regs, bc::kRegValueRegister + 4), 0);
        }
        return EmitStatus::Success;
    }

    case asBC_ClrHi: {
        x86::Gp v = cc.new_gp32("clr");
        cc.mov(v, x86::dword_ptr(ctx.regs, bc::kRegValueRegister));
        cc.movzx(v, v.r8());
        cc.mov(x86::dword_ptr(ctx.regs, bc::kRegValueRegister), v);
        return EmitStatus::Success;
    }

    case asBC_POWi: {
        // Fast path for constant square `x ** 2`
        const int32_t expOff = asBC_SWORDARG2(ip);
        bool isSquare = false;
        const auto& insns = ctx.fa.decoded.instructions;
        for (size_t back = index; back > 0;) {
            --back;
            if (insns[back].op == asBC_JitEntry) continue;
            if (insns[back].op != asBC_SetV4) break;
            const asDWORD* setIp = ctx.fa.decoded.IpOf(back);
            if (asBC_SWORDARG0(setIp) == expOff && asBC_DWORDARG(setIp) == 2u) {
                isSquare = true;
            }
            break;
        }
        if (!isSquare) return EmitStatus::Unhandled;

        x86::Gp base = cc.new_gp32("powBase");
        x86::Gp absVal = cc.new_gp32("powAbs");
        Label ovf = cc.new_label(), done = cc.new_label();
        lc.Load32(asBC_SWORDARG1(ip), base);
        cc.mov(absVal, base);
        cc.neg(absVal);
        cc.cmov(x86::CondCode::kSign, absVal, base);
        cc.cmp(absVal, 46340);
        cc.ja(ovf);
        cc.imul(base, base);
        lc.Store32(asBC_SWORDARG0(ip), base);
        cc.jmp(done);
        cc.bind(ovf);
        if (!ctx.EmitInternalException(index, ip, TXT_POW_OVERFLOW)) return EmitStatus::Error;
        cc.bind(done);
        return EmitStatus::Success;
    }

    default:
        return EmitStatus::Unhandled;
    }
}

} // namespace asjit::codegen::x86be
