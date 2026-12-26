#include "codegen/arm64/a64_emit_context.h"
#include "codegen/arm64/a64_local_cache.h"

#include <as_texts.h>

namespace asjit::codegen::a64be {

namespace {

int32_t PushBytesOf(const A64EmitContext& ctx, size_t idx) noexcept {
    const auto op = ctx.fa.decoded.instructions[idx].op;
    switch (op) {
    case asBC_PshC4:
    case asBC_PshV4:
    case asBC_TYPEID:
    case asBC_PshG4:
        return 4;
    case asBC_PshC8:
    case asBC_PshV8:
    case asBC_PGA:
    case asBC_OBJTYPE:
    case asBC_FuncPtr:
    case asBC_VAR:
    case asBC_PSF:
    case asBC_PshGPtr:
    case asBC_PshNull:
        return 8;
    case asBC_PshVPtr:
        return (ctx.fa.peephole.refCopySpan[idx] == 0) ? 8 : 0;
    default:
        return 0;
    }
}

} // namespace

size_t EmitCoalescedPushes(A64EmitContext& ctx, size_t index) {
    using namespace asmjit;
    const auto& insns = ctx.fa.decoded.instructions;
    const size_t n = insns.size();
    const int32_t firstBytes = PushBytesOf(ctx, index);
    if (firstBytes == 0) return 0;

    int32_t totalBytes = firstBytes;
    size_t count = 1;
    while (index + count < n && count < 12) {
        const size_t cur = index + count;
        if (ctx.fa.cfg.needsLabel[cur] || ctx.fa.peephole.refCopySkip[cur] ||
            ctx.fa.peephole.skipByCmpFusion[cur]) {
            break;
        }
        const int32_t b = PushBytesOf(ctx, cur);
        if (b == 0) break;
        totalBytes += b;
        ++count;
    }
    if (count < 2) return 0;

    auto& cc = ctx.cc;
    const auto& lc = ctx.locals;
    a64::Gp sp = cc.new_gp64("csp");
    ctx.LoadSp(sp);
    SubImm64(cc, sp, sp, totalBytes);
    ctx.StoreSp(sp);

    int32_t cursor = totalBytes;
    for (size_t k = 0; k < count; ++k) {
        const size_t cur = index + k;
        const asDWORD* ip = ctx.fa.decoded.IpOf(cur);
        const auto op = insns[cur].op;
        const int32_t b = PushBytesOf(ctx, cur);
        cursor -= b;
        switch (op) {
        case asBC_PshC4:
        case asBC_TYPEID: {
            a64::Gp v = cc.new_gp32("pimm");
            cc.mov(v, Imm(static_cast<uint32_t>(asBC_DWORDARG(ip))));
            Store32(cc, sp, cursor, v);
            break;
        }
        case asBC_PshV4: {
            if (const auto* r = lc.TryGp32(asBC_SWORDARG0(ip))) {
                Store32(cc, sp, cursor, *r);
            } else {
                a64::Gp v = cc.new_gp32("pv");
                lc.Load32(asBC_SWORDARG0(ip), v);
                Store32(cc, sp, cursor, v);
            }
            break;
        }
        case asBC_PshV8: {
            a64::Gp v = cc.new_gp64("pv64");
            lc.Load64Gp(asBC_SWORDARG0(ip), v);
            Store64(cc, sp, cursor, v);
            break;
        }
        case asBC_PshC8: {
            a64::Gp v = cc.new_gp64("pimm64");
            cc.mov(v, Imm(static_cast<int64_t>(asBC_QWORDARG(ip))));
            Store64(cc, sp, cursor, v);
            break;
        }
        case asBC_PshVPtr: {
            a64::Gp v = cc.new_gp64("pvptr");
            lc.LoadPtr(asBC_SWORDARG0(ip), v);
            Store64(cc, sp, cursor, v);
            break;
        }
        case asBC_PGA:
        case asBC_OBJTYPE:
        case asBC_FuncPtr:
            StoreImmPtr(cc, sp, cursor, reinterpret_cast<const void*>(asBC_PTRARG(ip)));
            break;
        case asBC_VAR: {
            a64::Gp v = cc.new_gp64("pvar");
            cc.mov(v, Imm(static_cast<int64_t>(asBC_SWORDARG0(ip))));
            Store64(cc, sp, cursor, v);
            break;
        }
        case asBC_PSF: {
            a64::Gp addr = cc.new_gp64("ppsf");
            LeaFrame(cc, addr, ctx.fp, asBC_SWORDARG0(ip));
            Store64(cc, sp, cursor, addr);
            break;
        }
        case asBC_PshG4: {
            a64::Gp addr = cc.new_gp64("pg4");
            a64::Gp v = cc.new_gp32("pgv");
            MovImmPtr(cc, addr, reinterpret_cast<const void*>(asBC_PTRARG(ip)));
            cc.ldr(v, a64::ptr(addr));
            Store32(cc, sp, cursor, v);
            break;
        }
        case asBC_PshGPtr: {
            a64::Gp addr = cc.new_gp64("pgPtr");
            a64::Gp v = cc.new_gp64("pgv");
            MovImmPtr(cc, addr, reinterpret_cast<const void*>(asBC_PTRARG(ip)));
            cc.ldr(v, a64::ptr(addr));
            Store64(cc, sp, cursor, v);
            break;
        }
        case asBC_PshNull:
            StoreZero64(cc, sp, cursor);
            break;
        default:
            break;
        }
    }
    return count;
}

EmitStatus EmitStackAndMemory(A64EmitContext& ctx,
                              size_t index,
                              const bc::Instruction& inst,
                              const asDWORD* ip) {
    using namespace asmjit;
    auto& cc = ctx.cc;
    const auto& lc = ctx.locals;

    switch (inst.op) {
    // ---- Stack ops ----
    case asBC_PshC4: {
        a64::Gp sp = cc.new_gp64("sp");
        a64::Gp v = cc.new_gp32("imm");
        ctx.LoadSp(sp);
        cc.sub(sp, sp, 4);
        cc.mov(v, Imm(static_cast<uint32_t>(asBC_DWORDARG(ip))));
        cc.str(v, a64::ptr(sp));
        ctx.StoreSp(sp);
        return EmitStatus::Success;
    }
    case asBC_PshV4: {
        a64::Gp sp = cc.new_gp64("sp");
        a64::Gp v = cc.new_gp32("v");
        ctx.LoadSp(sp);
        cc.sub(sp, sp, 4);
        lc.Load32(asBC_SWORDARG0(ip), v);
        cc.str(v, a64::ptr(sp));
        ctx.StoreSp(sp);
        return EmitStatus::Success;
    }
    case asBC_PshV8: {
        a64::Gp sp = cc.new_gp64("sp");
        a64::Gp v = cc.new_gp64("v64");
        ctx.LoadSp(sp);
        cc.sub(sp, sp, 8);
        lc.Load64Gp(asBC_SWORDARG0(ip), v);
        cc.str(v, a64::ptr(sp));
        ctx.StoreSp(sp);
        return EmitStatus::Success;
    }
    case asBC_PshC8: {
        a64::Gp sp = cc.new_gp64("sp");
        a64::Gp v = cc.new_gp64("imm64");
        ctx.LoadSp(sp);
        cc.sub(sp, sp, 8);
        cc.mov(v, Imm(static_cast<int64_t>(asBC_QWORDARG(ip))));
        cc.str(v, a64::ptr(sp));
        ctx.StoreSp(sp);
        return EmitStatus::Success;
    }
    case asBC_PopPtr: {
        a64::Gp sp = cc.new_gp64("sp");
        ctx.LoadSp(sp);
        cc.add(sp, sp, 8);
        ctx.StoreSp(sp);
        return EmitStatus::Success;
    }
    case asBC_PopRPtr: {
        a64::Gp sp = cc.new_gp64("sp");
        a64::Gp val = cc.new_gp64("val");
        ctx.LoadSp(sp);
        cc.ldr(val, a64::ptr(sp));
        cc.add(sp, sp, 8);
        ctx.StoreSp(sp);
        ctx.StoreVrPtr(val);
        return EmitStatus::Success;
    }
    case asBC_PshRPtr: {
        a64::Gp sp = cc.new_gp64("sp");
        a64::Gp val = cc.new_gp64("val");
        ctx.LoadSp(sp);
        cc.sub(sp, sp, 8);
        ctx.LoadVrPtr(val);
        cc.str(val, a64::ptr(sp));
        ctx.StoreSp(sp);
        return EmitStatus::Success;
    }
    case asBC_PGA:
    case asBC_OBJTYPE:
    case asBC_FuncPtr: {
        a64::Gp sp = cc.new_gp64("sp");
        ctx.LoadSp(sp);
        cc.sub(sp, sp, 8);
        StoreImmPtr(cc, sp, 0, reinterpret_cast<const void*>(asBC_PTRARG(ip)));
        ctx.StoreSp(sp);
        return EmitStatus::Success;
    }
    case asBC_TYPEID: {
        a64::Gp sp = cc.new_gp64("sp");
        a64::Gp v = cc.new_gp32("tid");
        ctx.LoadSp(sp);
        cc.sub(sp, sp, 4);
        cc.mov(v, Imm(static_cast<uint32_t>(asBC_DWORDARG(ip))));
        cc.str(v, a64::ptr(sp));
        ctx.StoreSp(sp);
        return EmitStatus::Success;
    }
    case asBC_VAR: {
        a64::Gp sp = cc.new_gp64("sp");
        a64::Gp v = cc.new_gp64("varOff");
        ctx.LoadSp(sp);
        cc.sub(sp, sp, 8);
        cc.mov(v, Imm(static_cast<int64_t>(asBC_SWORDARG0(ip))));
        cc.str(v, a64::ptr(sp));
        ctx.StoreSp(sp);
        return EmitStatus::Success;
    }
    case asBC_PSF: {
        a64::Gp sp = cc.new_gp64("sp");
        a64::Gp addr = cc.new_gp64("psf");
        ctx.LoadSp(sp);
        cc.sub(sp, sp, 8);
        LeaFrame(cc, addr, ctx.fp, asBC_SWORDARG0(ip));
        cc.str(addr, a64::ptr(sp));
        ctx.StoreSp(sp);
        return EmitStatus::Success;
    }
    case asBC_PshG4: {
        a64::Gp sp = cc.new_gp64("sp");
        a64::Gp addr = cc.new_gp64("gAddr");
        a64::Gp val = cc.new_gp32("gVal");
        ctx.LoadSp(sp);
        cc.sub(sp, sp, 4);
        MovImmPtr(cc, addr, reinterpret_cast<const void*>(asBC_PTRARG(ip)));
        cc.ldr(val, a64::ptr(addr));
        cc.str(val, a64::ptr(sp));
        ctx.StoreSp(sp);
        return EmitStatus::Success;
    }
    case asBC_PshGPtr: {
        a64::Gp sp = cc.new_gp64("sp");
        a64::Gp addr = cc.new_gp64("gAddr");
        a64::Gp val = cc.new_gp64("gVal");
        ctx.LoadSp(sp);
        cc.sub(sp, sp, 8);
        MovImmPtr(cc, addr, reinterpret_cast<const void*>(asBC_PTRARG(ip)));
        cc.ldr(val, a64::ptr(addr));
        cc.str(val, a64::ptr(sp));
        ctx.StoreSp(sp);
        return EmitStatus::Success;
    }
    case asBC_PshNull: {
        a64::Gp sp = cc.new_gp64("sp");
        ctx.LoadSp(sp);
        cc.sub(sp, sp, 8);
        cc.str(a64::xzr, a64::ptr(sp));
        ctx.StoreSp(sp);
        return EmitStatus::Success;
    }
    case asBC_SwapPtr: {
        a64::Gp sp = cc.new_gp64("sp");
        a64::Gp a = cc.new_gp64("a");
        a64::Gp b = cc.new_gp64("b");
        ctx.LoadSp(sp);
        cc.ldr(a, a64::ptr(sp, 0));
        cc.ldr(b, a64::ptr(sp, 8));
        cc.str(b, a64::ptr(sp, 0));
        cc.str(a, a64::ptr(sp, 8));
        return EmitStatus::Success;
    }
    case asBC_ADDSi: {
        a64::Gp sp = cc.new_gp64("sp");
        a64::Gp addr = cc.new_gp64("addr");
        Label ok = cc.new_label();
        ctx.LoadSp(sp);
        cc.ldr(addr, a64::ptr(sp));
        cc.cbnz(addr, ok);
        if (!ctx.EmitInternalException(index, ip, TXT_NULL_POINTER_ACCESS)) return EmitStatus::Error;
        cc.bind(ok);
        AddImm64(cc, addr, addr, asBC_SWORDARG0(ip));
        cc.str(addr, a64::ptr(sp));
        return EmitStatus::Success;
    }
    case asBC_RDSPtr: {
        a64::Gp sp = cc.new_gp64("sp");
        a64::Gp addr = cc.new_gp64("addr");
        a64::Gp val = cc.new_gp64("val");
        Label ok = cc.new_label();
        ctx.LoadSp(sp);
        cc.ldr(addr, a64::ptr(sp));
        cc.cbnz(addr, ok);
        if (!ctx.EmitInternalException(index, ip, TXT_NULL_POINTER_ACCESS)) return EmitStatus::Error;
        cc.bind(ok);
        cc.ldr(val, a64::ptr(addr));
        cc.str(val, a64::ptr(sp));
        return EmitStatus::Success;
    }

    // ---- Local / Global / Register Memory ops ----
    case asBC_SetV1:
    case asBC_SetV2:
    case asBC_SetV4: {
        const int32_t off = asBC_SWORDARG0(ip);
        const uint32_t imm = static_cast<uint32_t>(asBC_DWORDARG(ip));
        if (const auto* r = lc.TryGp32(off)) {
            cc.mov(*r, Imm(imm));
            return EmitStatus::Success;
        }
        a64::Gp v = cc.new_gp32("v");
        cc.mov(v, Imm(imm));
        lc.Store32(off, v);
        return EmitStatus::Success;
    }
    case asBC_SetV8: {
        a64::Gp v = cc.new_gp64("v64");
        cc.mov(v, Imm(static_cast<int64_t>(asBC_QWORDARG(ip))));
        lc.Store64Gp(asBC_SWORDARG0(ip), v);
        return EmitStatus::Success;
    }
    case asBC_CpyVtoV4: {
        a64::Gp v = cc.new_gp32("v");
        lc.Load32(asBC_SWORDARG1(ip), v);
        lc.Store32(asBC_SWORDARG0(ip), v);
        return EmitStatus::Success;
    }
    case asBC_CpyVtoV8: {
        a64::Gp v = cc.new_gp64("v64");
        lc.Load64Gp(asBC_SWORDARG1(ip), v);
        lc.Store64Gp(asBC_SWORDARG0(ip), v);
        return EmitStatus::Success;
    }
    case asBC_CpyVtoR4: {
        a64::Gp v = cc.new_gp32("v");
        lc.Load32(asBC_SWORDARG0(ip), v);
        ctx.StoreVr32(v);
        return EmitStatus::Success;
    }
    case asBC_CpyVtoR8: {
        a64::Gp v = cc.new_gp64("v64");
        lc.Load64Gp(asBC_SWORDARG0(ip), v);
        Store64(cc, ctx.regs, bc::kRegValueRegister, v);
        return EmitStatus::Success;
    }
    case asBC_CpyRtoV4: {
        a64::Gp v = cc.new_gp32("v");
        ctx.LoadVr32(v);
        lc.Store32(asBC_SWORDARG0(ip), v);
        return EmitStatus::Success;
    }
    case asBC_CpyRtoV8: {
        a64::Gp v = cc.new_gp64("v64");
        Load64(cc, ctx.regs, bc::kRegValueRegister, v);
        lc.Store64Gp(asBC_SWORDARG0(ip), v);
        return EmitStatus::Success;
    }
    case asBC_CpyVtoG4: {
        a64::Gp addr = cc.new_gp64("gAddr");
        a64::Gp v = cc.new_gp32("v");
        lc.Load32(asBC_SWORDARG0(ip), v);
        MovImmPtr(cc, addr, reinterpret_cast<const void*>(asBC_PTRARG(ip)));
        cc.str(v, a64::ptr(addr));
        return EmitStatus::Success;
    }
    case asBC_CpyGtoV4: {
        a64::Gp addr = cc.new_gp64("gAddr");
        a64::Gp v = cc.new_gp32("v");
        MovImmPtr(cc, addr, reinterpret_cast<const void*>(asBC_PTRARG(ip)));
        cc.ldr(v, a64::ptr(addr));
        lc.Store32(asBC_SWORDARG0(ip), v);
        return EmitStatus::Success;
    }
    case asBC_SetG4: {
        a64::Gp addr = cc.new_gp64("gAddr");
        a64::Gp v = cc.new_gp32("v");
        MovImmPtr(cc, addr, reinterpret_cast<const void*>(asBC_PTRARG(ip)));
        cc.mov(v, Imm(static_cast<uint32_t>(asBC_DWORDARG(ip + AS_PTR_SIZE))));
        cc.str(v, a64::ptr(addr));
        return EmitStatus::Success;
    }
    case asBC_LdGRdR4: {
        a64::Gp addr = cc.new_gp64("gAddr");
        a64::Gp v = cc.new_gp32("v");
        MovImmPtr(cc, addr, reinterpret_cast<const void*>(asBC_PTRARG(ip)));
        ctx.StoreVrPtr(addr);
        cc.ldr(v, a64::ptr(addr));
        lc.Store32(asBC_SWORDARG0(ip), v);
        return EmitStatus::Success;
    }
    case asBC_LDG: {
        StoreImmPtr(cc, ctx.regs, bc::kRegValueRegister,
                    reinterpret_cast<const void*>(asBC_PTRARG(ip)));
        return EmitStatus::Success;
    }
    case asBC_LDV: {
        a64::Gp addr = cc.new_gp64("ldv");
        LeaFrame(cc, addr, ctx.fp, asBC_SWORDARG0(ip));
        ctx.StoreVrPtr(addr);
        return EmitStatus::Success;
    }
    case asBC_ClrVPtr: {
        StoreZero64(cc, ctx.fp, -static_cast<int64_t>(asBC_SWORDARG0(ip)) * 4);
        return EmitStatus::Success;
    }
    case asBC_WRTV1:
    case asBC_WRTV2:
    case asBC_WRTV4: {
        a64::Gp addr = cc.new_gp64("addr");
        a64::Gp v = cc.new_gp32("v");
        ctx.LoadVrPtr(addr);
        lc.Load32(asBC_SWORDARG0(ip), v);
        if (inst.op == asBC_WRTV1)      cc.strb(v, a64::ptr(addr));
        else if (inst.op == asBC_WRTV2) cc.strh(v, a64::ptr(addr));
        else                            cc.str(v, a64::ptr(addr));
        return EmitStatus::Success;
    }
    case asBC_WRTV8: {
        a64::Gp addr = cc.new_gp64("addr");
        a64::Gp v = cc.new_gp64("v64");
        ctx.LoadVrPtr(addr);
        lc.Load64Gp(asBC_SWORDARG0(ip), v);
        cc.str(v, a64::ptr(addr));
        return EmitStatus::Success;
    }
    case asBC_RDR1:
    case asBC_RDR2:
    case asBC_RDR4: {
        a64::Gp addr = cc.new_gp64("addr");
        a64::Gp v = cc.new_gp32("v");
        ctx.LoadVrPtr(addr);
        if (inst.op == asBC_RDR1)      cc.ldrb(v, a64::ptr(addr));
        else if (inst.op == asBC_RDR2) cc.ldrh(v, a64::ptr(addr));
        else                           cc.ldr(v, a64::ptr(addr));
        lc.Store32(asBC_SWORDARG0(ip), v);
        return EmitStatus::Success;
    }
    case asBC_RDR8: {
        a64::Gp addr = cc.new_gp64("addr");
        a64::Gp v = cc.new_gp64("v64");
        ctx.LoadVrPtr(addr);
        cc.ldr(v, a64::ptr(addr));
        lc.Store64Gp(asBC_SWORDARG0(ip), v);
        return EmitStatus::Success;
    }
    case asBC_LoadVObjR: {
        a64::Gp addr = cc.new_gp64("vobj");
        AddImm64(cc, addr, ctx.fp,
                 -static_cast<int64_t>(asBC_SWORDARG0(ip)) * 4 + asBC_SWORDARG1(ip));
        ctx.StoreVrPtr(addr);
        return EmitStatus::Success;
    }
    case asBC_LoadThisR:
    case asBC_LoadRObjR: {
        const int32_t objOff  = (inst.op == asBC_LoadThisR) ? 0 : asBC_SWORDARG0(ip);
        const int32_t propOff = (inst.op == asBC_LoadThisR) ? asBC_SWORDARG0(ip) : asBC_SWORDARG1(ip);
        a64::Gp addr = cc.new_gp64("objAddr");
        Label ok = cc.new_label();
        Load64(cc, ctx.fp, -static_cast<int64_t>(objOff) * 4, addr);
        cc.cbnz(addr, ok);
        if (!ctx.EmitInternalException(index, ip, TXT_NULL_POINTER_ACCESS)) return EmitStatus::Error;
        cc.bind(ok);
        if (propOff != 0) AddImm64(cc, addr, addr, propOff);
        ctx.StoreVrPtr(addr);
        return EmitStatus::Success;
    }
    case asBC_ChkNullV: {
        a64::Gp v = cc.new_gp64("chk");
        Label ok = cc.new_label();
        Load64(cc, ctx.fp, -static_cast<int64_t>(asBC_SWORDARG0(ip)) * 4, v);
        cc.cbnz(v, ok);
        if (!ctx.EmitInternalException(index, ip, TXT_NULL_POINTER_ACCESS)) return EmitStatus::Error;
        cc.bind(ok);
        return EmitStatus::Success;
    }
    case asBC_INCi:
    case asBC_DECi: {
        a64::Gp addr = cc.new_gp64("addr");
        a64::Gp v = cc.new_gp32("v");
        ctx.LoadVrPtr(addr);
        cc.ldr(v, a64::ptr(addr));
        if (inst.op == asBC_INCi) cc.add(v, v, 1);
        else                      cc.sub(v, v, 1);
        cc.str(v, a64::ptr(addr));
        return EmitStatus::Success;
    }
    case asBC_INCi8:
    case asBC_DECi8: {
        a64::Gp addr = cc.new_gp64("addr");
        a64::Gp v = cc.new_gp32("v");
        ctx.LoadVrPtr(addr);
        cc.ldrb(v, a64::ptr(addr));
        if (inst.op == asBC_INCi8) cc.add(v, v, 1);
        else                       cc.sub(v, v, 1);
        cc.strb(v, a64::ptr(addr));
        return EmitStatus::Success;
    }
    case asBC_INCi16:
    case asBC_DECi16: {
        a64::Gp addr = cc.new_gp64("addr");
        a64::Gp v = cc.new_gp32("v");
        ctx.LoadVrPtr(addr);
        cc.ldrh(v, a64::ptr(addr));
        if (inst.op == asBC_INCi16) cc.add(v, v, 1);
        else                        cc.sub(v, v, 1);
        cc.strh(v, a64::ptr(addr));
        return EmitStatus::Success;
    }
    case asBC_INCi64:
    case asBC_DECi64: {
        a64::Gp addr = cc.new_gp64("addr");
        a64::Gp v = cc.new_gp64("v64");
        ctx.LoadVrPtr(addr);
        cc.ldr(v, a64::ptr(addr));
        if (inst.op == asBC_INCi64) cc.add(v, v, 1);
        else                        cc.sub(v, v, 1);
        cc.str(v, a64::ptr(addr));
        return EmitStatus::Success;
    }
    case asBC_INCf:
    case asBC_DECf: {
        a64::Gp addr = cc.new_gp64("addr");
        a64::Vec val = cc.new_vec_s("fval");
        a64::Vec one = cc.new_vec_s("fone");
        ctx.LoadVrPtr(addr);
        cc.ldr(val, a64::ptr(addr));
        cc.ldr(one, cc.new_float_const(ConstPoolScope::kLocal, 1.0f));
        if (inst.op == asBC_INCf) cc.fadd(val, val, one);
        else                      cc.fsub(val, val, one);
        cc.str(val, a64::ptr(addr));
        return EmitStatus::Success;
    }
    case asBC_INCd:
    case asBC_DECd: {
        a64::Gp addr = cc.new_gp64("addr");
        a64::Vec val = cc.new_vec_d("dval");
        a64::Vec one = cc.new_vec_d("done");
        ctx.LoadVrPtr(addr);
        cc.ldr(val, a64::ptr(addr));
        cc.ldr(one, cc.new_double_const(ConstPoolScope::kLocal, 1.0));
        if (inst.op == asBC_INCd) cc.fadd(val, val, one);
        else                      cc.fsub(val, val, one);
        cc.str(val, a64::ptr(addr));
        return EmitStatus::Success;
    }
    case asBC_sbTOi:
    case asBC_ubTOi:
    case asBC_swTOi:
    case asBC_uwTOi:
    case asBC_iTOb:
    case asBC_iTOw: {
        const int32_t off = asBC_SWORDARG0(ip);
        a64::Gp v = cc.new_gp32("v");
        lc.Load32(off, v);
        if (inst.op == asBC_sbTOi)      cc.sxtb(v, v);
        else if (inst.op == asBC_swTOi) cc.sxth(v, v);
        else if (inst.op == asBC_ubTOi || inst.op == asBC_iTOb) cc.uxtb(v, v);
        else                            cc.uxth(v, v);
        lc.Store32(off, v);
        return EmitStatus::Success;
    }
    default:
        return EmitStatus::Unhandled;
    }
}

} // namespace asjit::codegen::a64be
