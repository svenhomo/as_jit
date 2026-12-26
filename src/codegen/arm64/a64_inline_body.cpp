#include "codegen/arm64/a64_emit_context.h"
#include "bytecode/bc_traits.h"
#include "bytecode/helpers/object_helpers.h"

#include <as_scriptfunction.h>

#include <vector>

namespace asjit::codegen::a64be {

using asmjit::arm::CondCode;

bool EmitSimpleConstructorBody(A64EmitContext& ctx, asCScriptFunction* ctor, const asmjit::a64::Gp& frame) {
    using namespace asmjit;
    auto& cc = ctx.cc;

    asUINT len = 0;
    asDWORD* bytecode = ctor->GetByteCode(&len);
    if (!bytecode || len == 0) return false;

    const size_t varSpace = static_cast<size_t>(ctor->scriptData->variableSpace);
    std::vector<a64::Gp> locs(varSpace + 1);
    for (size_t i = 1; i < locs.size(); ++i) {
        locs[i] = cc.new_gp32("ctorLoc");
        cc.mov(locs[i], 0);
    }

    auto load32 = [&](int32_t off, const a64::Gp& dst) {
        if (off > 0 && static_cast<size_t>(off) < locs.size()) cc.mov(dst, locs[static_cast<size_t>(off)]);
        else Load32(cc, frame, -static_cast<int64_t>(off) * 4, dst);
    };
    auto store32 = [&](int32_t off, const a64::Gp& src) {
        if (off > 0 && static_cast<size_t>(off) < locs.size()) cc.mov(locs[static_cast<size_t>(off)], src);
        else Store32(cc, frame, -static_cast<int64_t>(off) * 4, src);
    };

    a64::Gp addr = cc.new_gp64("ctorAddr");
    for (asUINT off = 0; off < len;) {
        const asDWORD* ip = bytecode + off;
        const auto op = static_cast<asEBCInstr>(*ip & 0xFFu);
        if (op == asBC_RET) return true;
        switch (op) {
        case asBC_JitEntry:
            break;
        case asBC_SetV4: {
            a64::Gp v = cc.new_gp32("ctorImm");
            cc.mov(v, Imm(static_cast<uint32_t>(asBC_DWORDARG(ip))));
            store32(asBC_SWORDARG0(ip), v);
            break;
        }
        case asBC_LoadThisR:
            cc.ldr(addr, a64::ptr(frame));
            if (const int32_t p = asBC_SWORDARG0(ip); p != 0) AddImm64(cc, addr, addr, p);
            break;
        case asBC_WRTV4: {
            a64::Gp v = cc.new_gp32("ctorVal");
            load32(asBC_SWORDARG0(ip), v);
            cc.str(v, a64::ptr(addr));
            break;
        }
        case asBC_LoadRObjR: {
            const int32_t o = asBC_SWORDARG0(ip);
            Load64(cc, frame, -static_cast<int64_t>(o) * 4, addr);
            if (const int32_t p = asBC_SWORDARG1(ip); p != 0) AddImm64(cc, addr, addr, p);
            break;
        }
        case asBC_RDR4: {
            a64::Gp v = cc.new_gp32("ctorRd");
            cc.ldr(v, a64::ptr(addr));
            store32(asBC_SWORDARG0(ip), v);
            break;
        }
        case asBC_ADDIi: {
            a64::Gp v = cc.new_gp32("ctorAdd");
            load32(asBC_SWORDARG1(ip), v);
            AddImm32(cc, v, v, asBC_INTARG(ip + 1));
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

bool EmitSimpleFactory(A64EmitContext& ctx,
                       asCScriptFunction* factory,
                       const analysis::SimpleFactoryInfo& info,
                       const asDWORD* ip) {
    using namespace asmjit;
    auto& cc = ctx.cc;

    a64::Gp sp = cc.new_gp64("facSp");
    a64::Gp obj = cc.new_gp64("facObj");
    a64::Gp ctorFrame = cc.new_gp64("facFrame");
    ctx.LoadSp(sp);
    ctx.StoreProgramPointer(ip);

    InvokeNode* inv = nullptr;
    if (ctx.InvokePtrNoFlush(Out(inv), reinterpret_cast<const void*>(&bc::helpers::CreateScriptObject),
                             FuncSignature::build<void*, asSVMRegisters*, asCObjectType*>()) != Error::kOk) {
        return false;
    }
    inv->set_arg(0, ctx.regs);
    inv->set_arg(1, Imm(reinterpret_cast<intptr_t>(info.objectType)));
    inv->set_ret(0, obj);

    cc.sub(ctorFrame, sp, 8);
    cc.str(obj, a64::ptr(ctorFrame));

    if (!EmitSimpleConstructorBody(ctx, info.constructor, ctorFrame)) {
        return false;
    }

    const int64_t argBytes = static_cast<int64_t>(factory->GetSpaceNeededForArguments()) * 4;
    if (argBytes != 0) AddImm64(cc, sp, sp, argBytes);
    ctx.StoreSp(sp);
    Store64(cc, ctx.regs, bc::kRegObjectRegister, obj);
    StoreZero64(cc, ctx.regs, bc::kRegObjectType);
    return true;
}

bool EmitInlineScriptBody(A64EmitContext& ctx,
                          const analysis::InlineBody& body,
                          const asmjit::Label& fastDone) {
    using namespace asmjit;
    auto& cc = ctx.cc;
    asCScriptFunction* target = body.target;
    if (!target || !target->scriptData) return false;

    a64::Gp frame = cc.new_gp64("inlFp");
    ctx.LoadSp(frame);

    const uint32_t varDwords = target->scriptData->variableSpace;
    a64::Gp localBase;
    if (varDwords > 0) {
        a64::Mem localMem = cc.new_stack(varDwords * 4u, 8);
        localBase = cc.new_gp64("inlLocBase");
        cc.load_address_of(localBase, localMem);
        for (uint32_t d = 0; d < varDwords; ++d) {
            StoreZero32(cc, localBase, static_cast<int64_t>(d) * 4);
        }
    }

    auto slotBase = [&](int32_t off) -> const a64::Gp& {
        return (off > 0 && static_cast<uint32_t>(off) <= varDwords) ? localBase : frame;
    };
    auto slotDisp = [&](int32_t off) -> int64_t {
        if (off > 0 && static_cast<uint32_t>(off) <= varDwords) {
            return static_cast<int64_t>(varDwords - static_cast<uint32_t>(off)) * 4;
        }
        return -static_cast<int64_t>(off) * 4;
    };

    auto loadSlot32 = [&](int32_t off, const a64::Gp& dstW) { Load32(cc, slotBase(off), slotDisp(off), dstW); };
    auto storeSlot32 = [&](int32_t off, const a64::Gp& srcW) { Store32(cc, slotBase(off), slotDisp(off), srcW); };
    auto loadSlot64 = [&](int32_t off, const a64::Gp& dstX) { Load64(cc, slotBase(off), slotDisp(off), dstX); };
    auto storeSlot64 = [&](int32_t off, const a64::Gp& srcX) { Store64(cc, slotBase(off), slotDisp(off), srcX); };
    auto loadSlotF = [&](int32_t off, const a64::Vec& dstS) { LoadFloat(cc, slotBase(off), slotDisp(off), dstS); };
    auto storeSlotF = [&](int32_t off, const a64::Vec& srcS) { StoreFloat(cc, slotBase(off), slotDisp(off), srcS); };
    auto loadSlotD = [&](int32_t off, const a64::Vec& dstD) { LoadDouble(cc, slotBase(off), slotDisp(off), dstD); };
    auto storeSlotD = [&](int32_t off, const a64::Vec& srcD) { StoreDouble(cc, slotBase(off), slotDisp(off), srcD); };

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
        case asBC_SetV4: {
            a64::Gp v = cc.new_gp32("iv");
            cc.mov(v, Imm(static_cast<uint32_t>(asBC_DWORDARG(bip))));
            storeSlot32(asBC_SWORDARG0(bip), v);
            break;
        }
        case asBC_SetV8: {
            a64::Gp v = cc.new_gp64("iv64");
            cc.mov(v, Imm(static_cast<int64_t>(asBC_QWORDARG(bip))));
            storeSlot64(asBC_SWORDARG0(bip), v);
            break;
        }
        case asBC_CpyVtoV4: {
            a64::Gp v = cc.new_gp32("iv");
            loadSlot32(asBC_SWORDARG1(bip), v);
            storeSlot32(asBC_SWORDARG0(bip), v);
            break;
        }
        case asBC_CpyVtoV8: {
            a64::Gp v = cc.new_gp64("iv8");
            loadSlot64(asBC_SWORDARG1(bip), v);
            storeSlot64(asBC_SWORDARG0(bip), v);
            break;
        }
        case asBC_CpyVtoR4: {
            a64::Gp v = cc.new_gp32("iv");
            loadSlot32(asBC_SWORDARG0(bip), v);
            Store32(cc, ctx.regs, bc::kRegValueRegister, v);
            break;
        }
        case asBC_CpyVtoR8: {
            a64::Gp v = cc.new_gp64("iv8");
            loadSlot64(asBC_SWORDARG0(bip), v);
            Store64(cc, ctx.regs, bc::kRegValueRegister, v);
            break;
        }
        case asBC_CpyRtoV4: {
            a64::Gp v = cc.new_gp32("iv");
            Load32(cc, ctx.regs, bc::kRegValueRegister, v);
            storeSlot32(asBC_SWORDARG0(bip), v);
            break;
        }
        case asBC_CpyRtoV8: {
            a64::Gp v = cc.new_gp64("iv8");
            Load64(cc, ctx.regs, bc::kRegValueRegister, v);
            storeSlot64(asBC_SWORDARG0(bip), v);
            break;
        }
        case asBC_CpyVtoG4: {
            a64::Gp a = cc.new_gp64("ig");
            a64::Gp v = cc.new_gp32("iv");
            loadSlot32(asBC_SWORDARG0(bip), v);
            MovImmPtr(cc, a, reinterpret_cast<const void*>(asBC_PTRARG(bip)));
            cc.str(v, a64::ptr(a));
            break;
        }
        case asBC_CpyGtoV4: {
            a64::Gp a = cc.new_gp64("ig");
            a64::Gp v = cc.new_gp32("iv");
            MovImmPtr(cc, a, reinterpret_cast<const void*>(asBC_PTRARG(bip)));
            cc.ldr(v, a64::ptr(a));
            storeSlot32(asBC_SWORDARG0(bip), v);
            break;
        }
        case asBC_LoadThisR:
        case asBC_LoadRObjR: {
            const int32_t o = (op == asBC_LoadThisR) ? 0 : asBC_SWORDARG0(bip);
            const int32_t p = (op == asBC_LoadThisR) ? asBC_SWORDARG0(bip) : asBC_SWORDARG1(bip);
            a64::Gp a = cc.new_gp64("iObj");
            loadSlot64(o, a);
            if (p != 0) AddImm64(cc, a, a, p);
            Store64(cc, ctx.regs, bc::kRegValueRegister, a);
            break;
        }
        case asBC_LoadVObjR: {
            const int32_t o = asBC_SWORDARG0(bip);
            const int32_t p = asBC_SWORDARG1(bip);
            a64::Gp a = cc.new_gp64("iVobj");
            AddImm64(cc, a, slotBase(o), slotDisp(o) + p);
            Store64(cc, ctx.regs, bc::kRegValueRegister, a);
            break;
        }
        case asBC_RDR4: {
            a64::Gp a = cc.new_gp64("ia"), v = cc.new_gp32("iv");
            Load64(cc, ctx.regs, bc::kRegValueRegister, a);
            cc.ldr(v, a64::ptr(a));
            storeSlot32(asBC_SWORDARG0(bip), v);
            break;
        }
        case asBC_RDR8: {
            a64::Gp a = cc.new_gp64("ia"), v = cc.new_gp64("iv8");
            Load64(cc, ctx.regs, bc::kRegValueRegister, a);
            cc.ldr(v, a64::ptr(a));
            storeSlot64(asBC_SWORDARG0(bip), v);
            break;
        }
        case asBC_WRTV4: {
            a64::Gp a = cc.new_gp64("ia"), v = cc.new_gp32("iv");
            Load64(cc, ctx.regs, bc::kRegValueRegister, a);
            loadSlot32(asBC_SWORDARG0(bip), v);
            cc.str(v, a64::ptr(a));
            break;
        }
        case asBC_WRTV8: {
            a64::Gp a = cc.new_gp64("ia"), v = cc.new_gp64("iv8");
            Load64(cc, ctx.regs, bc::kRegValueRegister, a);
            loadSlot64(asBC_SWORDARG0(bip), v);
            cc.str(v, a64::ptr(a));
            break;
        }
        case asBC_INCi:
        case asBC_DECi: {
            a64::Gp a = cc.new_gp64("ia"), v = cc.new_gp32("iv");
            Load64(cc, ctx.regs, bc::kRegValueRegister, a);
            cc.ldr(v, a64::ptr(a));
            if (op == asBC_INCi) cc.add(v, v, 1);
            else                 cc.sub(v, v, 1);
            cc.str(v, a64::ptr(a));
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
            a64::Gp x = cc.new_gp32("ix"), y = cc.new_gp32("iy");
            loadSlot32(asBC_SWORDARG1(bip), x);
            loadSlot32(asBC_SWORDARG2(bip), y);
            switch (op) {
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
            storeSlot32(asBC_SWORDARG0(bip), x);
            break;
        }
        case asBC_ADDIi:
        case asBC_SUBIi:
        case asBC_MULIi: {
            a64::Gp x = cc.new_gp32("ix");
            loadSlot32(asBC_SWORDARG1(bip), x);
            const int32_t imm = asBC_INTARG(bip + 1);
            if (op == asBC_ADDIi) {
                AddImm32(cc, x, x, imm);
            } else if (op == asBC_SUBIi) {
                SubImm32(cc, x, x, imm);
            } else {
                a64::Gp c = cc.new_gp32("ic");
                cc.mov(c, Imm(imm));
                cc.mul(x, x, c);
            }
            storeSlot32(asBC_SWORDARG0(bip), x);
            break;
        }
        case asBC_NEGi:
        case asBC_BNOT:
        case asBC_IncVi:
        case asBC_DecVi: {
            a64::Gp x = cc.new_gp32("ix");
            const int32_t o = asBC_SWORDARG0(bip);
            loadSlot32(o, x);
            if (op == asBC_NEGi)       cc.neg(x, x);
            else if (op == asBC_BNOT)  cc.mvn(x, x);
            else if (op == asBC_IncVi) cc.add(x, x, 1);
            else                       cc.sub(x, x, 1);
            storeSlot32(o, x);
            break;
        }
        case asBC_NOT: {
            a64::Gp x = cc.new_gp32("ix");
            const int32_t o = asBC_SWORDARG0(bip);
            loadSlot32(o, x);
            cc.uxtb(x, x);
            cc.cmp(x, 0);
            cc.cset(x, CondCode::kEQ);
            storeSlot32(o, x);
            break;
        }
        case asBC_ADDf:
        case asBC_SUBf:
        case asBC_MULf: {
            a64::Vec a = cc.new_vec_s("ifa"), b = cc.new_vec_s("ifb");
            loadSlotF(asBC_SWORDARG1(bip), a);
            loadSlotF(asBC_SWORDARG2(bip), b);
            if (op == asBC_ADDf)      cc.fadd(a, a, b);
            else if (op == asBC_SUBf) cc.fsub(a, a, b);
            else                      cc.fmul(a, a, b);
            storeSlotF(asBC_SWORDARG0(bip), a);
            break;
        }
        case asBC_ADDIf:
        case asBC_SUBIf:
        case asBC_MULIf: {
            a64::Vec a = cc.new_vec_s("ifa"), b = cc.new_vec_s("ifb");
            loadSlotF(asBC_SWORDARG1(bip), a);
            cc.ldr(b, cc.new_uint32_const(ConstPoolScope::kLocal, asBC_DWORDARG(bip + 1)));
            if (op == asBC_ADDIf)      cc.fadd(a, a, b);
            else if (op == asBC_SUBIf) cc.fsub(a, a, b);
            else                       cc.fmul(a, a, b);
            storeSlotF(asBC_SWORDARG0(bip), a);
            break;
        }
        case asBC_ADDd:
        case asBC_SUBd:
        case asBC_MULd: {
            a64::Vec a = cc.new_vec_d("ida"), b = cc.new_vec_d("idb");
            loadSlotD(asBC_SWORDARG1(bip), a);
            loadSlotD(asBC_SWORDARG2(bip), b);
            if (op == asBC_ADDd)      cc.fadd(a, a, b);
            else if (op == asBC_SUBd) cc.fsub(a, a, b);
            else                      cc.fmul(a, a, b);
            storeSlotD(asBC_SWORDARG0(bip), a);
            break;
        }
        case asBC_iTOf: {
            const int32_t o = asBC_SWORDARG0(bip);
            a64::Gp r = cc.new_gp32("ii");
            a64::Vec f = cc.new_vec_s("if");
            loadSlot32(o, r);
            cc.scvtf(f, r);
            storeSlotF(o, f);
            break;
        }
        case asBC_fTOi: {
            const int32_t o = asBC_SWORDARG0(bip);
            a64::Vec f = cc.new_vec_s("if");
            a64::Gp r = cc.new_gp32("ii");
            loadSlotF(o, f);
            cc.fcvtzs(r, f);
            storeSlot32(o, r);
            break;
        }
        case asBC_iTOd: {
            a64::Gp r = cc.new_gp32("ii");
            a64::Vec d = cc.new_vec_d("id");
            loadSlot32(asBC_SWORDARG1(bip), r);
            cc.scvtf(d, r);
            storeSlotD(asBC_SWORDARG0(bip), d);
            break;
        }
        case asBC_dTOi: {
            a64::Vec d = cc.new_vec_d("id");
            a64::Gp r = cc.new_gp32("ii");
            loadSlotD(asBC_SWORDARG1(bip), d);
            cc.fcvtzs(r, d);
            storeSlot32(asBC_SWORDARG0(bip), r);
            break;
        }
        case asBC_fTOd: {
            a64::Vec f = cc.new_vec_s("if");
            a64::Vec d = cc.new_vec_d("id");
            loadSlotF(asBC_SWORDARG1(bip), f);
            cc.fcvt(d, f);
            storeSlotD(asBC_SWORDARG0(bip), d);
            break;
        }
        case asBC_dTOf: {
            a64::Vec d = cc.new_vec_d("id");
            a64::Vec f = cc.new_vec_s("if");
            loadSlotD(asBC_SWORDARG1(bip), d);
            cc.fcvt(f, d);
            storeSlotF(asBC_SWORDARG0(bip), f);
            break;
        }
        case asBC_CMPi:
        case asBC_CMPIi:
        case asBC_CMPu:
        case asBC_CMPIu: {
            const bool isU = (op == asBC_CMPu || op == asBC_CMPIu);
            a64::Gp x = cc.new_gp32("icx");
            loadSlot32(asBC_SWORDARG0(bip), x);
            if (op == asBC_CMPi || op == asBC_CMPu) {
                a64::Gp y = cc.new_gp32("icy");
                loadSlot32(asBC_SWORDARG1(bip), y);
                cc.cmp(x, y);
            } else if (op == asBC_CMPIu) {
                CmpImmU32(cc, x, static_cast<uint32_t>(asBC_DWORDARG(bip)));
            } else {
                CmpImm32(cc, x, asBC_INTARG(bip));
            }
            a64::Gp gt = cc.new_gp32("igt"), lt = cc.new_gp32("ilt");
            cc.cset(gt, isU ? CondCode::kHI : CondCode::kGT);
            cc.cset(lt, isU ? CondCode::kLO : CondCode::kLT);
            cc.sub(gt, gt, lt);
            Store32(cc, ctx.regs, bc::kRegValueRegister, gt);
            break;
        }
        case asBC_TZ:
        case asBC_TNZ:
        case asBC_TS:
        case asBC_TNS:
        case asBC_TP:
        case asBC_TNP: {
            a64::Gp v = cc.new_gp32("itv");
            Load32(cc, ctx.regs, bc::kRegValueRegister, v);
            cc.cmp(v, 0);
            CondCode c = CondCode::kEQ;
            switch (op) {
            case asBC_TNZ: c = CondCode::kNE; break;
            case asBC_TS:  c = CondCode::kLT; break;
            case asBC_TNS: c = CondCode::kGE; break;
            case asBC_TP:  c = CondCode::kGT; break;
            case asBC_TNP: c = CondCode::kLE; break;
            default: break;
            }
            cc.cset(v, c);
            Store64(cc, ctx.regs, bc::kRegValueRegister, v.x());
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
                cc.b(dst);
                break;
            }
            a64::Gp vr = cc.new_gp32("ivr");
            if (op == asBC_JLowZ || op == asBC_JLowNZ) {
                Load8Z(cc, ctx.regs, bc::kRegValueRegister, vr);
                if (op == asBC_JLowZ) cc.cbz(vr, dst);
                else                  cc.cbnz(vr, dst);
                break;
            }
            Load32(cc, ctx.regs, bc::kRegValueRegister, vr);
            switch (op) {
            case asBC_JZ:  cc.cbz(vr, dst); break;
            case asBC_JNZ: cc.cbnz(vr, dst); break;
            case asBC_JS:  cc.cmp(vr, 0); cc.b_lt(dst); break;
            case asBC_JNS: cc.cmp(vr, 0); cc.b_ge(dst); break;
            case asBC_JP:  cc.cmp(vr, 0); cc.b_gt(dst); break;
            case asBC_JNP: cc.cmp(vr, 0); cc.b_le(dst); break;
            default: break;
            }
            break;
        }
        case asBC_RET:
            cc.b(fastDone);
            break;
        default:
            return false;
        }
    }
    return true;
}

} // namespace asjit::codegen::a64be
