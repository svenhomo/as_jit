#include "codegen/arm64/a64_emit_context.h"
#include "codegen/arm64/a64_local_cache.h"

#include <as_texts.h>

#include <cmath>
#include <cstdint>
#include <cstring>

namespace asjit::codegen::a64be {

using asmjit::arm::CondCode;

namespace {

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

bool EmitFusedBranchAfterCmp(A64EmitContext& ctx, size_t cmpIndex, bool isUnsigned) {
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
    case asBC_JLowZ:  cc.b_eq(dst); break;
    case asBC_JNZ:
    case asBC_JLowNZ: cc.b_ne(dst); break;
    case asBC_JS:     isUnsigned ? cc.b_lo(dst) : cc.b_lt(dst); break;
    case asBC_JNS:    isUnsigned ? cc.b_hs(dst) : cc.b_ge(dst); break;
    case asBC_JP:     isUnsigned ? cc.b_hi(dst) : cc.b_gt(dst); break;
    case asBC_JNP:    isUnsigned ? cc.b_ls(dst) : cc.b_le(dst); break;
    default:          return false;
    }

    if (fusion.fallValue != 2) {
        a64::Gp fv = cc.new_gp32("fv");
        cc.mov(fv, Imm(fusion.fallValue));
        Store32(cc, ctx.regs, bc::kRegValueRegister, fv);
    }
    return true;
}

bool EmitFusedBranchAfterFloatCmp(A64EmitContext& ctx, size_t cmpIndex) {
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

    // AArch64 fcmp(left, right) maps all 6 AS branches (with NaN -> +1) to 1 instruction each!
    switch (branchOp) {
    case asBC_JZ:
    case asBC_JLowZ:  cc.b_eq(dst); break;
    case asBC_JNZ:
    case asBC_JLowNZ: cc.b_ne(dst); break;
    case asBC_JS:     cc.b_mi(dst); break; // ordered <
    case asBC_JNS:    cc.b_pl(dst); break; // >= or NaN
    case asBC_JP:     cc.b_hi(dst); break; // > or NaN
    case asBC_JNP:    cc.b_ls(dst); break; // ordered <=
    default:          return false;
    }

    if (fusion.fallValue != 2) {
        a64::Gp fv = cc.new_gp32("fv");
        cc.mov(fv, Imm(fusion.fallValue));
        Store32(cc, ctx.regs, bc::kRegValueRegister, fv);
    }
    return true;
}

void EmitThreeWayFromFlags(A64EmitContext& ctx, bool isUnsigned) {
    using namespace asmjit;
    auto& cc = ctx.cc;
    a64::Gp gt = cc.new_gp32("gt");
    a64::Gp lt = cc.new_gp32("lt");
    cc.cset(gt, isUnsigned ? CondCode::kHI : CondCode::kGT);
    cc.cset(lt, isUnsigned ? CondCode::kLO : CondCode::kLT);
    cc.sub(gt, gt, lt);
    Store32(cc, ctx.regs, bc::kRegValueRegister, gt);
}

} // namespace

EmitStatus EmitNumeric(A64EmitContext& ctx,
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
        const auto* dstR = lc.TryGp32(dstOff);
        const auto* lhsR = lc.TryGp32(lhsOff);
        const auto* rhsR = lc.TryGp32(rhsOff);
        if (dstR && lhsR && rhsR) {
            switch (inst.op) {
            case asBC_ADDi: cc.add(*dstR, *lhsR, *rhsR); break;
            case asBC_SUBi: cc.sub(*dstR, *lhsR, *rhsR); break;
            case asBC_MULi: cc.mul(*dstR, *lhsR, *rhsR); break;
            case asBC_BAND: cc.and_(*dstR, *lhsR, *rhsR); break;
            case asBC_BOR:  cc.orr(*dstR, *lhsR, *rhsR); break;
            case asBC_BXOR: cc.eor(*dstR, *lhsR, *rhsR); break;
            case asBC_BSLL: cc.lsl(*dstR, *lhsR, *rhsR); break;
            case asBC_BSRL: cc.lsr(*dstR, *lhsR, *rhsR); break;
            case asBC_BSRA: cc.asr(*dstR, *lhsR, *rhsR); break;
            default: break;
            }
            return EmitStatus::Success;
        }
        a64::Gp x = cc.new_gp32("x");
        a64::Gp y = cc.new_gp32("y");
        lc.Load32(lhsOff, x);
        lc.Load32(rhsOff, y);
        switch (inst.op) {
        case asBC_ADDi: cc.add(x, x, y); break;
        case asBC_SUBi: cc.sub(x, x, y); break;
        case asBC_MULi: cc.mul(x, x, y); break;
        case asBC_BAND: cc.and_(x, x, y); break;
        case asBC_BOR:  cc.orr(x, x, y); break;
        case asBC_BXOR: cc.eor(x, x, y); break;
        case asBC_BSLL: cc.lsl(x, x, y); break;
        case asBC_BSRL: cc.lsr(x, x, y); break;
        case asBC_BSRA: cc.asr(x, x, y); break;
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
        const auto* dstR = lc.TryGp32(dstOff);
        const auto* srcR = lc.TryGp32(srcOff);
        if (dstR && srcR) {
            if (inst.op == asBC_ADDIi) {
                AddImm32(cc, *dstR, *srcR, imm);
            } else if (inst.op == asBC_SUBIi) {
                SubImm32(cc, *dstR, *srcR, imm);
            } else {
                a64::Gp c = cc.new_gp32("mulImm");
                cc.mov(c, Imm(imm));
                cc.mul(*dstR, *srcR, c);
            }
            return EmitStatus::Success;
        }
        a64::Gp x = cc.new_gp32("x");
        lc.Load32(srcOff, x);
        if (inst.op == asBC_ADDIi) {
            AddImm32(cc, x, x, imm);
        } else if (inst.op == asBC_SUBIi) {
            SubImm32(cc, x, x, imm);
        } else {
            a64::Gp c = cc.new_gp32("mulImm");
            cc.mov(c, Imm(imm));
            cc.mul(x, x, c);
        }
        lc.Store32(dstOff, x);
        return EmitStatus::Success;
    }

    case asBC_NEGi:
    case asBC_BNOT:
    case asBC_IncVi:
    case asBC_DecVi: {
        const int32_t off = asBC_SWORDARG0(ip);
        if (const auto* r = lc.TryGp32(off)) {
            if (inst.op == asBC_NEGi)       cc.neg(*r, *r);
            else if (inst.op == asBC_BNOT)  cc.orn(*r, a64::wzr, *r);
            else if (inst.op == asBC_IncVi) cc.add(*r, *r, 1);
            else                            cc.sub(*r, *r, 1);
            return EmitStatus::Success;
        }
        a64::Gp v = cc.new_gp32("v");
        lc.Load32(off, v);
        if (inst.op == asBC_NEGi)       cc.neg(v, v);
        else if (inst.op == asBC_BNOT)  cc.orn(v, a64::wzr, v);
        else if (inst.op == asBC_IncVi) cc.add(v, v, 1);
        else                            cc.sub(v, v, 1);
        lc.Store32(off, v);
        return EmitStatus::Success;
    }

    case asBC_NOT: {
        const int32_t off = asBC_SWORDARG0(ip);
        a64::Gp v = cc.new_gp32("v");
        lc.Load32(off, v);
        cc.uxtb(v, v);
        cc.cmp(v, 0);
        cc.cset(v, CondCode::kEQ);
        lc.Store32(off, v);
        return EmitStatus::Success;
    }

    case asBC_DIVi:
    case asBC_MODi: {
        a64::Gp dividend = cc.new_gp32("dividend");
        a64::Gp divisor = cc.new_gp32("divisor");
        a64::Gp q = cc.new_gp32("q");
        Label divZero = cc.new_label();
        Label doDiv = cc.new_label();
        Label done = cc.new_label();

        lc.Load32(asBC_SWORDARG1(ip), dividend);
        lc.Load32(asBC_SWORDARG2(ip), divisor);
        cc.cbz(divisor, divZero);
        CmpImm32(cc, divisor, -1);
        cc.b_ne(doDiv);
        CmpImm32(cc, dividend, INT32_MIN);
        cc.b_ne(doDiv);
        if (!ctx.EmitInternalException(index, ip, TXT_DIVIDE_OVERFLOW)) return EmitStatus::Error;
        cc.bind(doDiv);
        cc.sdiv(q, dividend, divisor);
        if (inst.op == asBC_MODi) {
            a64::Gp rem = cc.new_gp32("rem");
            cc.msub(rem, q, divisor, dividend);
            lc.Store32(asBC_SWORDARG0(ip), rem);
        } else {
            lc.Store32(asBC_SWORDARG0(ip), q);
        }
        cc.b(done);
        cc.bind(divZero);
        if (!ctx.EmitInternalException(index, ip, TXT_DIVIDE_BY_ZERO)) return EmitStatus::Error;
        cc.bind(done);
        return EmitStatus::Success;
    }

    case asBC_DIVu:
    case asBC_MODu: {
        a64::Gp dividend = cc.new_gp32("dividend");
        a64::Gp divisor = cc.new_gp32("divisor");
        a64::Gp q = cc.new_gp32("q");
        Label doDiv = cc.new_label();

        lc.Load32(asBC_SWORDARG1(ip), dividend);
        lc.Load32(asBC_SWORDARG2(ip), divisor);
        cc.cbnz(divisor, doDiv);
        if (!ctx.EmitInternalException(index, ip, TXT_DIVIDE_BY_ZERO)) return EmitStatus::Error;
        cc.bind(doDiv);
        cc.udiv(q, dividend, divisor);
        if (inst.op == asBC_MODu) {
            a64::Gp rem = cc.new_gp32("rem");
            cc.msub(rem, q, divisor, dividend);
            lc.Store32(asBC_SWORDARG0(ip), rem);
        } else {
            lc.Store32(asBC_SWORDARG0(ip), q);
        }
        return EmitStatus::Success;
    }

    // ---- 64-bit Integer Arithmetic & Bitwise ----
    case asBC_ADDi64:
    case asBC_SUBi64:
    case asBC_MULi64:
    case asBC_BAND64:
    case asBC_BOR64:
    case asBC_BXOR64: {
        a64::Gp a = cc.new_gp64("a64");
        a64::Gp b = cc.new_gp64("b64");
        lc.Load64Gp(asBC_SWORDARG1(ip), a);
        lc.Load64Gp(asBC_SWORDARG2(ip), b);
        switch (inst.op) {
        case asBC_ADDi64: cc.add(a, a, b); break;
        case asBC_SUBi64: cc.sub(a, a, b); break;
        case asBC_MULi64: cc.mul(a, a, b); break;
        case asBC_BAND64: cc.and_(a, a, b); break;
        case asBC_BOR64:  cc.orr(a, a, b); break;
        case asBC_BXOR64: cc.eor(a, a, b); break;
        default: break;
        }
        lc.Store64Gp(asBC_SWORDARG0(ip), a);
        return EmitStatus::Success;
    }

    case asBC_NEGi64:
    case asBC_BNOT64: {
        const int32_t off = asBC_SWORDARG0(ip);
        a64::Gp v = cc.new_gp64("v64");
        lc.Load64Gp(off, v);
        if (inst.op == asBC_NEGi64) cc.neg(v, v);
        else                        cc.orn(v, a64::xzr, v);
        lc.Store64Gp(off, v);
        return EmitStatus::Success;
    }

    case asBC_DIVi64:
    case asBC_MODi64: {
        a64::Gp a = cc.new_gp64("a64");
        a64::Gp b = cc.new_gp64("b64");
        a64::Gp q = cc.new_gp64("q64");
        Label divZero = cc.new_label();
        Label doDiv = cc.new_label();
        Label done = cc.new_label();

        lc.Load64Gp(asBC_SWORDARG1(ip), a);
        lc.Load64Gp(asBC_SWORDARG2(ip), b);
        cc.cbz(b, divZero);
        CmpImm64(cc, b, -1);
        cc.b_ne(doDiv);
        CmpImm64(cc, a, INT64_MIN);
        cc.b_ne(doDiv);
        if (!ctx.EmitInternalException(index, ip, TXT_DIVIDE_OVERFLOW)) return EmitStatus::Error;
        cc.bind(doDiv);
        cc.sdiv(q, a, b);
        if (inst.op == asBC_MODi64) {
            a64::Gp rem = cc.new_gp64("rem64");
            cc.msub(rem, q, b, a);
            lc.Store64Gp(asBC_SWORDARG0(ip), rem);
        } else {
            lc.Store64Gp(asBC_SWORDARG0(ip), q);
        }
        cc.b(done);
        cc.bind(divZero);
        if (!ctx.EmitInternalException(index, ip, TXT_DIVIDE_BY_ZERO)) return EmitStatus::Error;
        cc.bind(done);
        return EmitStatus::Success;
    }

    case asBC_DIVu64:
    case asBC_MODu64: {
        a64::Gp a = cc.new_gp64("a64");
        a64::Gp b = cc.new_gp64("b64");
        a64::Gp q = cc.new_gp64("q64");
        Label doDiv = cc.new_label();

        lc.Load64Gp(asBC_SWORDARG1(ip), a);
        lc.Load64Gp(asBC_SWORDARG2(ip), b);
        cc.cbnz(b, doDiv);
        if (!ctx.EmitInternalException(index, ip, TXT_DIVIDE_BY_ZERO)) return EmitStatus::Error;
        cc.bind(doDiv);
        cc.udiv(q, a, b);
        if (inst.op == asBC_MODu64) {
            a64::Gp rem = cc.new_gp64("rem64");
            cc.msub(rem, q, b, a);
            lc.Store64Gp(asBC_SWORDARG0(ip), rem);
        } else {
            lc.Store64Gp(asBC_SWORDARG0(ip), q);
        }
        return EmitStatus::Success;
    }

    case asBC_BSLL64:
    case asBC_BSRL64:
    case asBC_BSRA64: {
        a64::Gp val = cc.new_gp64("val64");
        a64::Gp cnt = cc.new_gp32("cnt");
        lc.Load64Gp(asBC_SWORDARG1(ip), val);
        lc.Load32(asBC_SWORDARG2(ip), cnt);
        if (inst.op == asBC_BSLL64)      cc.lsl(val, val, cnt.x());
        else if (inst.op == asBC_BSRL64) cc.lsr(val, val, cnt.x());
        else                             cc.asr(val, val, cnt.x());
        lc.Store64Gp(asBC_SWORDARG0(ip), val);
        return EmitStatus::Success;
    }

    // ---- Integer Conversions ----
    case asBC_i64TOi: {
        a64::Gp src = cc.new_gp64("src64");
        lc.Load64Gp(asBC_SWORDARG1(ip), src);
        lc.Store32(asBC_SWORDARG0(ip), src.w());
        return EmitStatus::Success;
    }
    case asBC_uTOi64: {
        a64::Gp src = cc.new_gp32("u32");
        lc.Load32(asBC_SWORDARG1(ip), src);
        // Writing to W zero-extends into X on AArch64; emit explicit mov w,w if cached to guarantee upper zero
        cc.mov(src, src);
        lc.Store64Gp(asBC_SWORDARG0(ip), src.x());
        return EmitStatus::Success;
    }
    case asBC_iTOi64: {
        a64::Gp src = cc.new_gp32("i32");
        a64::Gp dst = cc.new_gp64("i64");
        lc.Load32(asBC_SWORDARG1(ip), src);
        cc.sxtw(dst, src);
        lc.Store64Gp(asBC_SWORDARG0(ip), dst);
        return EmitStatus::Success;
    }

    // ---- Float / Double Arithmetic ----
    case asBC_ADDf:
    case asBC_SUBf:
    case asBC_MULf: {
        a64::Vec a = cc.new_vec_s("fa");
        a64::Vec b = cc.new_vec_s("fb");
        lc.LoadFloat(asBC_SWORDARG1(ip), a);
        lc.LoadFloat(asBC_SWORDARG2(ip), b);
        if (inst.op == asBC_ADDf)      cc.fadd(a, a, b);
        else if (inst.op == asBC_SUBf) cc.fsub(a, a, b);
        else                           cc.fmul(a, a, b);
        lc.StoreFloat(asBC_SWORDARG0(ip), a);
        return EmitStatus::Success;
    }

    case asBC_ADDIf:
    case asBC_SUBIf:
    case asBC_MULIf: {
        a64::Vec a = cc.new_vec_s("fa");
        a64::Vec b = cc.new_vec_s("fb");
        lc.LoadFloat(asBC_SWORDARG1(ip), a);
        cc.ldr(b, cc.new_uint32_const(ConstPoolScope::kLocal, asBC_DWORDARG(ip + 1)));
        if (inst.op == asBC_ADDIf)      cc.fadd(a, a, b);
        else if (inst.op == asBC_SUBIf) cc.fsub(a, a, b);
        else                            cc.fmul(a, a, b);
        lc.StoreFloat(asBC_SWORDARG0(ip), a);
        return EmitStatus::Success;
    }

    case asBC_DIVf: {
        a64::Gp bits = cc.new_gp32("divBits");
        Label divZero = cc.new_label(), done = cc.new_label();
        lc.Load32(asBC_SWORDARG2(ip), bits);
        cc.lsl(bits, bits, 1);
        cc.cbz(bits, divZero);
        {
            a64::Vec a = cc.new_vec_s("fa");
            a64::Vec b = cc.new_vec_s("fb");
            lc.LoadFloat(asBC_SWORDARG1(ip), a);
            lc.LoadFloat(asBC_SWORDARG2(ip), b);
            cc.fdiv(a, a, b);
            lc.StoreFloat(asBC_SWORDARG0(ip), a);
        }
        cc.b(done);
        cc.bind(divZero);
        if (!ctx.EmitInternalException(index, ip, TXT_DIVIDE_BY_ZERO)) return EmitStatus::Error;
        cc.bind(done);
        return EmitStatus::Success;
    }

    case asBC_MODf: {
        a64::Gp bits = cc.new_gp32("divBits");
        Label divZero = cc.new_label(), done = cc.new_label();
        lc.Load32(asBC_SWORDARG2(ip), bits);
        cc.lsl(bits, bits, 1);
        cc.cbz(bits, divZero);
        {
            a64::Gp aBits = cc.new_gp32("aBits");
            a64::Gp bBits = cc.new_gp32("bBits");
            a64::Gp rBits = cc.new_gp32("rBits");
            lc.Load32(asBC_SWORDARG1(ip), aBits);
            lc.Load32(asBC_SWORDARG2(ip), bBits);
            InvokeNode* inv = nullptr;
            if (ctx.InvokePtrNoFlush(Out(inv), reinterpret_cast<const void*>(&ModFloatBits),
                                     FuncSignature::build<asDWORD, asDWORD, asDWORD>()) != Error::kOk) {
                return EmitStatus::Error;
            }
            inv->set_arg(0, aBits);
            inv->set_arg(1, bBits);
            inv->set_ret(0, rBits);
            lc.Store32(asBC_SWORDARG0(ip), rBits);
        }
        cc.b(done);
        cc.bind(divZero);
        if (!ctx.EmitInternalException(index, ip, TXT_DIVIDE_BY_ZERO)) return EmitStatus::Error;
        cc.bind(done);
        return EmitStatus::Success;
    }

    case asBC_ADDd:
    case asBC_SUBd:
    case asBC_MULd: {
        a64::Vec a = cc.new_vec_d("da");
        a64::Vec b = cc.new_vec_d("db");
        lc.LoadDouble(asBC_SWORDARG1(ip), a);
        lc.LoadDouble(asBC_SWORDARG2(ip), b);
        if (inst.op == asBC_ADDd)      cc.fadd(a, a, b);
        else if (inst.op == asBC_SUBd) cc.fsub(a, a, b);
        else                           cc.fmul(a, a, b);
        lc.StoreDouble(asBC_SWORDARG0(ip), a);
        return EmitStatus::Success;
    }

    case asBC_DIVd: {
        a64::Gp bits = cc.new_gp64("dBits");
        Label divZero = cc.new_label(), done = cc.new_label();
        lc.Load64Gp(asBC_SWORDARG2(ip), bits);
        cc.lsl(bits, bits, 1);
        cc.cbz(bits, divZero);
        {
            a64::Vec a = cc.new_vec_d("da");
            a64::Vec b = cc.new_vec_d("db");
            lc.LoadDouble(asBC_SWORDARG1(ip), a);
            lc.LoadDouble(asBC_SWORDARG2(ip), b);
            cc.fdiv(a, a, b);
            lc.StoreDouble(asBC_SWORDARG0(ip), a);
        }
        cc.b(done);
        cc.bind(divZero);
        if (!ctx.EmitInternalException(index, ip, TXT_DIVIDE_BY_ZERO)) return EmitStatus::Error;
        cc.bind(done);
        return EmitStatus::Success;
    }

    case asBC_NEGf: {
        const int32_t off = asBC_SWORDARG0(ip);
        a64::Vec v = cc.new_vec_s("negf");
        lc.LoadFloat(off, v);
        cc.fneg(v, v);
        lc.StoreFloat(off, v);
        return EmitStatus::Success;
    }

    case asBC_NEGd: {
        const int32_t off = asBC_SWORDARG0(ip);
        a64::Vec v = cc.new_vec_d("negd");
        lc.LoadDouble(off, v);
        cc.fneg(v, v);
        lc.StoreDouble(off, v);
        return EmitStatus::Success;
    }

    // ---- Float / Double Conversions (all native on AArch64) ----
    case asBC_iTOf: {
        const int32_t off = asBC_SWORDARG0(ip);
        a64::Gp i = cc.new_gp32("i");
        a64::Vec f = cc.new_vec_s("f");
        lc.Load32(off, i);
        cc.scvtf(f, i);
        lc.StoreFloat(off, f);
        return EmitStatus::Success;
    }
    case asBC_uTOf: {
        const int32_t off = asBC_SWORDARG0(ip);
        a64::Gp u = cc.new_gp32("u");
        a64::Vec f = cc.new_vec_s("f");
        lc.Load32(off, u);
        cc.ucvtf(f, u);
        lc.StoreFloat(off, f);
        return EmitStatus::Success;
    }
    case asBC_fTOi: {
        const int32_t off = asBC_SWORDARG0(ip);
        a64::Vec f = cc.new_vec_s("f");
        a64::Gp i = cc.new_gp32("i");
        lc.LoadFloat(off, f);
        cc.fcvtzs(i, f);
        lc.Store32(off, i);
        return EmitStatus::Success;
    }
    case asBC_fTOu: {
        // AS 2.39+ semantics: if f < 0 -> uint32(int32(f)), else uint32(f)
        const int32_t off = asBC_SWORDARG0(ip);
        a64::Vec f = cc.new_vec_s("f");
        a64::Gp s = cc.new_gp32("s");
        a64::Gp u = cc.new_gp32("u");
        lc.LoadFloat(off, f);
        cc.fcvtzs(s, f);
        cc.fcvtzu(u, f);
        cc.fcmp(f, 0);
        cc.csel(u, s, u, CondCode::kMI);
        lc.Store32(off, u);
        return EmitStatus::Success;
    }
    case asBC_iTOd: {
        a64::Gp i = cc.new_gp32("i");
        a64::Vec d = cc.new_vec_d("d");
        lc.Load32(asBC_SWORDARG1(ip), i);
        cc.scvtf(d, i);
        lc.StoreDouble(asBC_SWORDARG0(ip), d);
        return EmitStatus::Success;
    }
    case asBC_uTOd: {
        a64::Gp u = cc.new_gp32("u");
        a64::Vec d = cc.new_vec_d("d");
        lc.Load32(asBC_SWORDARG1(ip), u);
        cc.ucvtf(d, u);
        lc.StoreDouble(asBC_SWORDARG0(ip), d);
        return EmitStatus::Success;
    }
    case asBC_dTOi: {
        a64::Vec d = cc.new_vec_d("d");
        a64::Gp i = cc.new_gp32("i");
        lc.LoadDouble(asBC_SWORDARG1(ip), d);
        cc.fcvtzs(i, d);
        lc.Store32(asBC_SWORDARG0(ip), i);
        return EmitStatus::Success;
    }
    case asBC_dTOu: {
        a64::Vec d = cc.new_vec_d("d");
        a64::Gp s = cc.new_gp32("s");
        a64::Gp u = cc.new_gp32("u");
        lc.LoadDouble(asBC_SWORDARG1(ip), d);
        cc.fcvtzs(s, d);
        cc.fcvtzu(u, d);
        cc.fcmp(d, 0);
        cc.csel(u, s, u, CondCode::kMI);
        lc.Store32(asBC_SWORDARG0(ip), u);
        return EmitStatus::Success;
    }
    case asBC_dTOf: {
        a64::Vec d = cc.new_vec_d("d");
        a64::Vec f = cc.new_vec_s("f");
        lc.LoadDouble(asBC_SWORDARG1(ip), d);
        cc.fcvt(f, d);
        lc.StoreFloat(asBC_SWORDARG0(ip), f);
        return EmitStatus::Success;
    }
    case asBC_fTOd: {
        a64::Vec f = cc.new_vec_s("f");
        a64::Vec d = cc.new_vec_d("d");
        lc.LoadFloat(asBC_SWORDARG1(ip), f);
        cc.fcvt(d, f);
        lc.StoreDouble(asBC_SWORDARG0(ip), d);
        return EmitStatus::Success;
    }
    case asBC_fTOi64: {
        a64::Vec f = cc.new_vec_s("f");
        a64::Gp r = cc.new_gp64("i64");
        lc.LoadFloat(asBC_SWORDARG1(ip), f);
        cc.fcvtzs(r, f);
        lc.Store64Gp(asBC_SWORDARG0(ip), r);
        return EmitStatus::Success;
    }
    case asBC_fTOu64: {
        a64::Vec f = cc.new_vec_s("f");
        a64::Gp s = cc.new_gp64("s64");
        a64::Gp u = cc.new_gp64("u64");
        lc.LoadFloat(asBC_SWORDARG1(ip), f);
        cc.fcvtzs(s, f);
        cc.fcvtzu(u, f);
        cc.fcmp(f, 0);
        cc.csel(u, s, u, CondCode::kMI);
        lc.Store64Gp(asBC_SWORDARG0(ip), u);
        return EmitStatus::Success;
    }
    case asBC_dTOi64: {
        const int32_t off = asBC_SWORDARG0(ip);
        a64::Vec d = cc.new_vec_d("d");
        a64::Gp r = cc.new_gp64("i64");
        lc.LoadDouble(off, d);
        cc.fcvtzs(r, d);
        lc.Store64Gp(off, r);
        return EmitStatus::Success;
    }
    case asBC_dTOu64: {
        const int32_t off = asBC_SWORDARG0(ip);
        a64::Vec d = cc.new_vec_d("d");
        a64::Gp s = cc.new_gp64("s64");
        a64::Gp u = cc.new_gp64("u64");
        lc.LoadDouble(off, d);
        cc.fcvtzs(s, d);
        cc.fcvtzu(u, d);
        cc.fcmp(d, 0);
        cc.csel(u, s, u, CondCode::kMI);
        lc.Store64Gp(off, u);
        return EmitStatus::Success;
    }
    case asBC_i64TOf: {
        a64::Gp v = cc.new_gp64("i64");
        a64::Vec f = cc.new_vec_s("f");
        lc.Load64Gp(asBC_SWORDARG1(ip), v);
        cc.scvtf(f, v);
        lc.StoreFloat(asBC_SWORDARG0(ip), f);
        return EmitStatus::Success;
    }
    case asBC_u64TOf: {
        a64::Gp v = cc.new_gp64("u64");
        a64::Vec f = cc.new_vec_s("f");
        lc.Load64Gp(asBC_SWORDARG1(ip), v);
        cc.ucvtf(f, v);
        lc.StoreFloat(asBC_SWORDARG0(ip), f);
        return EmitStatus::Success;
    }
    case asBC_i64TOd: {
        const int32_t off = asBC_SWORDARG0(ip);
        a64::Gp v = cc.new_gp64("i64");
        a64::Vec d = cc.new_vec_d("d");
        lc.Load64Gp(off, v);
        cc.scvtf(d, v);
        lc.StoreDouble(off, d);
        return EmitStatus::Success;
    }
    case asBC_u64TOd: {
        const int32_t off = asBC_SWORDARG0(ip);
        a64::Gp v = cc.new_gp64("u64");
        a64::Vec d = cc.new_vec_d("d");
        lc.Load64Gp(off, v);
        cc.ucvtf(d, v);
        lc.StoreDouble(off, d);
        return EmitStatus::Success;
    }

    // ---- Comparisons & Tests ----
    case asBC_CMPi:
    case asBC_CMPIi:
    case asBC_CMPu:
    case asBC_CMPIu:
    case asBC_CmpPtr: {
        const bool isUnsigned = (inst.op == asBC_CMPu || inst.op == asBC_CMPIu || inst.op == asBC_CmpPtr);
        if (inst.op == asBC_CmpPtr) {
            a64::Gp x = cc.new_gp64("px");
            a64::Gp y = cc.new_gp64("py");
            lc.LoadPtr(asBC_SWORDARG0(ip), x);
            lc.LoadPtr(asBC_SWORDARG1(ip), y);
            cc.cmp(x, y);
        } else {
            a64::Gp x = cc.new_gp32("cx");
            lc.Load32(asBC_SWORDARG0(ip), x);
            if (inst.op == asBC_CMPi || inst.op == asBC_CMPu) {
                a64::Gp y = cc.new_gp32("cy");
                lc.Load32(asBC_SWORDARG1(ip), y);
                cc.cmp(x, y);
            } else if (inst.op == asBC_CMPIu) {
                CmpImmU32(cc, x, static_cast<uint32_t>(asBC_DWORDARG(ip)));
            } else {
                CmpImm32(cc, x, asBC_INTARG(ip));
            }
        }

        if (ctx.fa.peephole.cmpFusions[index].branchDelta != 0) {
            return EmitFusedBranchAfterCmp(ctx, index, isUnsigned) ? EmitStatus::Success : EmitStatus::Error;
        }
        EmitThreeWayFromFlags(ctx, isUnsigned);
        return EmitStatus::Success;
    }

    case asBC_CMPi64:
    case asBC_CMPu64: {
        const bool isUnsigned = (inst.op == asBC_CMPu64);
        a64::Gp a = cc.new_gp64("a64");
        a64::Gp b = cc.new_gp64("b64");
        lc.Load64Gp(asBC_SWORDARG0(ip), a);
        lc.Load64Gp(asBC_SWORDARG1(ip), b);
        cc.cmp(a, b);
        if (ctx.fa.peephole.cmpFusions[index].branchDelta != 0) {
            return EmitFusedBranchAfterCmp(ctx, index, isUnsigned) ? EmitStatus::Success : EmitStatus::Error;
        }
        EmitThreeWayFromFlags(ctx, isUnsigned);
        return EmitStatus::Success;
    }

    case asBC_CMPf:
    case asBC_CMPd:
    case asBC_CMPIf: {
        if (inst.op == asBC_CMPd) {
            a64::Vec left = cc.new_vec_d("l");
            a64::Vec right = cc.new_vec_d("r");
            lc.LoadDouble(asBC_SWORDARG0(ip), left);
            lc.LoadDouble(asBC_SWORDARG1(ip), right);
            cc.fcmp(left, right);
        } else {
            a64::Vec left = cc.new_vec_s("l");
            a64::Vec right = cc.new_vec_s("r");
            lc.LoadFloat(asBC_SWORDARG0(ip), left);
            if (inst.op == asBC_CMPf) {
                lc.LoadFloat(asBC_SWORDARG1(ip), right);
            } else {
                cc.ldr(right, cc.new_uint32_const(ConstPoolScope::kLocal, asBC_DWORDARG(ip)));
            }
            cc.fcmp(left, right);
        }

        if (ctx.fa.peephole.cmpFusions[index].branchDelta != 0) {
            return EmitFusedBranchAfterFloatCmp(ctx, index) ? EmitStatus::Success : EmitStatus::Error;
        }

        // Branchless AS semantics: == -> 0, < (N=1) -> -1, > or NaN -> +1
        a64::Gp res = cc.new_gp32("fcmp");
        cc.cset(res, CondCode::kNE);
        cc.cneg(res, res, CondCode::kMI);
        Store32(cc, ctx.regs, bc::kRegValueRegister, res);
        return EmitStatus::Success;
    }

    case asBC_TZ:
    case asBC_TNZ:
    case asBC_TS:
    case asBC_TNS:
    case asBC_TP:
    case asBC_TNP: {
        a64::Gp v = cc.new_gp32("tv");
        Load32(cc, ctx.regs, bc::kRegValueRegister, v);
        cc.cmp(v, 0);
        CondCode cond = CondCode::kEQ;
        switch (inst.op) {
        case asBC_TNZ: cond = CondCode::kNE; break;
        case asBC_TS:  cond = CondCode::kLT; break;
        case asBC_TNS: cond = CondCode::kGE; break;
        case asBC_TP:  cond = CondCode::kGT; break;
        case asBC_TNP: cond = CondCode::kLE; break;
        default: break;
        }
        cc.cset(v, cond);
        Store64(cc, ctx.regs, bc::kRegValueRegister, v.x());
        return EmitStatus::Success;
    }

    case asBC_ClrHi: {
        a64::Gp v = cc.new_gp32("clr");
        Load32(cc, ctx.regs, bc::kRegValueRegister, v);
        cc.uxtb(v, v);
        Store32(cc, ctx.regs, bc::kRegValueRegister, v);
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

        a64::Gp base = cc.new_gp32("powBase");
        a64::Gp absVal = cc.new_gp32("powAbs");
        Label ovf = cc.new_label(), done = cc.new_label();
        lc.Load32(asBC_SWORDARG1(ip), base);
        cc.cmp(base, 0);
        cc.cneg(absVal, base, CondCode::kLT);
        CmpImmU32(cc, absVal, 46340u);
        cc.b_hi(ovf);
        cc.mul(base, base, base);
        lc.Store32(asBC_SWORDARG0(ip), base);
        cc.b(done);
        cc.bind(ovf);
        if (!ctx.EmitInternalException(index, ip, TXT_POW_OVERFLOW)) return EmitStatus::Error;
        cc.bind(done);
        return EmitStatus::Success;
    }

    default:
        return EmitStatus::Unhandled;
    }
}

} // namespace asjit::codegen::a64be
