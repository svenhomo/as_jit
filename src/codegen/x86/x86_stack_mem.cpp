#include "codegen/x86/x86_emit_context.h"
#include "codegen/x86/x86_local_cache.h"

#include <as_texts.h>

namespace asjit::codegen::x86be {

namespace {

int32_t PushBytesOf(const X86EmitContext& ctx, size_t idx) noexcept {
    const auto op = ctx.fa.decoded.instructions[idx].op;
    switch (op) {
    case asBC_PshC4:
    case asBC_PshV4:
    case asBC_TYPEID:
    case asBC_PshG4:
        return 4;
    case asBC_PshC8:
    case asBC_PshV8:
        return 8;
    case asBC_PshVPtr:
        return (ctx.fa.peephole.refCopySpan[idx] == 0) ? static_cast<int32_t>(bc::kPtrSize) : 0;
    case asBC_PGA:
    case asBC_OBJTYPE:
    case asBC_FuncPtr:
    case asBC_VAR:
    case asBC_PSF:
    case asBC_PshGPtr:
    case asBC_PshNull:
        return static_cast<int32_t>(bc::kPtrSize);
    default:
        return 0;
    }
}

} // namespace

size_t EmitCoalescedPushes(X86EmitContext& ctx, size_t index) {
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
    x86::Gp sp = cc.new_gp_ptr("csp");
    ctx.LoadSp(sp);
    cc.sub(sp, totalBytes);
    ctx.StoreSp(sp);

    // First push sits at highest offset (sp + totalBytes - b0); last push at [sp + 0].
    int32_t cursor = totalBytes;
    for (size_t k = 0; k < count; ++k) {
        const size_t cur = index + k;
        const asDWORD* ip = ctx.fa.decoded.IpOf(cur);
        const auto op = insns[cur].op;
        const int32_t b = PushBytesOf(ctx, cur);
        cursor -= b;
        switch (op) {
        case asBC_PshC4:
        case asBC_TYPEID:
            cc.mov(x86::dword_ptr(sp, cursor), Imm(static_cast<int32_t>(asBC_DWORDARG(ip))));
            break;
        case asBC_PshV4: {
            if (const auto* r = lc.TryGp32(asBC_SWORDARG0(ip))) {
                cc.mov(x86::dword_ptr(sp, cursor), *r);
            } else {
                x86::Gp v = cc.new_gp32("pv");
                lc.Load32(asBC_SWORDARG0(ip), v);
                cc.mov(x86::dword_ptr(sp, cursor), v);
            }
            break;
        }
        case asBC_PshV8: {
            if constexpr (kIs64) {
                x86::Gp v = cc.new_gp64("pv64");
                lc.Load64Gp(asBC_SWORDARG0(ip), v);
                cc.mov(x86::qword_ptr(sp, cursor), v);
            } else {
                x86::Gp lo = cc.new_gp32("plo"), hi = cc.new_gp32("phi");
                lc.Load64Split(asBC_SWORDARG0(ip), lo, hi);
                cc.mov(x86::dword_ptr(sp, cursor), lo);
                cc.mov(x86::dword_ptr(sp, cursor + 4), hi);
            }
            break;
        }
        case asBC_PshC8: {
            const asQWORD imm = asBC_QWORDARG(ip);
            if constexpr (kIs64) {
                x86::Gp v = cc.new_gp64("pimm64");
                cc.mov(v, Imm(static_cast<int64_t>(imm)));
                cc.mov(x86::qword_ptr(sp, cursor), v);
            } else {
                cc.mov(x86::dword_ptr(sp, cursor), Imm(static_cast<int32_t>(static_cast<asDWORD>(imm))));
                cc.mov(x86::dword_ptr(sp, cursor + 4), Imm(static_cast<int32_t>(static_cast<asDWORD>(imm >> 32))));
            }
            break;
        }
        case asBC_PshVPtr: {
            x86::Gp v = cc.new_gp_ptr("pvptr");
            lc.LoadPtr(asBC_SWORDARG0(ip), v);
            cc.mov(ctx.PtrMem(sp, cursor), v);
            break;
        }
        case asBC_PGA:
        case asBC_OBJTYPE:
        case asBC_FuncPtr:
            ctx.StoreImmPtr(ctx.PtrMem(sp, cursor), reinterpret_cast<const void*>(asBC_PTRARG(ip)));
            break;
        case asBC_VAR:
            cc.mov(ctx.PtrMem(sp, cursor), Imm(static_cast<intptr_t>(asBC_SWORDARG0(ip))));
            break;
        case asBC_PSF: {
            x86::Gp addr = cc.new_gp_ptr("ppsf");
            cc.lea(addr, x86::ptr(ctx.fp, -asBC_SWORDARG0(ip) * 4));
            cc.mov(ctx.PtrMem(sp, cursor), addr);
            break;
        }
        case asBC_PshG4: {
            x86::Gp addr = cc.new_gp_ptr("pg4");
            x86::Gp v = cc.new_gp32("pgv");
            ctx.MovImmPtr(addr, reinterpret_cast<const void*>(asBC_PTRARG(ip)));
            cc.mov(v, x86::dword_ptr(addr));
            cc.mov(x86::dword_ptr(sp, cursor), v);
            break;
        }
        case asBC_PshGPtr: {
            x86::Gp addr = cc.new_gp_ptr("pgPtr");
            x86::Gp v = cc.new_gp_ptr("pgv");
            ctx.MovImmPtr(addr, reinterpret_cast<const void*>(asBC_PTRARG(ip)));
            cc.mov(v, ctx.PtrMem(addr));
            cc.mov(ctx.PtrMem(sp, cursor), v);
            break;
        }
        case asBC_PshNull:
            cc.mov(ctx.PtrMem(sp, cursor), 0);
            break;
        default:
            break;
        }
    }
    return count;
}

EmitStatus EmitStackAndMemory(X86EmitContext& ctx,
                              size_t index,
                              const bc::Instruction& inst,
                              const asDWORD* ip) {
    using namespace asmjit;
    auto& cc = ctx.cc;
    const auto& lc = ctx.locals;

    switch (inst.op) {
    // ---- Stack ops ----
    case asBC_PshC4: {
        x86::Gp sp = cc.new_gp_ptr("sp");
        ctx.LoadSp(sp);
        cc.sub(sp, 4);
        cc.mov(x86::dword_ptr(sp), Imm(static_cast<int32_t>(asBC_DWORDARG(ip))));
        ctx.StoreSp(sp);
        return EmitStatus::Success;
    }
    case asBC_PshV4: {
        x86::Gp sp = cc.new_gp_ptr("sp");
        x86::Gp v = cc.new_gp32("v");
        ctx.LoadSp(sp);
        cc.sub(sp, 4);
        lc.Load32(asBC_SWORDARG0(ip), v);
        cc.mov(x86::dword_ptr(sp), v);
        ctx.StoreSp(sp);
        return EmitStatus::Success;
    }
    case asBC_PshV8: {
        x86::Gp sp = cc.new_gp_ptr("sp");
        ctx.LoadSp(sp);
        cc.sub(sp, 8);
        if constexpr (kIs64) {
            x86::Gp v = cc.new_gp64("v64");
            lc.Load64Gp(asBC_SWORDARG0(ip), v);
            cc.mov(x86::qword_ptr(sp), v);
        } else {
            x86::Gp lo = cc.new_gp32("lo");
            x86::Gp hi = cc.new_gp32("hi");
            lc.Load64Split(asBC_SWORDARG0(ip), lo, hi);
            cc.mov(x86::dword_ptr(sp), lo);
            cc.mov(x86::dword_ptr(sp, 4), hi);
        }
        ctx.StoreSp(sp);
        return EmitStatus::Success;
    }
    case asBC_PshC8: {
        const asQWORD imm = asBC_QWORDARG(ip);
        x86::Gp sp = cc.new_gp_ptr("sp");
        ctx.LoadSp(sp);
        cc.sub(sp, 8);
        if constexpr (kIs64) {
            x86::Gp v = cc.new_gp64("imm64");
            cc.mov(v, Imm(static_cast<int64_t>(imm)));
            cc.mov(x86::qword_ptr(sp), v);
        } else {
            cc.mov(x86::dword_ptr(sp), Imm(static_cast<int32_t>(static_cast<asDWORD>(imm))));
            cc.mov(x86::dword_ptr(sp, 4), Imm(static_cast<int32_t>(static_cast<asDWORD>(imm >> 32))));
        }
        ctx.StoreSp(sp);
        return EmitStatus::Success;
    }
    case asBC_PopPtr: {
        x86::Gp sp = cc.new_gp_ptr("sp");
        ctx.LoadSp(sp);
        cc.add(sp, static_cast<int32_t>(bc::kPtrSize));
        ctx.StoreSp(sp);
        return EmitStatus::Success;
    }
    case asBC_PopRPtr: {
        x86::Gp sp = cc.new_gp_ptr("sp");
        x86::Gp val = cc.new_gp_ptr("val");
        ctx.LoadSp(sp);
        cc.mov(val, ctx.PtrMem(sp));
        cc.add(sp, static_cast<int32_t>(bc::kPtrSize));
        ctx.StoreSp(sp);
        ctx.StoreVrPtr(val);
        return EmitStatus::Success;
    }
    case asBC_PshRPtr: {
        x86::Gp sp = cc.new_gp_ptr("sp");
        x86::Gp val = cc.new_gp_ptr("val");
        ctx.LoadSp(sp);
        cc.sub(sp, static_cast<int32_t>(bc::kPtrSize));
        ctx.LoadVrPtr(val);
        cc.mov(ctx.PtrMem(sp), val);
        ctx.StoreSp(sp);
        return EmitStatus::Success;
    }
    case asBC_PGA:
    case asBC_OBJTYPE:
    case asBC_FuncPtr: {
        x86::Gp sp = cc.new_gp_ptr("sp");
        ctx.LoadSp(sp);
        cc.sub(sp, static_cast<int32_t>(bc::kPtrSize));
        ctx.StoreImmPtr(ctx.PtrMem(sp), reinterpret_cast<const void*>(asBC_PTRARG(ip)));
        ctx.StoreSp(sp);
        return EmitStatus::Success;
    }
    case asBC_TYPEID: {
        x86::Gp sp = cc.new_gp_ptr("sp");
        ctx.LoadSp(sp);
        cc.sub(sp, 4);
        cc.mov(x86::dword_ptr(sp), Imm(static_cast<int32_t>(asBC_DWORDARG(ip))));
        ctx.StoreSp(sp);
        return EmitStatus::Success;
    }
    case asBC_VAR: {
        x86::Gp sp = cc.new_gp_ptr("sp");
        ctx.LoadSp(sp);
        cc.sub(sp, static_cast<int32_t>(bc::kPtrSize));
        cc.mov(ctx.PtrMem(sp), Imm(static_cast<intptr_t>(asBC_SWORDARG0(ip))));
        ctx.StoreSp(sp);
        return EmitStatus::Success;
    }
    case asBC_PSF: {
        x86::Gp sp = cc.new_gp_ptr("sp");
        x86::Gp addr = cc.new_gp_ptr("psf");
        ctx.LoadSp(sp);
        cc.sub(sp, static_cast<int32_t>(bc::kPtrSize));
        cc.lea(addr, x86::ptr(ctx.fp, -asBC_SWORDARG0(ip) * 4));
        cc.mov(ctx.PtrMem(sp), addr);
        ctx.StoreSp(sp);
        return EmitStatus::Success;
    }
    case asBC_PshG4: {
        x86::Gp sp = cc.new_gp_ptr("sp");
        x86::Gp addr = cc.new_gp_ptr("gAddr");
        x86::Gp val = cc.new_gp32("gVal");
        ctx.LoadSp(sp);
        cc.sub(sp, 4);
        ctx.MovImmPtr(addr, reinterpret_cast<const void*>(asBC_PTRARG(ip)));
        cc.mov(val, x86::dword_ptr(addr));
        cc.mov(x86::dword_ptr(sp), val);
        ctx.StoreSp(sp);
        return EmitStatus::Success;
    }
    case asBC_PshGPtr: {
        x86::Gp sp = cc.new_gp_ptr("sp");
        x86::Gp addr = cc.new_gp_ptr("gAddr");
        x86::Gp val = cc.new_gp_ptr("gVal");
        ctx.LoadSp(sp);
        cc.sub(sp, static_cast<int32_t>(bc::kPtrSize));
        ctx.MovImmPtr(addr, reinterpret_cast<const void*>(asBC_PTRARG(ip)));
        cc.mov(val, ctx.PtrMem(addr));
        cc.mov(ctx.PtrMem(sp), val);
        ctx.StoreSp(sp);
        return EmitStatus::Success;
    }
    case asBC_PshNull: {
        x86::Gp sp = cc.new_gp_ptr("sp");
        ctx.LoadSp(sp);
        cc.sub(sp, static_cast<int32_t>(bc::kPtrSize));
        cc.mov(ctx.PtrMem(sp), 0);
        ctx.StoreSp(sp);
        return EmitStatus::Success;
    }
    case asBC_SwapPtr: {
        x86::Gp sp = cc.new_gp_ptr("sp");
        x86::Gp a = cc.new_gp_ptr("a");
        x86::Gp b = cc.new_gp_ptr("b");
        ctx.LoadSp(sp);
        cc.mov(a, ctx.PtrMem(sp, 0));
        cc.mov(b, ctx.PtrMem(sp, static_cast<int32_t>(bc::kPtrSize)));
        cc.mov(ctx.PtrMem(sp, 0), b);
        cc.mov(ctx.PtrMem(sp, static_cast<int32_t>(bc::kPtrSize)), a);
        return EmitStatus::Success;
    }
    case asBC_ADDSi: {
        x86::Gp sp = cc.new_gp_ptr("sp");
        x86::Gp addr = cc.new_gp_ptr("addr");
        Label ok = cc.new_label();
        ctx.LoadSp(sp);
        cc.mov(addr, ctx.PtrMem(sp));
        cc.test(addr, addr);
        cc.jnz(ok);
        if (!ctx.EmitInternalException(index, ip, TXT_NULL_POINTER_ACCESS)) return EmitStatus::Error;
        cc.bind(ok);
        cc.add(addr, asBC_SWORDARG0(ip));
        cc.mov(ctx.PtrMem(sp), addr);
        return EmitStatus::Success;
    }
    case asBC_RDSPtr: {
        x86::Gp sp = cc.new_gp_ptr("sp");
        x86::Gp addr = cc.new_gp_ptr("addr");
        x86::Gp val = cc.new_gp_ptr("val");
        Label ok = cc.new_label();
        ctx.LoadSp(sp);
        cc.mov(addr, ctx.PtrMem(sp));
        cc.test(addr, addr);
        cc.jnz(ok);
        if (!ctx.EmitInternalException(index, ip, TXT_NULL_POINTER_ACCESS)) return EmitStatus::Error;
        cc.bind(ok);
        cc.mov(val, ctx.PtrMem(addr));
        cc.mov(ctx.PtrMem(sp), val);
        return EmitStatus::Success;
    }

    // ---- Local / Global / Register Memory ops ----
    case asBC_SetV1:
    case asBC_SetV2:
    case asBC_SetV4: {
        const int32_t off = asBC_SWORDARG0(ip);
        const int32_t imm = static_cast<int32_t>(asBC_DWORDARG(ip));
        if (const auto* r = lc.TryGp32(off)) {
            if (imm == 0) cc.xor_(*r, *r);
            else          cc.mov(*r, Imm(imm));
            return EmitStatus::Success;
        }
        x86::Gp v = cc.new_gp32("v");
        cc.mov(v, Imm(imm));
        lc.Store32(off, v);
        return EmitStatus::Success;
    }
    case asBC_SetV8: {
        const int32_t off = asBC_SWORDARG0(ip);
        const asQWORD imm = asBC_QWORDARG(ip);
        if constexpr (kIs64) {
            x86::Gp v = cc.new_gp64("v64");
            cc.mov(v, Imm(static_cast<int64_t>(imm)));
            lc.Store64Gp(off, v);
        } else {
            x86::Gp lo = cc.new_gp32("lo");
            x86::Gp hi = cc.new_gp32("hi");
            cc.mov(lo, Imm(static_cast<int32_t>(static_cast<asDWORD>(imm))));
            cc.mov(hi, Imm(static_cast<int32_t>(static_cast<asDWORD>(imm >> 32))));
            lc.Store64Split(off, lo, hi);
        }
        return EmitStatus::Success;
    }
    case asBC_CpyVtoV4: {
        x86::Gp v = cc.new_gp32("v");
        lc.Load32(asBC_SWORDARG1(ip), v);
        lc.Store32(asBC_SWORDARG0(ip), v);
        return EmitStatus::Success;
    }
    case asBC_CpyVtoV8: {
        if constexpr (kIs64) {
            x86::Gp v = cc.new_gp64("v64");
            lc.Load64Gp(asBC_SWORDARG1(ip), v);
            lc.Store64Gp(asBC_SWORDARG0(ip), v);
        } else {
            x86::Gp lo = cc.new_gp32("lo");
            x86::Gp hi = cc.new_gp32("hi");
            lc.Load64Split(asBC_SWORDARG1(ip), lo, hi);
            lc.Store64Split(asBC_SWORDARG0(ip), lo, hi);
        }
        return EmitStatus::Success;
    }
    case asBC_CpyVtoR4: {
        x86::Gp v = cc.new_gp32("v");
        lc.Load32(asBC_SWORDARG0(ip), v);
        ctx.StoreVr32(v);
        return EmitStatus::Success;
    }
    case asBC_CpyVtoR8: {
        if constexpr (kIs64) {
            x86::Gp v = cc.new_gp64("v64");
            lc.Load64Gp(asBC_SWORDARG0(ip), v);
            cc.mov(x86::qword_ptr(ctx.regs, bc::kRegValueRegister), v);
        } else {
            x86::Gp lo = cc.new_gp32("lo");
            x86::Gp hi = cc.new_gp32("hi");
            lc.Load64Split(asBC_SWORDARG0(ip), lo, hi);
            cc.mov(x86::dword_ptr(ctx.regs, bc::kRegValueRegister), lo);
            cc.mov(x86::dword_ptr(ctx.regs, bc::kRegValueRegister + 4), hi);
        }
        return EmitStatus::Success;
    }
    case asBC_CpyRtoV4: {
        x86::Gp v = cc.new_gp32("v");
        ctx.LoadVr32(v);
        lc.Store32(asBC_SWORDARG0(ip), v);
        return EmitStatus::Success;
    }
    case asBC_CpyRtoV8: {
        if constexpr (kIs64) {
            x86::Gp v = cc.new_gp64("v64");
            cc.mov(v, x86::qword_ptr(ctx.regs, bc::kRegValueRegister));
            lc.Store64Gp(asBC_SWORDARG0(ip), v);
        } else {
            x86::Gp lo = cc.new_gp32("lo");
            x86::Gp hi = cc.new_gp32("hi");
            cc.mov(lo, x86::dword_ptr(ctx.regs, bc::kRegValueRegister));
            cc.mov(hi, x86::dword_ptr(ctx.regs, bc::kRegValueRegister + 4));
            lc.Store64Split(asBC_SWORDARG0(ip), lo, hi);
        }
        return EmitStatus::Success;
    }
    case asBC_CpyVtoG4: {
        x86::Gp addr = cc.new_gp_ptr("gAddr");
        x86::Gp v = cc.new_gp32("v");
        lc.Load32(asBC_SWORDARG0(ip), v);
        ctx.MovImmPtr(addr, reinterpret_cast<const void*>(asBC_PTRARG(ip)));
        cc.mov(x86::dword_ptr(addr), v);
        return EmitStatus::Success;
    }
    case asBC_CpyGtoV4: {
        x86::Gp addr = cc.new_gp_ptr("gAddr");
        x86::Gp v = cc.new_gp32("v");
        ctx.MovImmPtr(addr, reinterpret_cast<const void*>(asBC_PTRARG(ip)));
        cc.mov(v, x86::dword_ptr(addr));
        lc.Store32(asBC_SWORDARG0(ip), v);
        return EmitStatus::Success;
    }
    case asBC_SetG4: {
        x86::Gp addr = cc.new_gp_ptr("gAddr");
        ctx.MovImmPtr(addr, reinterpret_cast<const void*>(asBC_PTRARG(ip)));
        cc.mov(x86::dword_ptr(addr), Imm(static_cast<int32_t>(asBC_DWORDARG(ip + AS_PTR_SIZE))));
        return EmitStatus::Success;
    }
    case asBC_LdGRdR4: {
        x86::Gp addr = cc.new_gp_ptr("gAddr");
        x86::Gp v = cc.new_gp32("v");
        ctx.MovImmPtr(addr, reinterpret_cast<const void*>(asBC_PTRARG(ip)));
        ctx.StoreVrPtr(addr);
        cc.mov(v, x86::dword_ptr(addr));
        lc.Store32(asBC_SWORDARG0(ip), v);
        return EmitStatus::Success;
    }
    case asBC_LDG: {
        ctx.StoreImmPtr(ctx.PtrMem(ctx.regs, bc::kRegValueRegister),
                        reinterpret_cast<const void*>(asBC_PTRARG(ip)));
        return EmitStatus::Success;
    }
    case asBC_LDV: {
        x86::Gp addr = cc.new_gp_ptr("ldv");
        cc.lea(addr, x86::ptr(ctx.fp, -asBC_SWORDARG0(ip) * 4));
        ctx.StoreVrPtr(addr);
        return EmitStatus::Success;
    }
    case asBC_ClrVPtr: {
        cc.mov(ctx.PtrMem(ctx.fp, -asBC_SWORDARG0(ip) * 4), 0);
        return EmitStatus::Success;
    }
    case asBC_WRTV1:
    case asBC_WRTV2:
    case asBC_WRTV4: {
        x86::Gp addr = cc.new_gp_ptr("addr");
        x86::Gp v = cc.new_gp32("v");
        ctx.LoadVrPtr(addr);
        lc.Load32(asBC_SWORDARG0(ip), v);
        if (inst.op == asBC_WRTV1)      cc.mov(x86::byte_ptr(addr), v.r8());
        else if (inst.op == asBC_WRTV2) cc.mov(x86::word_ptr(addr), v.r16());
        else                            cc.mov(x86::dword_ptr(addr), v);
        return EmitStatus::Success;
    }
    case asBC_WRTV8: {
        x86::Gp addr = cc.new_gp_ptr("addr");
        ctx.LoadVrPtr(addr);
        if constexpr (kIs64) {
            x86::Gp v = cc.new_gp64("v64");
            lc.Load64Gp(asBC_SWORDARG0(ip), v);
            cc.mov(x86::qword_ptr(addr), v);
        } else {
            x86::Gp lo = cc.new_gp32("lo");
            x86::Gp hi = cc.new_gp32("hi");
            lc.Load64Split(asBC_SWORDARG0(ip), lo, hi);
            cc.mov(x86::dword_ptr(addr), lo);
            cc.mov(x86::dword_ptr(addr, 4), hi);
        }
        return EmitStatus::Success;
    }
    case asBC_RDR1:
    case asBC_RDR2:
    case asBC_RDR4: {
        x86::Gp addr = cc.new_gp_ptr("addr");
        x86::Gp v = cc.new_gp32("v");
        ctx.LoadVrPtr(addr);
        if (inst.op == asBC_RDR1)      cc.movzx(v, x86::byte_ptr(addr));
        else if (inst.op == asBC_RDR2) cc.movzx(v, x86::word_ptr(addr));
        else                           cc.mov(v, x86::dword_ptr(addr));
        lc.Store32(asBC_SWORDARG0(ip), v);
        return EmitStatus::Success;
    }
    case asBC_RDR8: {
        x86::Gp addr = cc.new_gp_ptr("addr");
        ctx.LoadVrPtr(addr);
        if constexpr (kIs64) {
            x86::Gp v = cc.new_gp64("v64");
            cc.mov(v, x86::qword_ptr(addr));
            lc.Store64Gp(asBC_SWORDARG0(ip), v);
        } else {
            x86::Gp lo = cc.new_gp32("lo");
            x86::Gp hi = cc.new_gp32("hi");
            cc.mov(lo, x86::dword_ptr(addr));
            cc.mov(hi, x86::dword_ptr(addr, 4));
            lc.Store64Split(asBC_SWORDARG0(ip), lo, hi);
        }
        return EmitStatus::Success;
    }
    case asBC_LoadVObjR: {
        x86::Gp addr = cc.new_gp_ptr("vobj");
        cc.lea(addr, x86::ptr(ctx.fp, -asBC_SWORDARG0(ip) * 4 + asBC_SWORDARG1(ip)));
        ctx.StoreVrPtr(addr);
        return EmitStatus::Success;
    }
    case asBC_LoadThisR:
    case asBC_LoadRObjR: {
        const int32_t objOff  = (inst.op == asBC_LoadThisR) ? 0 : asBC_SWORDARG0(ip);
        const int32_t propOff = (inst.op == asBC_LoadThisR) ? asBC_SWORDARG0(ip) : asBC_SWORDARG1(ip);
        x86::Gp addr = cc.new_gp_ptr("objAddr");
        Label ok = cc.new_label();
        cc.mov(addr, ctx.PtrMem(ctx.fp, -objOff * 4));
        cc.test(addr, addr);
        cc.jnz(ok);
        if (!ctx.EmitInternalException(index, ip, TXT_NULL_POINTER_ACCESS)) return EmitStatus::Error;
        cc.bind(ok);
        if (propOff != 0) cc.add(addr, propOff);
        ctx.StoreVrPtr(addr);
        return EmitStatus::Success;
    }
    case asBC_ChkNullV: {
        x86::Gp v = cc.new_gp_ptr("chk");
        Label ok = cc.new_label();
        cc.mov(v, ctx.PtrMem(ctx.fp, -asBC_SWORDARG0(ip) * 4));
        cc.test(v, v);
        cc.jnz(ok);
        if (!ctx.EmitInternalException(index, ip, TXT_NULL_POINTER_ACCESS)) return EmitStatus::Error;
        cc.bind(ok);
        return EmitStatus::Success;
    }
    case asBC_INCi:
    case asBC_DECi: {
        x86::Gp addr = cc.new_gp_ptr("addr");
        ctx.LoadVrPtr(addr);
        if (inst.op == asBC_INCi) cc.inc(x86::dword_ptr(addr));
        else                      cc.dec(x86::dword_ptr(addr));
        return EmitStatus::Success;
    }
    case asBC_INCi8:
    case asBC_DECi8: {
        x86::Gp addr = cc.new_gp_ptr("addr");
        ctx.LoadVrPtr(addr);
        if (inst.op == asBC_INCi8) cc.inc(x86::byte_ptr(addr));
        else                       cc.dec(x86::byte_ptr(addr));
        return EmitStatus::Success;
    }
    case asBC_INCi16:
    case asBC_DECi16: {
        x86::Gp addr = cc.new_gp_ptr("addr");
        ctx.LoadVrPtr(addr);
        if (inst.op == asBC_INCi16) cc.inc(x86::word_ptr(addr));
        else                        cc.dec(x86::word_ptr(addr));
        return EmitStatus::Success;
    }
    case asBC_INCi64:
    case asBC_DECi64: {
        x86::Gp addr = cc.new_gp_ptr("addr");
        ctx.LoadVrPtr(addr);
        if constexpr (kIs64) {
            if (inst.op == asBC_INCi64) cc.inc(x86::qword_ptr(addr));
            else                        cc.dec(x86::qword_ptr(addr));
        } else {
            x86::Gp lo = cc.new_gp32("lo");
            x86::Gp hi = cc.new_gp32("hi");
            cc.mov(lo, x86::dword_ptr(addr));
            cc.mov(hi, x86::dword_ptr(addr, 4));
            if (inst.op == asBC_INCi64) { cc.add(lo, 1); cc.adc(hi, 0); }
            else                        { cc.sub(lo, 1); cc.sbb(hi, 0); }
            cc.mov(x86::dword_ptr(addr), lo);
            cc.mov(x86::dword_ptr(addr, 4), hi);
        }
        return EmitStatus::Success;
    }
    case asBC_INCf:
    case asBC_DECf: {
        x86::Gp addr = cc.new_gp_ptr("addr");
        x86::Vec val = cc.new_xmm_ss("fval");
        const x86::Mem one = cc.new_float_const(ConstPoolScope::kLocal, 1.0f);
        ctx.LoadVrPtr(addr);
        if (ctx.UseAvx()) {
            cc.vmovss(val, x86::dword_ptr(addr));
            if (inst.op == asBC_INCf) cc.vaddss(val, val, one);
            else                      cc.vsubss(val, val, one);
            cc.vmovss(x86::dword_ptr(addr), val);
        } else {
            cc.movss(val, x86::dword_ptr(addr));
            if (inst.op == asBC_INCf) cc.addss(val, one);
            else                      cc.subss(val, one);
            cc.movss(x86::dword_ptr(addr), val);
        }
        return EmitStatus::Success;
    }
    case asBC_INCd:
    case asBC_DECd: {
        x86::Gp addr = cc.new_gp_ptr("addr");
        x86::Vec val = cc.new_xmm_sd("dval");
        const x86::Mem one = cc.new_double_const(ConstPoolScope::kLocal, 1.0);
        ctx.LoadVrPtr(addr);
        if (ctx.UseAvx()) {
            cc.vmovsd(val, x86::qword_ptr(addr));
            if (inst.op == asBC_INCd) cc.vaddsd(val, val, one);
            else                      cc.vsubsd(val, val, one);
            cc.vmovsd(x86::qword_ptr(addr), val);
        } else {
            cc.movsd(val, x86::qword_ptr(addr));
            if (inst.op == asBC_INCd) cc.addsd(val, one);
            else                      cc.subsd(val, one);
            cc.movsd(x86::qword_ptr(addr), val);
        }
        return EmitStatus::Success;
    }
    case asBC_sbTOi:
    case asBC_ubTOi:
    case asBC_swTOi:
    case asBC_uwTOi:
    case asBC_iTOb:
    case asBC_iTOw: {
        const int32_t off = asBC_SWORDARG0(ip);
        x86::Gp v = cc.new_gp32("v");
        lc.Load32(off, v);
        if (inst.op == asBC_sbTOi)      cc.movsx(v, v.r8());
        else if (inst.op == asBC_swTOi) cc.movsx(v, v.r16());
        else if (inst.op == asBC_ubTOi || inst.op == asBC_iTOb) cc.movzx(v, v.r8());
        else                            cc.movzx(v, v.r16());
        lc.Store32(off, v);
        return EmitStatus::Success;
    }
    default:
        return EmitStatus::Unhandled;
    }
}

} // namespace asjit::codegen::x86be
