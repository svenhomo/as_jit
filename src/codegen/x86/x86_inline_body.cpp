#include "codegen/x86/x86_emit_context.h"
#include "bytecode/bc_traits.h"
#include "bytecode/helpers/object_helpers.h"

#include <as_scriptfunction.h>

#include <vector>

namespace asjit::codegen::x86be {

bool EmitSimpleConstructorBody(X86EmitContext& ctx, asCScriptFunction* ctor, const asmjit::x86::Gp& frame) {
    using namespace asmjit;
    auto& cc = ctx.cc;

    asUINT len = 0;
    asDWORD* bytecode = ctor->GetByteCode(&len);
    if (!bytecode || len == 0) return false;

    const size_t varSpace = static_cast<size_t>(ctor->scriptData->variableSpace);
    std::vector<x86::Gp> locs(varSpace + 1);
    for (size_t i = 1; i < locs.size(); ++i) {
        locs[i] = cc.new_gp32("ctorLoc");
        cc.xor_(locs[i], locs[i]);
    }

    auto load32 = [&](int32_t off, const x86::Gp& dst) {
        if (off > 0 && static_cast<size_t>(off) < locs.size()) cc.mov(dst, locs[static_cast<size_t>(off)]);
        else cc.mov(dst, x86::dword_ptr(frame, -off * 4));
    };
    auto store32 = [&](int32_t off, const x86::Gp& src) {
        if (off > 0 && static_cast<size_t>(off) < locs.size()) cc.mov(locs[static_cast<size_t>(off)], src);
        else cc.mov(x86::dword_ptr(frame, -off * 4), src);
    };

    x86::Gp addr = cc.new_gp_ptr("ctorAddr");
    for (asUINT off = 0; off < len;) {
        const asDWORD* ip = bytecode + off;
        const auto op = static_cast<asEBCInstr>(*ip & 0xFFu);
        if (op == asBC_RET) return true;
        switch (op) {
        case asBC_JitEntry:
            break;
        case asBC_SetV4: {
            x86::Gp v = cc.new_gp32("ctorImm");
            cc.mov(v, Imm(static_cast<int32_t>(asBC_DWORDARG(ip))));
            store32(asBC_SWORDARG0(ip), v);
            break;
        }
        case asBC_LoadThisR:
            cc.mov(addr, ctx.PtrMem(frame));
            if (const int32_t p = asBC_SWORDARG0(ip); p != 0) cc.add(addr, p);
            break;
        case asBC_WRTV4: {
            x86::Gp v = cc.new_gp32("ctorVal");
            load32(asBC_SWORDARG0(ip), v);
            cc.mov(x86::dword_ptr(addr), v);
            break;
        }
        case asBC_LoadRObjR: {
            const int32_t o = asBC_SWORDARG0(ip);
            cc.mov(addr, ctx.PtrMem(frame, -o * 4));
            if (const int32_t p = asBC_SWORDARG1(ip); p != 0) cc.add(addr, p);
            break;
        }
        case asBC_RDR4: {
            x86::Gp v = cc.new_gp32("ctorRd");
            cc.mov(v, x86::dword_ptr(addr));
            store32(asBC_SWORDARG0(ip), v);
            break;
        }
        case asBC_ADDIi: {
            x86::Gp v = cc.new_gp32("ctorAdd");
            load32(asBC_SWORDARG1(ip), v);
            cc.add(v, asBC_INTARG(ip + 1));
            store32(asBC_SWORDARG0(ip), v);
            break;
        }
        default:
            return false;
        }
        off += static_cast<asUINT>(bc::BcSize(op));
    }
    return false;
}

bool EmitSimpleFactory(X86EmitContext& ctx,
                       asCScriptFunction* factory,
                       const analysis::SimpleFactoryInfo& info,
                       const asDWORD* ip) {
    using namespace asmjit;
    auto& cc = ctx.cc;

    x86::Gp sp = cc.new_gp_ptr("facSp");
    x86::Gp obj = cc.new_gp_ptr("facObj");
    x86::Gp ctorFrame = cc.new_gp_ptr("facFrame");
    ctx.LoadSp(sp);
    ctx.StoreImmPtr(ctx.PtrMem(ctx.regs, bc::kRegProgramPointer), ip);

    InvokeNode* inv = nullptr;
    if (ctx.InvokeNoFlush(Out(inv), Imm(reinterpret_cast<intptr_t>(&bc::helpers::CreateScriptObject)),
                          FuncSignature::build<void*, asSVMRegisters*, asCObjectType*>()) != Error::kOk) {
        return false;
    }
    inv->set_arg(0, ctx.regs);
    inv->set_arg(1, Imm(reinterpret_cast<intptr_t>(info.objectType)));
    inv->set_ret(0, obj);

    cc.mov(ctorFrame, sp);
    cc.sub(ctorFrame, static_cast<int32_t>(bc::kPtrSize));
    cc.mov(ctx.PtrMem(ctorFrame), obj);

    if (!EmitSimpleConstructorBody(ctx, info.constructor, ctorFrame)) {
        return false;
    }

    const int32_t argBytes = factory->GetSpaceNeededForArguments() * 4;
    if (argBytes != 0) cc.add(sp, argBytes);
    ctx.StoreSp(sp);
    cc.mov(ctx.PtrMem(ctx.regs, bc::kRegObjectRegister), obj);
    cc.mov(ctx.PtrMem(ctx.regs, bc::kRegObjectType), 0);
    return true;
}

bool EmitInlineScriptBody(X86EmitContext& ctx,
                          const analysis::InlineBody& body,
                          const asmjit::Label& fastDone) {
    using namespace asmjit;
    auto& cc = ctx.cc;
    asCScriptFunction* target = body.target;
    if (!target || !target->scriptData) return false;

    x86::Gp frame = cc.new_gp_ptr("inlFp");
    ctx.LoadSp(frame);

    // Reserve inline virtual local slots on native stack when variableSpace > 0
    const uint32_t varDwords = target->scriptData->variableSpace;
    x86::Mem localMem;
    x86::Gp localBase;
    if (varDwords > 0) {
        localMem = cc.new_stack(varDwords * 4u, 8);
        localBase = cc.new_gp_ptr("inlLocBase");
        cc.lea(localBase, localMem);
        // Zero local buffer (matches AngelScript initialized slot guarantees)
        for (uint32_t d = 0; d < varDwords; ++d) {
            cc.mov(x86::dword_ptr(localBase, static_cast<int32_t>(d * 4u)), 0);
        }
    }

    auto slotAddr = [&](int32_t off) -> x86::Mem {
        if (off > 0 && static_cast<uint32_t>(off) <= varDwords) {
            return x86::dword_ptr(localBase, static_cast<int32_t>((varDwords - static_cast<uint32_t>(off)) * 4u));
        }
        return x86::dword_ptr(frame, -off * 4);
    };
    auto slotAddr64 = [&](int32_t off) -> x86::Mem {
        if (off > 0 && static_cast<uint32_t>(off) <= varDwords) {
            return x86::qword_ptr(localBase, static_cast<int32_t>((varDwords - static_cast<uint32_t>(off)) * 4u));
        }
        return x86::qword_ptr(frame, -off * 4);
    };
    auto slotAddrPtr = [&](int32_t off) -> x86::Mem {
        return kIs64 ? slotAddr64(off) : slotAddr(off);
    };

    std::vector<Label> lbls(body.instructions.size());
    for (Label& l : lbls) l = cc.new_label();

    const asDWORD* targetBc = target->scriptData->byteCode.AddressOf();
    auto branchTarget = [&](const asDWORD* bIp) -> int32_t {
        const int64_t tOff = static_cast<int64_t>(bIp - targetBc) + 2 + asBC_INTARG(bIp);
        if (tOff < 0 || tOff >= static_cast<int64_t>(body.indexOfOffset.size())) return -1;
        return body.indexOfOffset[static_cast<size_t>(tOff)];
    };

    for (size_t i = 0; i < body.instructions.size(); ++i) {
        cc.bind(lbls[i]);
        const asDWORD* bip = body.instructions[i];
        const auto op = static_cast<asEBCInstr>(*bip & 0xFFu);

        switch (op) {
        case asBC_JitEntry:
        case asBC_SUSPEND:
            break;
        case asBC_SetV1:
        case asBC_SetV2:
        case asBC_SetV4:
            cc.mov(slotAddr(asBC_SWORDARG0(bip)), Imm(static_cast<int32_t>(asBC_DWORDARG(bip))));
            break;
        case asBC_SetV8: {
            const asQWORD imm = asBC_QWORDARG(bip);
            if constexpr (kIs64) {
                x86::Gp v = cc.new_gp64("iv64");
                cc.mov(v, Imm(static_cast<int64_t>(imm)));
                cc.mov(slotAddr64(asBC_SWORDARG0(bip)), v);
            } else {
                const int32_t off = asBC_SWORDARG0(bip);
                cc.mov(slotAddr(off), Imm(static_cast<int32_t>(static_cast<asDWORD>(imm))));
                cc.mov(slotAddr(off - 1), Imm(static_cast<int32_t>(static_cast<asDWORD>(imm >> 32))));
            }
            break;
        }
        case asBC_CpyVtoV4: {
            x86::Gp v = cc.new_gp32("iv");
            cc.mov(v, slotAddr(asBC_SWORDARG1(bip)));
            cc.mov(slotAddr(asBC_SWORDARG0(bip)), v);
            break;
        }
        case asBC_CpyVtoV8: {
            x86::Vec v = cc.new_xmm("iv8");
            cc.movq(v, slotAddr64(asBC_SWORDARG1(bip)));
            cc.movq(slotAddr64(asBC_SWORDARG0(bip)), v);
            break;
        }
        case asBC_CpyVtoR4: {
            x86::Gp v = cc.new_gp32("iv");
            cc.mov(v, slotAddr(asBC_SWORDARG0(bip)));
            cc.mov(x86::dword_ptr(ctx.regs, bc::kRegValueRegister), v);
            break;
        }
        case asBC_CpyVtoR8: {
            x86::Vec v = cc.new_xmm("iv8");
            cc.movq(v, slotAddr64(asBC_SWORDARG0(bip)));
            cc.movq(x86::qword_ptr(ctx.regs, bc::kRegValueRegister), v);
            break;
        }
        case asBC_CpyRtoV4: {
            x86::Gp v = cc.new_gp32("iv");
            cc.mov(v, x86::dword_ptr(ctx.regs, bc::kRegValueRegister));
            cc.mov(slotAddr(asBC_SWORDARG0(bip)), v);
            break;
        }
        case asBC_CpyRtoV8: {
            x86::Vec v = cc.new_xmm("iv8");
            cc.movq(v, x86::qword_ptr(ctx.regs, bc::kRegValueRegister));
            cc.movq(slotAddr64(asBC_SWORDARG0(bip)), v);
            break;
        }
        case asBC_CpyVtoG4: {
            x86::Gp a = cc.new_gp_ptr("ig");
            x86::Gp v = cc.new_gp32("iv");
            cc.mov(v, slotAddr(asBC_SWORDARG0(bip)));
            ctx.MovImmPtr(a, reinterpret_cast<const void*>(asBC_PTRARG(bip)));
            cc.mov(x86::dword_ptr(a), v);
            break;
        }
        case asBC_CpyGtoV4: {
            x86::Gp a = cc.new_gp_ptr("ig");
            x86::Gp v = cc.new_gp32("iv");
            ctx.MovImmPtr(a, reinterpret_cast<const void*>(asBC_PTRARG(bip)));
            cc.mov(v, x86::dword_ptr(a));
            cc.mov(slotAddr(asBC_SWORDARG0(bip)), v);
            break;
        }
        case asBC_LoadThisR:
        case asBC_LoadRObjR: {
            const int32_t o = (op == asBC_LoadThisR) ? 0 : asBC_SWORDARG0(bip);
            const int32_t p = (op == asBC_LoadThisR) ? asBC_SWORDARG0(bip) : asBC_SWORDARG1(bip);
            x86::Gp a = cc.new_gp_ptr("iObj");
            cc.mov(a, slotAddrPtr(o));
            if (p != 0) cc.add(a, p);
            cc.mov(ctx.PtrMem(ctx.regs, bc::kRegValueRegister), a);
            break;
        }
        case asBC_LoadVObjR: {
            x86::Gp a = cc.new_gp_ptr("iVobj");
            cc.lea(a, slotAddr(asBC_SWORDARG0(bip)));
            if (const int32_t p = asBC_SWORDARG1(bip); p != 0) cc.add(a, p);
            cc.mov(ctx.PtrMem(ctx.regs, bc::kRegValueRegister), a);
            break;
        }
        case asBC_RDR4: {
            x86::Gp a = cc.new_gp_ptr("ia"), v = cc.new_gp32("iv");
            cc.mov(a, ctx.PtrMem(ctx.regs, bc::kRegValueRegister));
            cc.mov(v, x86::dword_ptr(a));
            cc.mov(slotAddr(asBC_SWORDARG0(bip)), v);
            break;
        }
        case asBC_RDR8: {
            x86::Gp a = cc.new_gp_ptr("ia");
            x86::Vec v = cc.new_xmm("iv8");
            cc.mov(a, ctx.PtrMem(ctx.regs, bc::kRegValueRegister));
            cc.movq(v, x86::qword_ptr(a));
            cc.movq(slotAddr64(asBC_SWORDARG0(bip)), v);
            break;
        }
        case asBC_WRTV4: {
            x86::Gp a = cc.new_gp_ptr("ia"), v = cc.new_gp32("iv");
            cc.mov(a, ctx.PtrMem(ctx.regs, bc::kRegValueRegister));
            cc.mov(v, slotAddr(asBC_SWORDARG0(bip)));
            cc.mov(x86::dword_ptr(a), v);
            break;
        }
        case asBC_WRTV8: {
            x86::Gp a = cc.new_gp_ptr("ia");
            x86::Vec v = cc.new_xmm("iv8");
            cc.mov(a, ctx.PtrMem(ctx.regs, bc::kRegValueRegister));
            cc.movq(v, slotAddr64(asBC_SWORDARG0(bip)));
            cc.movq(x86::qword_ptr(a), v);
            break;
        }
        case asBC_INCi:
        case asBC_DECi: {
            x86::Gp a = cc.new_gp_ptr("ia");
            cc.mov(a, ctx.PtrMem(ctx.regs, bc::kRegValueRegister));
            if (op == asBC_INCi) cc.inc(x86::dword_ptr(a));
            else                 cc.dec(x86::dword_ptr(a));
            break;
        }
        case asBC_ADDi:
        case asBC_SUBi:
        case asBC_MULi:
        case asBC_BAND:
        case asBC_BOR:
        case asBC_BXOR:
        case asBC_BSLL:
        case asBC_BSRL:
        case asBC_BSRA: {
            x86::Gp x = cc.new_gp32("ix"), y = cc.new_gp32("iy");
            cc.mov(x, slotAddr(asBC_SWORDARG1(bip)));
            cc.mov(y, slotAddr(asBC_SWORDARG2(bip)));
            switch (op) {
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
            cc.mov(slotAddr(asBC_SWORDARG0(bip)), x);
            break;
        }
        case asBC_ADDIi:
        case asBC_SUBIi:
        case asBC_MULIi: {
            x86::Gp x = cc.new_gp32("ix");
            cc.mov(x, slotAddr(asBC_SWORDARG1(bip)));
            const int32_t imm = asBC_INTARG(bip + 1);
            if (op == asBC_ADDIi)      cc.add(x, imm);
            else if (op == asBC_SUBIi) cc.sub(x, imm);
            else                       cc.imul(x, x, imm);
            cc.mov(slotAddr(asBC_SWORDARG0(bip)), x);
            break;
        }
        case asBC_NEGi:
        case asBC_BNOT:
        case asBC_IncVi:
        case asBC_DecVi: {
            x86::Gp x = cc.new_gp32("ix");
            const int32_t o = asBC_SWORDARG0(bip);
            cc.mov(x, slotAddr(o));
            if (op == asBC_NEGi)       cc.neg(x);
            else if (op == asBC_BNOT)  cc.not_(x);
            else if (op == asBC_IncVi) cc.inc(x);
            else                       cc.dec(x);
            cc.mov(slotAddr(o), x);
            break;
        }
        case asBC_NOT: {
            x86::Gp x = cc.new_gp32("ix");
            const int32_t o = asBC_SWORDARG0(bip);
            cc.mov(x, slotAddr(o));
            cc.test(x.r8(), x.r8());
            cc.set(x86::CondCode::kEqual, x.r8());
            cc.movzx(x, x.r8());
            cc.mov(slotAddr(o), x);
            break;
        }
        case asBC_ADDf:
        case asBC_SUBf:
        case asBC_MULf: {
            x86::Vec a = cc.new_xmm_ss("ifa");
            cc.movss(a, slotAddr(asBC_SWORDARG1(bip)));
            if (op == asBC_ADDf)      cc.addss(a, slotAddr(asBC_SWORDARG2(bip)));
            else if (op == asBC_SUBf) cc.subss(a, slotAddr(asBC_SWORDARG2(bip)));
            else                      cc.mulss(a, slotAddr(asBC_SWORDARG2(bip)));
            cc.movss(slotAddr(asBC_SWORDARG0(bip)), a);
            break;
        }
        case asBC_ADDIf:
        case asBC_SUBIf:
        case asBC_MULIf: {
            x86::Vec a = cc.new_xmm_ss("ifa");
            const x86::Mem imm = cc.new_uint32_const(ConstPoolScope::kLocal, asBC_DWORDARG(bip + 1));
            cc.movss(a, slotAddr(asBC_SWORDARG1(bip)));
            if (op == asBC_ADDIf)      cc.addss(a, imm);
            else if (op == asBC_SUBIf) cc.subss(a, imm);
            else                       cc.mulss(a, imm);
            cc.movss(slotAddr(asBC_SWORDARG0(bip)), a);
            break;
        }
        case asBC_ADDd:
        case asBC_SUBd:
        case asBC_MULd: {
            x86::Vec a = cc.new_xmm_sd("ida");
            cc.movsd(a, slotAddr64(asBC_SWORDARG1(bip)));
            if (op == asBC_ADDd)      cc.addsd(a, slotAddr64(asBC_SWORDARG2(bip)));
            else if (op == asBC_SUBd) cc.subsd(a, slotAddr64(asBC_SWORDARG2(bip)));
            else                      cc.mulsd(a, slotAddr64(asBC_SWORDARG2(bip)));
            cc.movsd(slotAddr64(asBC_SWORDARG0(bip)), a);
            break;
        }
        case asBC_iTOf: {
            x86::Vec f = cc.new_xmm_ss("if");
            cc.cvtsi2ss(f, slotAddr(asBC_SWORDARG0(bip)));
            cc.movss(slotAddr(asBC_SWORDARG0(bip)), f);
            break;
        }
        case asBC_fTOi: {
            x86::Gp r = cc.new_gp32("ii");
            cc.cvttss2si(r, slotAddr(asBC_SWORDARG0(bip)));
            cc.mov(slotAddr(asBC_SWORDARG0(bip)), r);
            break;
        }
        case asBC_iTOd: {
            x86::Vec d = cc.new_xmm_sd("id");
            cc.cvtsi2sd(d, slotAddr(asBC_SWORDARG1(bip)));
            cc.movsd(slotAddr64(asBC_SWORDARG0(bip)), d);
            break;
        }
        case asBC_dTOi: {
            x86::Gp r = cc.new_gp32("ii");
            cc.cvttsd2si(r, slotAddr64(asBC_SWORDARG1(bip)));
            cc.mov(slotAddr(asBC_SWORDARG0(bip)), r);
            break;
        }
        case asBC_fTOd: {
            x86::Vec d = cc.new_xmm_sd("id");
            cc.cvtss2sd(d, slotAddr(asBC_SWORDARG1(bip)));
            cc.movsd(slotAddr64(asBC_SWORDARG0(bip)), d);
            break;
        }
        case asBC_dTOf: {
            x86::Vec f = cc.new_xmm_ss("if");
            cc.cvtsd2ss(f, slotAddr64(asBC_SWORDARG1(bip)));
            cc.movss(slotAddr(asBC_SWORDARG0(bip)), f);
            break;
        }
        case asBC_CMPi:
        case asBC_CMPIi:
        case asBC_CMPu:
        case asBC_CMPIu: {
            const bool isU = (op == asBC_CMPu || op == asBC_CMPIu);
            x86::Gp x = cc.new_gp32("icx");
            cc.mov(x, slotAddr(asBC_SWORDARG0(bip)));
            if (op == asBC_CMPi || op == asBC_CMPu) {
                cc.cmp(x, slotAddr(asBC_SWORDARG1(bip)));
            } else if (op == asBC_CMPIu) {
                cc.cmp(x, Imm(static_cast<uint32_t>(asBC_DWORDARG(bip))));
            } else {
                cc.cmp(x, Imm(asBC_INTARG(bip)));
            }
            x86::Gp gt = cc.new_gp32("igt"), lt = cc.new_gp32("ilt");
            cc.set(isU ? x86::CondCode::kUnsignedGT : x86::CondCode::kSignedGT, gt.r8());
            cc.set(isU ? x86::CondCode::kUnsignedLT : x86::CondCode::kSignedLT, lt.r8());
            cc.movzx(gt, gt.r8());
            cc.movzx(lt, lt.r8());
            cc.sub(gt, lt);
            cc.mov(x86::dword_ptr(ctx.regs, bc::kRegValueRegister), gt);
            break;
        }
        case asBC_TZ:
        case asBC_TNZ:
        case asBC_TS:
        case asBC_TNS:
        case asBC_TP:
        case asBC_TNP: {
            x86::Gp v = cc.new_gp32("itv");
            cc.mov(v, x86::dword_ptr(ctx.regs, bc::kRegValueRegister));
            cc.cmp(v, 0);
            x86::CondCode c = x86::CondCode::kEqual;
            switch (op) {
            case asBC_TNZ: c = x86::CondCode::kNotEqual; break;
            case asBC_TS:  c = x86::CondCode::kSignedLT; break;
            case asBC_TNS: c = x86::CondCode::kSignedGE; break;
            case asBC_TP:  c = x86::CondCode::kSignedGT; break;
            case asBC_TNP: c = x86::CondCode::kSignedLE; break;
            default: break;
            }
            cc.set(c, v.r8());
            cc.movzx(v, v.r8());
            if constexpr (kIs64) cc.mov(x86::qword_ptr(ctx.regs, bc::kRegValueRegister), v.r64());
            else {
                cc.mov(x86::dword_ptr(ctx.regs, bc::kRegValueRegister), v);
                cc.mov(x86::dword_ptr(ctx.regs, bc::kRegValueRegister + 4), 0);
            }
            break;
        }
        case asBC_JMP:
        case asBC_JZ:
        case asBC_JNZ:
        case asBC_JS:
        case asBC_JNS:
        case asBC_JP:
        case asBC_JNP:
        case asBC_JLowZ:
        case asBC_JLowNZ: {
            const int32_t tgt = branchTarget(bip);
            if (tgt < 0) return false;
            const Label& dst = lbls[static_cast<size_t>(tgt)];
            if (op == asBC_JMP) {
                cc.jmp(dst);
                break;
            }
            if (op == asBC_JLowZ || op == asBC_JLowNZ)
                cc.cmp(x86::byte_ptr(ctx.regs, bc::kRegValueRegister), 0);
            else
                cc.cmp(x86::dword_ptr(ctx.regs, bc::kRegValueRegister), 0);
            switch (op) {
            case asBC_JZ:
            case asBC_JLowZ:  cc.jz(dst); break;
            case asBC_JNZ:
            case asBC_JLowNZ: cc.jnz(dst); break;
            case asBC_JS:     cc.js(dst); break;
            case asBC_JNS:    cc.jns(dst); break;
            case asBC_JP:     cc.jg(dst); break;
            case asBC_JNP:    cc.jle(dst); break;
            default: break;
            }
            break;
        }
        case asBC_RET:
            cc.jmp(fastDone);
            break;
        default:
            return false;
        }
    }
    return true;
}

} // namespace asjit::codegen::x86be
