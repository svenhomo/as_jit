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
    auto load64 = [&](int32_t off, const x86::Vec& dst) {
        if (off > 1 && static_cast<size_t>(off) < locs.size()) {
            x86::Vec hi = cc.new_xmm("cHi");
            cc.movd(dst, locs[static_cast<size_t>(off)]);
            cc.movd(hi, locs[static_cast<size_t>(off - 1)]);
            cc.punpckldq(dst, hi);
        } else {
            cc.movq(dst, x86::qword_ptr(frame, -off * 4));
        }
    };
    auto store64 = [&](int32_t off, const x86::Vec& src) {
        if (off > 1 && static_cast<size_t>(off) < locs.size()) {
            x86::Vec hi = cc.new_xmm("cHi");
            cc.movd(locs[static_cast<size_t>(off)], src);
            cc.pshufd(hi, src, 1);
            cc.movd(locs[static_cast<size_t>(off - 1)], hi);
        } else {
            cc.movq(x86::qword_ptr(frame, -off * 4), src);
        }
    };

    x86::Gp addr = cc.new_gp_ptr("ctorAddr");
    for (asUINT off = 0; off < len;) {
        const asDWORD* ip = bytecode + off;
        const auto op = static_cast<asEBCInstr>(*ip & 0xFFu);
        if (op == asBC_RET) return true;
        switch (op) {
        case asBC_JitEntry:
            break;
        case asBC_SetV1:
        case asBC_SetV2:
        case asBC_SetV4: {
            x86::Gp v = cc.new_gp32("ctorImm");
            cc.mov(v, Imm(static_cast<int32_t>(asBC_DWORDARG(ip))));
            store32(asBC_SWORDARG0(ip), v);
            break;
        }
        case asBC_SetV8: {
            const asQWORD imm = asBC_QWORDARG(ip);
            const int32_t slot = asBC_SWORDARG0(ip);
            x86::Gp lo = cc.new_gp32("cLo"), hi = cc.new_gp32("cHi");
            cc.mov(lo, Imm(static_cast<int32_t>(static_cast<asDWORD>(imm))));
            cc.mov(hi, Imm(static_cast<int32_t>(static_cast<asDWORD>(imm >> 32))));
            store32(slot, lo);
            store32(slot - 1, hi);
            break;
        }
        case asBC_CpyVtoV4: {
            x86::Gp v = cc.new_gp32("ctorCp");
            load32(asBC_SWORDARG1(ip), v);
            store32(asBC_SWORDARG0(ip), v);
            break;
        }
        case asBC_CpyVtoV8: {
            x86::Vec v = cc.new_xmm("ctorCp8");
            load64(asBC_SWORDARG1(ip), v);
            store64(asBC_SWORDARG0(ip), v);
            break;
        }
        case asBC_LoadThisR:
            cc.mov(addr, ctx.PtrMem(frame));
            if (const int32_t p = asBC_SWORDARG0(ip); p != 0) cc.add(addr, p);
            break;
        case asBC_WRTV1:
        case asBC_WRTV2:
        case asBC_WRTV4: {
            x86::Gp v = cc.new_gp32("ctorVal");
            load32(asBC_SWORDARG0(ip), v);
            if (op == asBC_WRTV1)      cc.mov(x86::byte_ptr(addr), v.r8());
            else if (op == asBC_WRTV2) cc.mov(x86::word_ptr(addr), v.r16());
            else                       cc.mov(x86::dword_ptr(addr), v);
            break;
        }
        case asBC_WRTV8: {
            x86::Vec v = cc.new_xmm("ctorVal8");
            load64(asBC_SWORDARG0(ip), v);
            cc.movq(x86::qword_ptr(addr), v);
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
        case asBC_RDR8: {
            x86::Vec v = cc.new_xmm("ctorRd8");
            cc.movq(v, x86::qword_ptr(addr));
            store64(asBC_SWORDARG0(ip), v);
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

    const size_t n = body.instructions.size();
    const uint32_t varDwords = target->scriptData->variableSpace;
    const asDWORD* targetBc = target->scriptData->byteCode.AddressOf();

    auto branchTarget = [&](const asDWORD* bIp) -> int32_t {
        const int64_t tOff = static_cast<int64_t>(bIp - targetBc) + 2 + asBC_INTARG(bIp);
        if (tOff < 0 || tOff >= static_cast<int64_t>(body.indexOfOffset.size())) return -1;
        return body.indexOfOffset[static_cast<size_t>(tOff)];
    };

    // Pass 1: find branch targets & classify inline local slots (1..varDwords) for register allocation
    std::vector<uint8_t> isTarget(n, 0);
    enum class InlSlot : uint8_t { Unused = 0, Gp32, Float32, Gp64, Float64, Stack };
    std::vector<InlSlot> slotKind(varDwords + 1, InlSlot::Unused);
    std::vector<uint8_t> slotUsedBy64Hi(varDwords + 1, 0);
    bool hasAddrTaken = false;

    auto markSlot = [&](int32_t off, InlSlot k, bool wide) {
        if (off <= 0 || static_cast<uint32_t>(off) > varDwords) return;
        const size_t idx = static_cast<size_t>(off);
        if (wide) {
            if (off <= 1) { slotKind[idx] = InlSlot::Stack; return; }
            slotUsedBy64Hi[idx - 1] = 1;
        }
        auto& cur = slotKind[idx];
        if (cur == InlSlot::Unused) {
            cur = k;
        } else if (cur == k) {
            // match
        } else if (!wide && ((cur == InlSlot::Gp32 && k == InlSlot::Float32) ||
                             (cur == InlSlot::Float32 && k == InlSlot::Gp32))) {
            // Allow 32-bit raw moves (SetV4/CpyVtoV4) with Float32
            cur = InlSlot::Float32;
        } else if (wide && ((cur == InlSlot::Gp64 && k == InlSlot::Float64) ||
                            (cur == InlSlot::Float64 && k == InlSlot::Gp64))) {
            cur = InlSlot::Float64;
        } else {
            cur = InlSlot::Stack;
        }
    };

    for (size_t i = 0; i < n; ++i) {
        const asDWORD* bip = body.instructions[i];
        const auto op = static_cast<asEBCInstr>(*bip & 0xFFu);
        if (bc::IsAnyBranch(op)) {
            const int32_t tgt = branchTarget(bip);
            if (tgt < 0) return false;
            isTarget[static_cast<size_t>(tgt)] = 1;
        }
        switch (op) {
        case asBC_LoadVObjR:
            hasAddrTaken = true;
            break;
        case asBC_SetV1:
        case asBC_SetV2:
        case asBC_SetV4:
        case asBC_CpyVtoR4:
        case asBC_CpyRtoV4:
        case asBC_CpyVtoG4:
        case asBC_CpyGtoV4:
        case asBC_RDR4:
        case asBC_WRTV4:
        case asBC_NEGi:
        case asBC_BNOT:
        case asBC_NOT:
        case asBC_IncVi:
        case asBC_DecVi:
        case asBC_CMPIi:
        case asBC_CMPIu:
            markSlot(asBC_SWORDARG0(bip), InlSlot::Gp32, false);
            break;
        case asBC_iTOf:
        case asBC_fTOi:
            markSlot(asBC_SWORDARG0(bip), InlSlot::Stack, false);
            break;
        case asBC_CpyVtoV4:
        case asBC_ADDIi:
        case asBC_SUBIi:
        case asBC_MULIi:
        case asBC_CMPi:
        case asBC_CMPu:
            markSlot(asBC_SWORDARG0(bip), InlSlot::Gp32, false);
            markSlot(asBC_SWORDARG1(bip), InlSlot::Gp32, false);
            break;
        case asBC_ADDi:
        case asBC_SUBi:
        case asBC_MULi:
        case asBC_BAND:
        case asBC_BOR:
        case asBC_BXOR:
        case asBC_BSLL:
        case asBC_BSRL:
        case asBC_BSRA:
            markSlot(asBC_SWORDARG0(bip), InlSlot::Gp32, false);
            markSlot(asBC_SWORDARG1(bip), InlSlot::Gp32, false);
            markSlot(asBC_SWORDARG2(bip), InlSlot::Gp32, false);
            break;
        case asBC_ADDIf:
        case asBC_SUBIf:
        case asBC_MULIf:
            markSlot(asBC_SWORDARG0(bip), InlSlot::Float32, false);
            markSlot(asBC_SWORDARG1(bip), InlSlot::Float32, false);
            break;
        case asBC_ADDf:
        case asBC_SUBf:
        case asBC_MULf:
            markSlot(asBC_SWORDARG0(bip), InlSlot::Float32, false);
            markSlot(asBC_SWORDARG1(bip), InlSlot::Float32, false);
            markSlot(asBC_SWORDARG2(bip), InlSlot::Float32, false);
            break;
        case asBC_SetV8:
        case asBC_CpyVtoR8:
        case asBC_CpyRtoV8:
        case asBC_RDR8:
        case asBC_WRTV8:
            markSlot(asBC_SWORDARG0(bip), InlSlot::Gp64, true);
            break;
        case asBC_CpyVtoV8:
            markSlot(asBC_SWORDARG0(bip), InlSlot::Gp64, true);
            markSlot(asBC_SWORDARG1(bip), InlSlot::Gp64, true);
            break;
        case asBC_ADDd:
        case asBC_SUBd:
        case asBC_MULd:
            markSlot(asBC_SWORDARG0(bip), InlSlot::Float64, true);
            markSlot(asBC_SWORDARG1(bip), InlSlot::Float64, true);
            markSlot(asBC_SWORDARG2(bip), InlSlot::Float64, true);
            break;
        case asBC_iTOd:
            markSlot(asBC_SWORDARG0(bip), InlSlot::Float64, true);
            markSlot(asBC_SWORDARG1(bip), InlSlot::Gp32, false);
            break;
        case asBC_dTOi:
            markSlot(asBC_SWORDARG0(bip), InlSlot::Gp32, false);
            markSlot(asBC_SWORDARG1(bip), InlSlot::Float64, true);
            break;
        case asBC_fTOd:
            markSlot(asBC_SWORDARG0(bip), InlSlot::Float64, true);
            markSlot(asBC_SWORDARG1(bip), InlSlot::Float32, false);
            break;
        case asBC_dTOf:
            markSlot(asBC_SWORDARG0(bip), InlSlot::Float32, false);
            markSlot(asBC_SWORDARG1(bip), InlSlot::Float64, true);
            break;
        case asBC_LoadRObjR:
            markSlot(asBC_SWORDARG0(bip), InlSlot::Stack, kIs64);
            break;
        default:
            break;
        }
    }

    bool needStack = hasAddrTaken || (varDwords > 12);
    if (!needStack) {
        for (uint32_t d = 1; d <= varDwords; ++d) {
            if (slotUsedBy64Hi[d] && slotKind[d] != InlSlot::Unused) {
                slotKind[d] = InlSlot::Stack;
                if (d + 1 <= varDwords) slotKind[d + 1] = InlSlot::Stack;
            }
            if (!kIs64 && slotKind[d] == InlSlot::Gp64) {
                slotKind[d] = InlSlot::Stack;
            }
            if (slotKind[d] == InlSlot::Stack) needStack = true;
        }
    }

    std::vector<x86::Gp>  gpRegs(varDwords + 1);
    std::vector<x86::Vec> fpRegs(varDwords + 1);
    std::vector<uint8_t>  isRegSlot(varDwords + 1, 0);

    if (!hasAddrTaken && varDwords <= 12) {
        for (uint32_t d = 1; d <= varDwords; ++d) {
            if (slotKind[d] == InlSlot::Gp32) {
                gpRegs[d] = cc.new_gp32("il32");
                cc.xor_(gpRegs[d], gpRegs[d]);
                isRegSlot[d] = 1;
            } else if (slotKind[d] == InlSlot::Gp64) {
                gpRegs[d] = cc.new_gp64("il64");
                cc.xor_(gpRegs[d].r32(), gpRegs[d].r32());
                isRegSlot[d] = 1;
            } else if (slotKind[d] == InlSlot::Float32) {
                fpRegs[d] = cc.new_xmm_ss("ilF32");
                if (ctx.UseAvx()) cc.vxorps(fpRegs[d], fpRegs[d], fpRegs[d]);
                else              cc.xorps(fpRegs[d], fpRegs[d]);
                isRegSlot[d] = 1;
            } else if (slotKind[d] == InlSlot::Float64) {
                fpRegs[d] = cc.new_xmm_sd("ilF64");
                if (ctx.UseAvx()) cc.vxorpd(fpRegs[d], fpRegs[d], fpRegs[d]);
                else              cc.xorpd(fpRegs[d], fpRegs[d]);
                isRegSlot[d] = 1;
            }
        }
    }

    x86::Mem localMem;
    x86::Gp localBase;
    if (needStack && varDwords > 0) {
        localMem = cc.new_stack(varDwords * 4u, 8);
        localBase = cc.new_gp_ptr("inlLocBase");
        cc.lea(localBase, localMem);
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

    auto isCached = [&](int32_t off) -> bool {
        return off > 0 && static_cast<uint32_t>(off) <= varDwords && isRegSlot[static_cast<size_t>(off)] != 0;
    };

    auto load32 = [&](int32_t off, const x86::Gp& dst) {
        if (isCached(off)) {
            const size_t idx = static_cast<size_t>(off);
            if (slotKind[idx] == InlSlot::Gp32) { cc.mov(dst, gpRegs[idx]); return; }
            if (slotKind[idx] == InlSlot::Float32) {
                if (ctx.UseAvx()) cc.vmovd(dst, fpRegs[idx]);
                else              cc.movd(dst, fpRegs[idx]);
                return;
            }
        }
        cc.mov(dst, slotAddr(off));
    };
    auto store32 = [&](int32_t off, const x86::Gp& src) {
        if (isCached(off)) {
            const size_t idx = static_cast<size_t>(off);
            if (slotKind[idx] == InlSlot::Gp32) { cc.mov(gpRegs[idx], src); return; }
            if (slotKind[idx] == InlSlot::Float32) {
                if (ctx.UseAvx()) cc.vmovd(fpRegs[idx], src);
                else              cc.movd(fpRegs[idx], src);
                return;
            }
        }
        cc.mov(slotAddr(off), src);
    };
    auto storeImm32 = [&](int32_t off, int32_t imm) {
        if (isCached(off)) {
            const size_t idx = static_cast<size_t>(off);
            if (slotKind[idx] == InlSlot::Gp32) { cc.mov(gpRegs[idx], Imm(imm)); return; }
            if (slotKind[idx] == InlSlot::Float32) {
                x86::Gp t = cc.new_gp32("it");
                cc.mov(t, Imm(imm));
                if (ctx.UseAvx()) cc.vmovd(fpRegs[idx], t);
                else              cc.movd(fpRegs[idx], t);
                return;
            }
        }
        cc.mov(slotAddr(off), Imm(imm));
    };
    auto loadFloat = [&](int32_t off, const x86::Vec& dst) {
        if (isCached(off) && slotKind[static_cast<size_t>(off)] == InlSlot::Float32) {
            if (ctx.UseAvx()) cc.vmovaps(dst, fpRegs[static_cast<size_t>(off)]);
            else              cc.movaps(dst, fpRegs[static_cast<size_t>(off)]);
            return;
        }
        if (ctx.UseAvx()) cc.vmovss(dst, slotAddr(off));
        else              cc.movss(dst, slotAddr(off));
    };
    auto storeFloat = [&](int32_t off, const x86::Vec& src) {
        if (isCached(off) && slotKind[static_cast<size_t>(off)] == InlSlot::Float32) {
            if (ctx.UseAvx()) cc.vmovaps(fpRegs[static_cast<size_t>(off)], src);
            else              cc.movaps(fpRegs[static_cast<size_t>(off)], src);
            return;
        }
        if (ctx.UseAvx()) cc.vmovss(slotAddr(off), src);
        else              cc.movss(slotAddr(off), src);
    };
    auto loadDouble = [&](int32_t off, const x86::Vec& dst) {
        if (isCached(off)) {
            const size_t idx = static_cast<size_t>(off);
            if (slotKind[idx] == InlSlot::Float64) {
                if (ctx.UseAvx()) cc.vmovapd(dst, fpRegs[idx]);
                else              cc.movapd(dst, fpRegs[idx]);
                return;
            }
            if constexpr (kIs64) {
                if (slotKind[idx] == InlSlot::Gp64) {
                    if (ctx.UseAvx()) cc.vmovq(dst, gpRegs[idx]);
                    else              cc.movq(dst, gpRegs[idx]);
                    return;
                }
            }
        }
        if (ctx.UseAvx()) cc.vmovsd(dst, slotAddr64(off));
        else              cc.movsd(dst, slotAddr64(off));
    };
    auto storeDouble = [&](int32_t off, const x86::Vec& src) {
        if (isCached(off)) {
            const size_t idx = static_cast<size_t>(off);
            if (slotKind[idx] == InlSlot::Float64) {
                if (ctx.UseAvx()) cc.vmovapd(fpRegs[idx], src);
                else              cc.movapd(fpRegs[idx], src);
                return;
            }
            if constexpr (kIs64) {
                if (slotKind[idx] == InlSlot::Gp64) {
                    if (ctx.UseAvx()) cc.vmovq(gpRegs[idx], src);
                    else              cc.movq(gpRegs[idx], src);
                    return;
                }
            }
        }
        if (ctx.UseAvx()) cc.vmovsd(slotAddr64(off), src);
        else              cc.movsd(slotAddr64(off), src);
    };

    // Helper: check if vr is overwritten or dead (void return) starting at `start`
    auto isVrDeadFrom = [&](size_t start) -> bool {
        const bool isVoid = (target->returnType.GetTokenType() == ttVoid);
        std::vector<uint8_t> vis(n, 0);
        size_t cur = start;
        while (cur < n) {
            if (vis[cur]) return false;
            vis[cur] = 1;
            const auto o = static_cast<asEBCInstr>(*body.instructions[cur] & 0xFFu);
            if (o == asBC_RET) return isVoid;
            if (bc::ReadsValueRegister(o)) return false;
            if (bc::WritesValueRegister(o)) return true;
            if (o == asBC_JMP) {
                const int32_t t = branchTarget(body.instructions[cur]);
                if (t < 0) return false;
                cur = static_cast<size_t>(t);
                continue;
            }
            if (!bc::TransparentForVrDead(o)) return false;
            ++cur;
        }
        return false;
    };

    std::vector<Label> lbls(n);
    for (Label& l : lbls) l = cc.new_label();

    // Shadow pointer register for LoadThisR/LoadRObjR/LoadVObjR -> RDR/WRT/INC/DEC
    bool vrPtrActive = false;
    x86::Gp vrPtrReg;

    auto loadVrPtr = [&](const x86::Gp& dst) {
        if (vrPtrActive) {
            cc.mov(dst, vrPtrReg);
            vrPtrActive = false;
        } else {
            cc.mov(dst, ctx.PtrMem(ctx.regs, bc::kRegValueRegister));
        }
    };

    for (size_t i = 0; i < n; ++i) {
        if (isTarget[i]) {
            vrPtrActive = false;
            cc.bind(lbls[i]);
        }
        const asDWORD* bip = body.instructions[i];
        const auto op = static_cast<asEBCInstr>(*bip & 0xFFu);

        switch (op) {
        case asBC_JitEntry:
        case asBC_SUSPEND:
            break;
        case asBC_SetV1:
        case asBC_SetV2:
        case asBC_SetV4:
            storeImm32(asBC_SWORDARG0(bip), static_cast<int32_t>(asBC_DWORDARG(bip)));
            break;
        case asBC_SetV8: {
            const asQWORD imm = asBC_QWORDARG(bip);
            const int32_t off = asBC_SWORDARG0(bip);
            if (isCached(off) && slotKind[static_cast<size_t>(off)] == InlSlot::Float64) {
                const x86::Mem c = cc.new_uint64_const(ConstPoolScope::kLocal, imm);
                if (ctx.UseAvx()) cc.vmovsd(fpRegs[static_cast<size_t>(off)], c);
                else              cc.movsd(fpRegs[static_cast<size_t>(off)], c);
            } else if constexpr (kIs64) {
                x86::Gp v = cc.new_gp64("iv64");
                cc.mov(v, Imm(static_cast<int64_t>(imm)));
                if (isCached(off) && slotKind[static_cast<size_t>(off)] == InlSlot::Gp64)
                    cc.mov(gpRegs[static_cast<size_t>(off)], v);
                else
                    cc.mov(slotAddr64(off), v);
            } else {
                cc.mov(slotAddr(off), Imm(static_cast<int32_t>(static_cast<asDWORD>(imm))));
                cc.mov(slotAddr(off - 1), Imm(static_cast<int32_t>(static_cast<asDWORD>(imm >> 32))));
            }
            break;
        }
        case asBC_CpyVtoV4: {
            x86::Gp v = cc.new_gp32("iv");
            load32(asBC_SWORDARG1(bip), v);
            store32(asBC_SWORDARG0(bip), v);
            break;
        }
        case asBC_CpyVtoV8: {
            x86::Vec v = cc.new_xmm_sd("iv8");
            loadDouble(asBC_SWORDARG1(bip), v);
            storeDouble(asBC_SWORDARG0(bip), v);
            break;
        }
        case asBC_CpyVtoR4: {
            x86::Gp v = cc.new_gp32("iv");
            load32(asBC_SWORDARG0(bip), v);
            cc.mov(x86::dword_ptr(ctx.regs, bc::kRegValueRegister), v);
            break;
        }
        case asBC_CpyVtoR8: {
            x86::Vec v = cc.new_xmm_sd("iv8");
            loadDouble(asBC_SWORDARG0(bip), v);
            if (ctx.UseAvx()) cc.vmovsd(x86::qword_ptr(ctx.regs, bc::kRegValueRegister), v);
            else              cc.movsd(x86::qword_ptr(ctx.regs, bc::kRegValueRegister), v);
            break;
        }
        case asBC_CpyRtoV4: {
            x86::Gp v = cc.new_gp32("iv");
            cc.mov(v, x86::dword_ptr(ctx.regs, bc::kRegValueRegister));
            store32(asBC_SWORDARG0(bip), v);
            break;
        }
        case asBC_CpyRtoV8: {
            x86::Vec v = cc.new_xmm_sd("iv8");
            if (ctx.UseAvx()) cc.vmovsd(v, x86::qword_ptr(ctx.regs, bc::kRegValueRegister));
            else              cc.movsd(v, x86::qword_ptr(ctx.regs, bc::kRegValueRegister));
            storeDouble(asBC_SWORDARG0(bip), v);
            break;
        }
        case asBC_CpyVtoG4: {
            x86::Gp a = cc.new_gp_ptr("ig");
            x86::Gp v = cc.new_gp32("iv");
            load32(asBC_SWORDARG0(bip), v);
            ctx.MovImmPtr(a, reinterpret_cast<const void*>(asBC_PTRARG(bip)));
            cc.mov(x86::dword_ptr(a), v);
            break;
        }
        case asBC_CpyGtoV4: {
            x86::Gp a = cc.new_gp_ptr("ig");
            x86::Gp v = cc.new_gp32("iv");
            ctx.MovImmPtr(a, reinterpret_cast<const void*>(asBC_PTRARG(bip)));
            cc.mov(v, x86::dword_ptr(a));
            store32(asBC_SWORDARG0(bip), v);
            break;
        }
        case asBC_LoadThisR:
        case asBC_LoadRObjR: {
            const int32_t o = (op == asBC_LoadThisR) ? 0 : asBC_SWORDARG0(bip);
            const int32_t p = (op == asBC_LoadThisR) ? asBC_SWORDARG0(bip) : asBC_SWORDARG1(bip);
            x86::Gp a = cc.new_gp_ptr("iObj");
            cc.mov(a, slotAddrPtr(o));
            if (p != 0) cc.add(a, p);
            bool canFwd = false;
            if (i + 1 < n && !isTarget[i + 1]) {
                const auto nextOp = static_cast<asEBCInstr>(*body.instructions[i + 1] & 0xFFu);
                if ((nextOp == asBC_RDR4 || nextOp == asBC_RDR8 ||
                     nextOp == asBC_WRTV4 || nextOp == asBC_WRTV8 ||
                     nextOp == asBC_INCi || nextOp == asBC_DECi) &&
                    isVrDeadFrom(i + 2)) {
                    canFwd = true;
                }
            }
            if (canFwd) {
                vrPtrReg = a;
                vrPtrActive = true;
            } else {
                cc.mov(ctx.PtrMem(ctx.regs, bc::kRegValueRegister), a);
            }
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
            loadVrPtr(a);
            cc.mov(v, x86::dword_ptr(a));
            store32(asBC_SWORDARG0(bip), v);
            break;
        }
        case asBC_RDR8: {
            x86::Gp a = cc.new_gp_ptr("ia");
            x86::Vec v = cc.new_xmm_sd("iv8");
            loadVrPtr(a);
            if (ctx.UseAvx()) cc.vmovsd(v, x86::qword_ptr(a));
            else              cc.movsd(v, x86::qword_ptr(a));
            storeDouble(asBC_SWORDARG0(bip), v);
            break;
        }
        case asBC_WRTV4: {
            x86::Gp a = cc.new_gp_ptr("ia"), v = cc.new_gp32("iv");
            loadVrPtr(a);
            load32(asBC_SWORDARG0(bip), v);
            cc.mov(x86::dword_ptr(a), v);
            break;
        }
        case asBC_WRTV8: {
            x86::Gp a = cc.new_gp_ptr("ia");
            x86::Vec v = cc.new_xmm_sd("iv8");
            loadVrPtr(a);
            loadDouble(asBC_SWORDARG0(bip), v);
            if (ctx.UseAvx()) cc.vmovsd(x86::qword_ptr(a), v);
            else              cc.movsd(x86::qword_ptr(a), v);
            break;
        }
        case asBC_INCi:
        case asBC_DECi: {
            x86::Gp a = cc.new_gp_ptr("ia");
            loadVrPtr(a);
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
            load32(asBC_SWORDARG1(bip), x);
            load32(asBC_SWORDARG2(bip), y);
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
            store32(asBC_SWORDARG0(bip), x);
            break;
        }
        case asBC_ADDIi:
        case asBC_SUBIi:
        case asBC_MULIi: {
            x86::Gp x = cc.new_gp32("ix");
            load32(asBC_SWORDARG1(bip), x);
            const int32_t imm = asBC_INTARG(bip + 1);
            if (op == asBC_ADDIi)      cc.add(x, imm);
            else if (op == asBC_SUBIi) cc.sub(x, imm);
            else                       cc.imul(x, x, imm);
            store32(asBC_SWORDARG0(bip), x);
            break;
        }
        case asBC_NEGi:
        case asBC_BNOT:
        case asBC_IncVi:
        case asBC_DecVi: {
            x86::Gp x = cc.new_gp32("ix");
            const int32_t o = asBC_SWORDARG0(bip);
            load32(o, x);
            if (op == asBC_NEGi)       cc.neg(x);
            else if (op == asBC_BNOT)  cc.not_(x);
            else if (op == asBC_IncVi) cc.inc(x);
            else                       cc.dec(x);
            store32(o, x);
            break;
        }
        case asBC_NOT: {
            x86::Gp x = cc.new_gp32("ix");
            const int32_t o = asBC_SWORDARG0(bip);
            load32(o, x);
            cc.test(x.r8(), x.r8());
            cc.set(x86::CondCode::kEqual, x.r8());
            cc.movzx(x, x.r8());
            store32(o, x);
            break;
        }
        case asBC_ADDf:
        case asBC_SUBf:
        case asBC_MULf: {
            x86::Vec a = cc.new_xmm_ss("ifa"), b = cc.new_xmm_ss("ifb");
            loadFloat(asBC_SWORDARG1(bip), a);
            loadFloat(asBC_SWORDARG2(bip), b);
            if (ctx.UseAvx()) {
                if (op == asBC_ADDf)      cc.vaddss(a, a, b);
                else if (op == asBC_SUBf) cc.vsubss(a, a, b);
                else                      cc.vmulss(a, a, b);
            } else {
                if (op == asBC_ADDf)      cc.addss(a, b);
                else if (op == asBC_SUBf) cc.subss(a, b);
                else                      cc.mulss(a, b);
            }
            storeFloat(asBC_SWORDARG0(bip), a);
            break;
        }
        case asBC_ADDIf:
        case asBC_SUBIf:
        case asBC_MULIf: {
            x86::Vec a = cc.new_xmm_ss("ifa");
            const x86::Mem imm = cc.new_uint32_const(ConstPoolScope::kLocal, asBC_DWORDARG(bip + 1));
            loadFloat(asBC_SWORDARG1(bip), a);
            if (ctx.UseAvx()) {
                if (op == asBC_ADDIf)      cc.vaddss(a, a, imm);
                else if (op == asBC_SUBIf) cc.vsubss(a, a, imm);
                else                       cc.vmulss(a, a, imm);
            } else {
                if (op == asBC_ADDIf)      cc.addss(a, imm);
                else if (op == asBC_SUBIf) cc.subss(a, imm);
                else                       cc.mulss(a, imm);
            }
            storeFloat(asBC_SWORDARG0(bip), a);
            break;
        }
        case asBC_ADDd:
        case asBC_SUBd:
        case asBC_MULd: {
            x86::Vec a = cc.new_xmm_sd("ida"), b = cc.new_xmm_sd("idb");
            loadDouble(asBC_SWORDARG1(bip), a);
            loadDouble(asBC_SWORDARG2(bip), b);
            if (ctx.UseAvx()) {
                if (op == asBC_ADDd)      cc.vaddsd(a, a, b);
                else if (op == asBC_SUBd) cc.vsubsd(a, a, b);
                else                      cc.vmulsd(a, a, b);
            } else {
                if (op == asBC_ADDd)      cc.addsd(a, b);
                else if (op == asBC_SUBd) cc.subsd(a, b);
                else                      cc.mulsd(a, b);
            }
            storeDouble(asBC_SWORDARG0(bip), a);
            break;
        }
        case asBC_iTOf: {
            x86::Vec f = cc.new_xmm_ss("if");
            if (ctx.UseAvx()) cc.vcvtsi2ss(f, f, slotAddr(asBC_SWORDARG0(bip)));
            else              cc.cvtsi2ss(f, slotAddr(asBC_SWORDARG0(bip)));
            if (ctx.UseAvx()) cc.vmovss(slotAddr(asBC_SWORDARG0(bip)), f);
            else              cc.movss(slotAddr(asBC_SWORDARG0(bip)), f);
            break;
        }
        case asBC_fTOi: {
            x86::Gp r = cc.new_gp32("ii");
            if (ctx.UseAvx()) cc.vcvttss2si(r, slotAddr(asBC_SWORDARG0(bip)));
            else              cc.cvttss2si(r, slotAddr(asBC_SWORDARG0(bip)));
            cc.mov(slotAddr(asBC_SWORDARG0(bip)), r);
            break;
        }
        case asBC_iTOd: {
            x86::Gp iv = cc.new_gp32("ii");
            x86::Vec d = cc.new_xmm_sd("id");
            load32(asBC_SWORDARG1(bip), iv);
            if (ctx.UseAvx()) cc.vcvtsi2sd(d, d, iv);
            else              cc.cvtsi2sd(d, iv);
            storeDouble(asBC_SWORDARG0(bip), d);
            break;
        }
        case asBC_dTOi: {
            x86::Vec d = cc.new_xmm_sd("id");
            x86::Gp r = cc.new_gp32("ii");
            loadDouble(asBC_SWORDARG1(bip), d);
            if (ctx.UseAvx()) cc.vcvttsd2si(r, d);
            else              cc.cvttsd2si(r, d);
            store32(asBC_SWORDARG0(bip), r);
            break;
        }
        case asBC_fTOd: {
            x86::Vec f = cc.new_xmm_ss("if");
            x86::Vec d = cc.new_xmm_sd("id");
            loadFloat(asBC_SWORDARG1(bip), f);
            if (ctx.UseAvx()) cc.vcvtss2sd(d, f, f);
            else              cc.cvtss2sd(d, f);
            storeDouble(asBC_SWORDARG0(bip), d);
            break;
        }
        case asBC_dTOf: {
            x86::Vec d = cc.new_xmm_sd("id");
            x86::Vec f = cc.new_xmm_ss("if");
            loadDouble(asBC_SWORDARG1(bip), d);
            if (ctx.UseAvx()) cc.vcvtsd2ss(f, d, d);
            else              cc.cvtsd2ss(f, d);
            storeFloat(asBC_SWORDARG0(bip), f);
            break;
        }
        case asBC_CMPi:
        case asBC_CMPIi:
        case asBC_CMPu:
        case asBC_CMPIu: {
            const bool isU = (op == asBC_CMPu || op == asBC_CMPIu);
            // Fuse CMP + conditional branch when valueRegister is dead on both paths
            bool fused = false;
            asEBCInstr fusedBranchOp = asBC_MAXBYTECODE;
            int32_t fusedTgt = -1;
            if (i + 1 < n && !isTarget[i + 1]) {
                const auto nextOp = static_cast<asEBCInstr>(*body.instructions[i + 1] & 0xFFu);
                if (bc::IsConditionalBranch(nextOp)) {
                    const int32_t tgt = branchTarget(body.instructions[i + 1]);
                    if (tgt >= 0 && isVrDeadFrom(i + 2) && isVrDeadFrom(static_cast<size_t>(tgt))) {
                        fused = true;
                        fusedBranchOp = nextOp;
                        fusedTgt = tgt;
                    }
                }
            }
            x86::Gp gt, lt;
            if (!fused) {
                gt = cc.new_gp32("igt");
                lt = cc.new_gp32("ilt");
                cc.xor_(gt, gt);
                cc.xor_(lt, lt);
            }
            x86::Gp x = cc.new_gp32("icx");
            load32(asBC_SWORDARG0(bip), x);
            if (op == asBC_CMPi || op == asBC_CMPu) {
                x86::Gp y = cc.new_gp32("icy");
                load32(asBC_SWORDARG1(bip), y);
                cc.cmp(x, y);
            } else if (op == asBC_CMPIu) {
                cc.cmp(x, Imm(static_cast<uint32_t>(asBC_DWORDARG(bip))));
            } else {
                cc.cmp(x, Imm(asBC_INTARG(bip)));
            }
            if (fused) {
                const Label& dst = lbls[static_cast<size_t>(fusedTgt)];
                switch (fusedBranchOp) {
                case asBC_JZ:
                case asBC_JLowZ:  cc.jz(dst); break;
                case asBC_JNZ:
                case asBC_JLowNZ: cc.jnz(dst); break;
                case asBC_JS:     isU ? cc.jb(dst)  : cc.jl(dst); break;
                case asBC_JNS:    isU ? cc.jae(dst) : cc.jge(dst); break;
                case asBC_JP:     isU ? cc.ja(dst)  : cc.jg(dst); break;
                case asBC_JNP:    isU ? cc.jbe(dst) : cc.jle(dst); break;
                default: break;
                }
                ++i; // consumed branch instruction
                break;
            }
            cc.set(isU ? x86::CondCode::kUnsignedGT : x86::CondCode::kSignedGT, gt.r8());
            cc.set(isU ? x86::CondCode::kUnsignedLT : x86::CondCode::kSignedLT, lt.r8());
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
