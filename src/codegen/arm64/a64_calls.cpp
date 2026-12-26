#include "codegen/arm64/a64_emit_context.h"
#include "codegen/arm64/a64_local_cache.h"
#include "bytecode/helpers/object_helpers.h"
#include "bytecode/helpers/runtime_helpers.h"

#include <as_callfunc.h>
#include <as_scriptengine.h>
#include <as_scriptfunction.h>
#include <as_texts.h>

namespace asjit::codegen::a64be {

namespace {

bool EmitNativeDirectScriptCall(A64EmitContext& ctx,
                                size_t index,
                                asCScriptFunction* target,
                                const bc::Instruction& inst,
                                const asDWORD* ip) {
    using namespace asmjit;
    auto& cc = ctx.cc;
    const bool fastSimple = bc::helpers::CanFastCallSimpleScript(target);
    const bool nativeCandidate = fastSimple && target->funcType == asFUNC_SCRIPT && !ctx.IsTier1();

    Label slow;
    Label done;

    if (nativeCandidate) {
        slow = cc.new_label();
        done = cc.new_label();
        Label flushExit = cc.new_label();

        a64::Gp jitFn = cc.new_gp64("callJit");
        a64::Gp c = cc.new_gp64("callCtx");
        a64::Gp sp = cc.new_gp64("callSp");
        a64::Gp len = cc.new_gp32("callLen");
        a64::Gp savedLen = cc.new_gp32("callSavedLen");
        a64::Gp maxLen = cc.new_gp32("callMaxLen");
        a64::Gp tmp = cc.new_gp64("callTmp");
        a64::Gp dst = cc.new_gp64("callDst");
        a64::Gp blocks = cc.new_gp64("callBlocks");
        a64::Gp flag = cc.new_gp32("callFlag");

        Load8Z(cc, ctx.regs, bc::kRegDoProcessSuspend, flag);
        cc.cbnz(flag, slow);

        MovImmPtr(cc, tmp, target);
        Load64(cc, tmp, bc::kFnScriptData, jitFn);
        Load64(cc, jitFn, bc::kDataJitFunction, jitFn);
        cc.cbz(jitFn, slow);

        Load64(cc, ctx.regs, bc::kRegCtx, c);
        Load32(cc, c, bc::kCtxCallStack + bc::kArrayLength, len);
        CmpImmU32(cc, len, static_cast<uint32_t>(bc::helpers::kDefaultMaxDirectCallDepth * CALLSTACK_FRAME_SIZE));
        cc.b_hs(slow);
        Load32(cc, c, bc::kCtxCallStack + bc::kArrayMaxLength, maxLen);
        cc.cmp(len, maxLen);
        cc.b_hs(slow);

        Load64(cc, c, bc::kCtxStackBlocks + bc::kArrayData, blocks);
        a64::Gp sIdx = cc.new_gp32("stackIdx");
        Load32(cc, c, bc::kCtxStackIndex, sIdx);
        cc.ldr(blocks, a64::ptr(blocks, sIdx.x(), a64::lsl(bc::kPtrShift)));

        ctx.LoadSp(sp);
        const int64_t neededBytes = static_cast<int64_t>((target->scriptData->stackNeeded + RESERVE_STACK) * 4);
        SubImm64(cc, tmp, sp, neededBytes);
        cc.cmp(tmp, blocks);
        cc.b_lo(slow);

        // Push call state frame
        Load64(cc, c, bc::kCtxCallStack + bc::kArrayData, dst);
        a64::Gp frameOff = cc.new_gp64("frameOff");
        cc.lsl(frameOff, len.x(), bc::kPtrShift);
        cc.add(dst, dst, frameOff);

        Store64(cc, dst, bc::kCallFrameFpOff, ctx.fp);
        StoreImmPtr(cc, dst, bc::kCallFrameFuncOff, ctx.fn);
        StoreImmPtr(cc, dst, bc::kCallFramePcOff, ip + inst.size);
        Store64(cc, dst, bc::kCallFrameSpOff, sp);
        Store64(cc, dst, bc::kCallFrameStackIdxOff, sIdx.x());

        cc.mov(savedLen, len);
        AddImm32(cc, len, len, CALLSTACK_FRAME_SIZE);
        Store32(cc, c, bc::kCtxCallStack + bc::kArrayLength, len);

        // Setup callee frame
        StoreImmPtr(cc, c, bc::kCtxCurrentFunction, target);
        StoreImmPtr(cc, ctx.regs, bc::kRegProgramPointer, target->scriptData->byteCode.AddressOf());
        Store64(cc, ctx.regs, bc::kRegStackFramePointer, sp);

        for (asUINT v = 0; v < target->scriptData->variables.GetLength(); ++v) {
            const asSScriptVariable* var = target->scriptData->variables[v];
            if (var->stackOffset <= 0 || !var->onHeap ||
                !(var->type.IsObject() || var->type.IsFuncdef())) {
                continue;
            }
            StoreZero64(cc, sp, -static_cast<int64_t>(var->stackOffset) * 4);
        }

        const int64_t varBytes = static_cast<int64_t>(target->scriptData->variableSpace) * 4;
        SubImm64(cc, tmp, sp, varBytes);
        Store64(cc, ctx.regs, bc::kRegStackPointer, tmp);

        InvokeNode* nativeInv = nullptr;
        if (cc.invoke(Out(nativeInv), jitFn,
                      FuncSignature::build<void, asSVMRegisters*, asPWORD>()) != Error::kOk) {
            return false;
        }
        nativeInv->set_arg(0, ctx.regs);
        nativeInv->set_arg(1, Imm(1));

        a64::Gp status = cc.new_gp32("retStat");
        Load32(cc, c, bc::kCtxStatus, status);
        CmpImm32(cc, status, static_cast<int32_t>(asEXECUTION_ACTIVE));
        cc.b_ne(flushExit);
        a64::Gp curLen = cc.new_gp32("curLen");
        Load32(cc, c, bc::kCtxCallStack + bc::kArrayLength, curLen);
        cc.cmp(savedLen, curLen);
        cc.b_ne(flushExit);
        if (ctx.fa.catches.catchTarget[index] >= 0) {
            a64::Gp curPc = cc.new_gp64("curPc");
            a64::Gp nextPc = cc.new_gp64("nextPc");
            Load64(cc, ctx.regs, bc::kRegProgramPointer, curPc);
            MovImmPtr(cc, nextPc, ip + inst.size);
            cc.cmp(curPc, nextPc);
            cc.b_ne(flushExit);
        }
        cc.b(done);

        cc.bind(flushExit);
        ctx.FlushLocals();
        cc.b(ctx.exitLabel);

        cc.bind(slow);
    }

    InvokeNode* inv = nullptr;
    const auto helper = fastSimple ? &bc::helpers::FastCallSimpleScript : &bc::helpers::CallScriptFunction;
    if (ctx.SafeInvokePtr(Out(inv), reinterpret_cast<const void*>(helper),
                          FuncSignature::build<int, asSVMRegisters*, asCScriptFunction*, const asDWORD*>()) != Error::kOk) {
        return false;
    }
    a64::Gp res = cc.new_gp32("callRes");
    inv->set_arg(0, ctx.regs);
    inv->set_arg(1, Imm(reinterpret_cast<intptr_t>(target)));
    inv->set_arg(2, Imm(reinterpret_cast<intptr_t>(ip + inst.size)));
    inv->set_ret(0, res);
    cc.cbnz(res, ctx.exitLabel);
    if (nativeCandidate) cc.bind(done);
    return true;
}

EmitStatus EmitGuardedInlineCall(A64EmitContext& ctx,
                                 size_t index,
                                 const analysis::CallSitePlan& plan,
                                 const bc::Instruction& inst,
                                 const asDWORD* ip,
                                 bool isVirtual,
                                 bool isIndirect) {
    using namespace asmjit;
    auto& cc = ctx.cc;

    Label slow = cc.new_label();
    Label fastDone = cc.new_label();
    Label done = cc.new_label();

    a64::Gp susp = cc.new_gp32("gSusp");
    Load8Z(cc, ctx.regs, bc::kRegDoProcessSuspend, susp);
    cc.cbnz(susp, slow);

    if (isVirtual) {
        a64::Gp sp = cc.new_gp64("vSp");
        a64::Gp obj = cc.new_gp64("vObj");
        a64::Gp objType = cc.new_gp64("vType");
        a64::Gp expType = cc.new_gp64("vExpType");
        ctx.LoadSp(sp);
        cc.ldr(obj, a64::ptr(sp));
        cc.cbz(obj, slow);

        // 2-instruction inline exact-type guard
        Load64(cc, obj, bc::kScriptObjTypeOff, objType);
        MovImmPtr(cc, expType, plan.target->objectType);
        cc.cmp(objType, expType);
        if (plan.virtualSlot >= 0) {
            Label guardOk = cc.new_label();
            cc.b_eq(guardOk);
            a64::Gp matched = cc.new_gp32("vMatch");
            InvokeNode* guard = nullptr;
            if (ctx.InvokePtrNoFlush(Out(guard), reinterpret_cast<const void*>(&bc::helpers::MatchesVirtualMethod),
                                     FuncSignature::build<bool, void*, int, asCScriptFunction*>()) != Error::kOk) {
                return EmitStatus::Error;
            }
            guard->set_arg(0, obj);
            guard->set_arg(1, Imm(plan.virtualSlot));
            guard->set_arg(2, Imm(reinterpret_cast<intptr_t>(plan.target)));
            guard->set_ret(0, matched);
            cc.uxtb(matched, matched);
            cc.cbz(matched, slow);
            cc.bind(guardOk);
        } else {
            cc.b_ne(slow);
        }
        ctx.devirtCount++;
    } else if (isIndirect) {
        a64::Gp actual = cc.new_gp64("indFn");
        a64::Gp expected = cc.new_gp64("expFn");
        Load64(cc, ctx.fp, -static_cast<int64_t>(asBC_SWORDARG1(ip)) * 4, actual);
        MovImmPtr(cc, expected, plan.target);
        cc.cmp(actual, expected);
        cc.b_ne(slow);
        ctx.devirtCount++;
    }

    if (plan.kind == analysis::CallSitePlanKind::VirtualDevirtDirect ||
        plan.kind == analysis::CallSitePlanKind::IndirectDevirtDirect) {
        if (!EmitNativeDirectScriptCall(ctx, index, plan.target, inst, ip)) return EmitStatus::Error;
        cc.b(done);
    } else {
        if (!EmitInlineScriptBody(ctx, plan.body, fastDone)) return EmitStatus::Error;
        cc.bind(fastDone);
        if (plan.body.returnDwords != 0) {
            a64::Gp sp = cc.new_gp64("inlRetSp");
            ctx.LoadSp(sp);
            AddImm64(cc, sp, sp, static_cast<int64_t>(plan.body.returnDwords) * 4);
            ctx.StoreSp(sp);
        }
        ctx.StoreProgramPointer(ip + inst.size);
        cc.b(done);
    }

    cc.bind(slow);
    if (isVirtual || isIndirect) {
        if (!ctx.EmitHelperCall(inst, ip)) return EmitStatus::Error;
    } else {
        if (!EmitNativeDirectScriptCall(ctx, index, plan.target, inst, ip)) return EmitStatus::Error;
    }
    cc.bind(done);
    return EmitStatus::Success;
}

bool EmitFastSysCallSite(A64EmitContext& ctx,
                         size_t index,
                         const bc::Instruction& inst,
                         const asDWORD* ip,
                         asCScriptFunction* target,
                         const bc::helpers::FastSysPlan& plan,
                         bool allowVrForward) {
    using namespace asmjit;
    using bc::helpers::FastSysDispatch;
    auto& cc = ctx.cc;

    ctx.StoreProgramPointer(ip);

    a64::Gp sp;
    const int64_t popBytes = static_cast<int64_t>(plan.paramDwords) * 4;
    auto popSpNow = [&]() {
        if (popBytes != 0) {
            AddImm64(cc, sp, sp, popBytes);
            ctx.StoreSp(sp);
        }
    };

    bool hasRet32 = false;
    a64::Gp ret32;
    InvokeNode* inv = nullptr;

    switch (plan.kind) {
    case FastSysDispatch::I32_0_R32: {
        hasRet32 = true;
        ret32 = cc.new_gp32("fsRet32");
        if (ctx.InvokePtrNoFlush(Out(inv), plan.helper,
                                 FuncSignature::build<asDWORD, asSVMRegisters*, asCScriptFunction*>()) != Error::kOk) {
            return false;
        }
        inv->set_arg(0, ctx.regs);
        inv->set_arg(1, Imm(reinterpret_cast<intptr_t>(target)));
        inv->set_ret(0, ret32);
        break;
    }
    case FastSysDispatch::I32_1_R32: {
        hasRet32 = true;
        sp = cc.new_gp64("fsSp");
        a64::Gp a0 = cc.new_gp32("fsA0");
        ret32 = cc.new_gp32("fsRet32");
        ctx.LoadSp(sp);
        cc.ldr(a0, a64::ptr(sp));
        popSpNow();
        if (ctx.InvokePtrNoFlush(Out(inv), plan.helper,
                                 FuncSignature::build<asDWORD, asSVMRegisters*, asCScriptFunction*, asDWORD>()) != Error::kOk) {
            return false;
        }
        inv->set_arg(0, ctx.regs);
        inv->set_arg(1, Imm(reinterpret_cast<intptr_t>(target)));
        inv->set_arg(2, a0);
        inv->set_ret(0, ret32);
        break;
    }
    case FastSysDispatch::I32_2_R32: {
        hasRet32 = true;
        sp = cc.new_gp64("fsSp");
        a64::Gp a0 = cc.new_gp32("fsA0");
        a64::Gp a1 = cc.new_gp32("fsA1");
        ret32 = cc.new_gp32("fsRet32");
        ctx.LoadSp(sp);
        cc.ldr(a0, a64::ptr(sp));
        Load32(cc, sp, 4, a1);
        popSpNow();
        if (ctx.InvokePtrNoFlush(Out(inv), plan.helper,
                                 FuncSignature::build<asDWORD, asSVMRegisters*, asCScriptFunction*, asDWORD, asDWORD>()) != Error::kOk) {
            return false;
        }
        inv->set_arg(0, ctx.regs);
        inv->set_arg(1, Imm(reinterpret_cast<intptr_t>(target)));
        inv->set_arg(2, a0);
        inv->set_arg(3, a1);
        inv->set_ret(0, ret32);
        break;
    }
    case FastSysDispatch::I64_1_R64: {
        sp = cc.new_gp64("fsSp");
        a64::Gp a0 = cc.new_gp64("fsA0");
        a64::Gp ret64 = cc.new_gp64("fsRet64");
        ctx.LoadSp(sp);
        cc.ldr(a0, a64::ptr(sp));
        popSpNow();
        if (ctx.InvokePtrNoFlush(Out(inv), plan.helper,
                                 FuncSignature::build<asQWORD, asSVMRegisters*, asCScriptFunction*, asQWORD>()) != Error::kOk) {
            return false;
        }
        inv->set_arg(0, ctx.regs);
        inv->set_arg(1, Imm(reinterpret_cast<intptr_t>(target)));
        inv->set_arg(2, a0);
        inv->set_ret(0, ret64);
        Store64(cc, ctx.regs, bc::kRegValueRegister, ret64);
        break;
    }
    case FastSysDispatch::I64_2_R64: {
        sp = cc.new_gp64("fsSp");
        a64::Gp a0 = cc.new_gp64("fsA0");
        a64::Gp a1 = cc.new_gp64("fsA1");
        a64::Gp ret64 = cc.new_gp64("fsRet64");
        ctx.LoadSp(sp);
        cc.ldr(a0, a64::ptr(sp));
        Load64(cc, sp, 8, a1);
        popSpNow();
        if (ctx.InvokePtrNoFlush(Out(inv), plan.helper,
                                 FuncSignature::build<asQWORD, asSVMRegisters*, asCScriptFunction*, asQWORD, asQWORD>()) != Error::kOk) {
            return false;
        }
        inv->set_arg(0, ctx.regs);
        inv->set_arg(1, Imm(reinterpret_cast<intptr_t>(target)));
        inv->set_arg(2, a0);
        inv->set_arg(3, a1);
        inv->set_ret(0, ret64);
        Store64(cc, ctx.regs, bc::kRegValueRegister, ret64);
        break;
    }
    case FastSysDispatch::F32_1_RF32: {
        sp = cc.new_gp64("fsSp");
        a64::Vec a0 = cc.new_vec_s("fsF0");
        a64::Vec retF = cc.new_vec_s("fsRetF");
        ctx.LoadSp(sp);
        cc.ldr(a0, a64::ptr(sp));
        popSpNow();
        if (ctx.InvokePtrNoFlush(Out(inv), plan.helper,
                                 FuncSignature::build<float, asSVMRegisters*, asCScriptFunction*, float>()) != Error::kOk) {
            return false;
        }
        inv->set_arg(0, ctx.regs);
        inv->set_arg(1, Imm(reinterpret_cast<intptr_t>(target)));
        inv->set_arg(2, a0);
        inv->set_ret(0, retF);
        StoreFloat(cc, ctx.regs, bc::kRegValueRegister, retF);
        break;
    }
    case FastSysDispatch::F64_1_RF64: {
        sp = cc.new_gp64("fsSp");
        a64::Vec a0 = cc.new_vec_d("fsD0");
        a64::Vec retD = cc.new_vec_d("fsRetD");
        ctx.LoadSp(sp);
        cc.ldr(a0, a64::ptr(sp));
        popSpNow();
        if (ctx.InvokePtrNoFlush(Out(inv), plan.helper,
                                 FuncSignature::build<double, asSVMRegisters*, asCScriptFunction*, double>()) != Error::kOk) {
            return false;
        }
        inv->set_arg(0, ctx.regs);
        inv->set_arg(1, Imm(reinterpret_cast<intptr_t>(target)));
        inv->set_arg(2, a0);
        inv->set_ret(0, retD);
        StoreDouble(cc, ctx.regs, bc::kRegValueRegister, retD);
        break;
    }
    case FastSysDispatch::GenericFast: {
        if (ctx.InvokePtrNoFlush(Out(inv), plan.helper,
                                 FuncSignature::build<int, asSVMRegisters*, asCScriptFunction*>()) != Error::kOk) {
            return false;
        }
        inv->set_arg(0, ctx.regs);
        inv->set_arg(1, Imm(reinterpret_cast<intptr_t>(target)));
        if (popBytes != 0) {
            sp = cc.new_gp64("fsSp");
            ctx.LoadSp(sp);
            AddImm64(cc, sp, sp, popBytes);
            ctx.StoreSp(sp);
        }
        break;
    }
    default:
        return false;
    }

    ctx.StoreProgramPointer(ip + inst.size);

    if (hasRet32 && !allowVrForward) {
        Store32(cc, ctx.regs, bc::kRegValueRegister, ret32);
    }

    Label noSusp = cc.new_label();
    a64::Gp susp = cc.new_gp32("fsSusp");
    Load8Z(cc, ctx.regs, bc::kRegDoProcessSuspend, susp);
    cc.cbz(susp, noSusp);

    if (hasRet32 && allowVrForward) {
        Store32(cc, ctx.regs, bc::kRegValueRegister, ret32);
    }

    InvokeNode* fin = nullptr;
    const int32_t catchTgt = ctx.fa.catches.catchTarget[index];
    if (catchTgt >= 0) {
        if (ctx.SafeInvokePtr(Out(fin), reinterpret_cast<const void*>(&bc::helpers::FinishSystemCallAt),
                              FuncSignature::build<int, asSVMRegisters*, asCScriptFunction*,
                                                   const asSTryCatchInfo*, int>()) != Error::kOk) {
            return false;
        }
        fin->set_arg(0, ctx.regs);
        fin->set_arg(1, Imm(reinterpret_cast<intptr_t>(ctx.fn)));
        fin->set_arg(2, Imm(reinterpret_cast<intptr_t>(ctx.fa.catches.catchInfo[index])));
        fin->set_arg(3, Imm(ctx.fa.catches.catchNeedsCleanup[index]));
    } else {
        if (ctx.SafeInvokePtr(Out(fin), reinterpret_cast<const void*>(&bc::helpers::FinishSystemCall),
                              FuncSignature::build<int, asSVMRegisters*>()) != Error::kOk) {
            return false;
        }
        fin->set_arg(0, ctx.regs);
    }
    a64::Gp finRes = cc.new_gp32("finRes");
    fin->set_ret(0, finRes);
    if (catchTgt >= 0) {
        CmpImm32(cc, finRes, bc::kJitBcCaught);
        cc.b_eq(ctx.labels[static_cast<size_t>(catchTgt)]);
    }
    cc.cbnz(finRes, ctx.exitLabel);

    cc.bind(noSusp);
    if (hasRet32 && allowVrForward) {
        ctx.StoreVr32(ret32);
    }
    return true;
}

} // namespace

EmitStatus EmitCalls(A64EmitContext& ctx,
                     size_t index,
                     const bc::Instruction& inst,
                     const asDWORD* ip) {
    using namespace asmjit;
    auto& cc = ctx.cc;
    const auto& plan = ctx.fa.inlines.sites[index];

    switch (inst.op) {
    case asBC_ALLOC: {
        if (plan.kind != analysis::CallSitePlanKind::SimpleAllocCtor) {
            return EmitStatus::Unhandled;
        }
        Label slow = cc.new_label(), dstDone = cc.new_label(), done = cc.new_label();
        a64::Gp susp = cc.new_gp32("aSusp");
        Load8Z(cc, ctx.regs, bc::kRegDoProcessSuspend, susp);
        cc.cbnz(susp, slow);

        a64::Gp sp = cc.new_gp64("allocSp");
        a64::Gp obj = cc.new_gp64("allocObj");
        a64::Gp dst = cc.new_gp64("allocDst");
        a64::Gp ctorFrame = cc.new_gp64("ctorFrame");
        ctx.LoadSp(sp);
        ctx.StoreProgramPointer(ip);

        InvokeNode* inv = nullptr;
        if (ctx.InvokePtrNoFlush(Out(inv), reinterpret_cast<const void*>(&bc::helpers::CreateScriptObject),
                                 FuncSignature::build<void*, asSVMRegisters*, asCObjectType*>()) != Error::kOk) {
            return EmitStatus::Error;
        }
        inv->set_arg(0, ctx.regs);
        inv->set_arg(1, Imm(reinterpret_cast<intptr_t>(plan.factory.objectType)));
        inv->set_ret(0, obj);

        const int64_t argBytes = static_cast<int64_t>(plan.factory.constructor->GetSpaceNeededForArguments()) * 4;
        Load64(cc, sp, argBytes, dst);
        cc.cbz(dst, dstDone);
        cc.str(obj, a64::ptr(dst));
        cc.bind(dstDone);

        cc.sub(ctorFrame, sp, 8);
        cc.str(obj, a64::ptr(ctorFrame));
        if (!EmitSimpleConstructorBody(ctx, plan.factory.constructor, ctorFrame)) {
            return EmitStatus::Error;
        }
        if (argBytes != 0) AddImm64(cc, sp, sp, argBytes);
        ctx.StoreSp(sp);
        ctx.StoreProgramPointer(ip + inst.size);
        cc.b(done);

        cc.bind(slow);
        if (!ctx.EmitHelperCall(inst, ip)) return EmitStatus::Error;
        cc.bind(done);
        return EmitStatus::Success;
    }

    case asBC_CALL: {
        asCScriptFunction* target = ctx.engine->scriptFunctions[asBC_INTARG(ip)];
        if (plan.kind == analysis::CallSitePlanKind::SimpleFactory) {
            Label slow = cc.new_label(), done = cc.new_label();
            a64::Gp susp = cc.new_gp32("fSusp");
            Load8Z(cc, ctx.regs, bc::kRegDoProcessSuspend, susp);
            cc.cbnz(susp, slow);
            if (!EmitSimpleFactory(ctx, target, plan.factory, ip)) return EmitStatus::Error;
            ctx.StoreProgramPointer(ip + inst.size);
            cc.b(done);
            cc.bind(slow);
            if (!EmitNativeDirectScriptCall(ctx, index, target, inst, ip)) return EmitStatus::Error;
            cc.bind(done);
            return EmitStatus::Success;
        }
        if (plan.kind == analysis::CallSitePlanKind::DirectInline) {
            return EmitGuardedInlineCall(ctx, index, plan, inst, ip, false, false);
        }
        return EmitNativeDirectScriptCall(ctx, index, target, inst, ip) ? EmitStatus::Success : EmitStatus::Error;
    }

    case asBC_CALLINTF: {
        if (ctx.IsTier1() && ctx.entry) {
            hotspot::CallSiteProfile* prof = ctx.entry->FindCallSiteProfile(static_cast<uint32_t>(index));
            if (prof) {
                InvokeNode* inv = nullptr;
                if (ctx.SafeInvokePtr(Out(inv),
                                      reinterpret_cast<const void*>(&bc::helpers::CallInterfaceMethodProfiled),
                                      FuncSignature::build<int, asSVMRegisters*, const asDWORD*,
                                                           hotspot::CallSiteProfile*>()) != Error::kOk) {
                    return EmitStatus::Error;
                }
                a64::Gp res = cc.new_gp32("intfRes");
                inv->set_arg(0, ctx.regs);
                inv->set_arg(1, Imm(reinterpret_cast<intptr_t>(ip)));
                inv->set_arg(2, Imm(reinterpret_cast<intptr_t>(prof)));
                inv->set_ret(0, res);
                cc.cbnz(res, ctx.exitLabel);
                return EmitStatus::Success;
            }
        }
        if (plan.kind == analysis::CallSitePlanKind::VirtualDevirtInline ||
            plan.kind == analysis::CallSitePlanKind::VirtualDevirtDirect) {
            return EmitGuardedInlineCall(ctx, index, plan, inst, ip, true, false);
        }
        return EmitStatus::Unhandled;
    }

    case asBC_CallPtr: {
        if (ctx.IsTier1() && ctx.entry) {
            hotspot::CallSiteProfile* prof = ctx.entry->FindCallSiteProfile(static_cast<uint32_t>(index));
            if (prof) {
                a64::Gp fn = cc.new_gp64("ptrFn");
                Load64(cc, ctx.fp, -static_cast<int64_t>(asBC_SWORDARG1(ip)) * 4, fn);
                InvokeNode* inv = nullptr;
                if (ctx.SafeInvokePtr(Out(inv),
                                      reinterpret_cast<const void*>(&bc::helpers::CallFunctionPointerProfiled),
                                      FuncSignature::build<int, asSVMRegisters*, asCScriptFunction*,
                                                           const asDWORD*, const asDWORD*,
                                                           hotspot::CallSiteProfile*>()) != Error::kOk) {
                    return EmitStatus::Error;
                }
                a64::Gp res = cc.new_gp32("ptrRes");
                inv->set_arg(0, ctx.regs);
                inv->set_arg(1, fn);
                inv->set_arg(2, Imm(reinterpret_cast<intptr_t>(ip)));
                inv->set_arg(3, Imm(reinterpret_cast<intptr_t>(ip + inst.size)));
                inv->set_arg(4, Imm(reinterpret_cast<intptr_t>(prof)));
                inv->set_ret(0, res);
                cc.cbnz(res, ctx.exitLabel);
                return EmitStatus::Success;
            }
        }
        if (plan.kind == analysis::CallSitePlanKind::IndirectDevirtInline ||
            plan.kind == analysis::CallSitePlanKind::IndirectDevirtDirect) {
            return EmitGuardedInlineCall(ctx, index, plan, inst, ip, false, true);
        }
        if (plan.kind == analysis::CallSitePlanKind::IndirectDevirtFastSys && plan.target) {
            const auto fsPlan = bc::helpers::ResolveFastSysCall(plan.target);
            if (fsPlan.kind != bc::helpers::FastSysDispatch::None) {
                Label slow = cc.new_label(), done = cc.new_label();
                a64::Gp actual = cc.new_gp64("indFn");
                a64::Gp expected = cc.new_gp64("expFn");
                Load64(cc, ctx.fp, -static_cast<int64_t>(asBC_SWORDARG1(ip)) * 4, actual);
                MovImmPtr(cc, expected, plan.target);
                cc.cmp(actual, expected);
                cc.b_ne(slow);
                ctx.devirtCount++;

                if (!EmitFastSysCallSite(ctx, index, inst, ip, plan.target, fsPlan, false)) {
                    return EmitStatus::Error;
                }
                cc.b(done);

                cc.bind(slow);
                if (!ctx.EmitHelperCall(inst, ip)) return EmitStatus::Error;
                cc.bind(done);
                return EmitStatus::Success;
            }
        }
        return EmitStatus::Unhandled;
    }

    case asBC_CALLBND: {
        const asUINT impIdx = static_cast<asUINT>(asBC_INTARG(ip) & ~FUNC_IMPORTED);
        if (impIdx >= ctx.engine->importedFunctions.GetLength() || !ctx.engine->importedFunctions[impIdx]) {
            return EmitStatus::Unhandled;
        }
        auto* bindInfo = ctx.engine->importedFunctions[impIdx];
        const int boundId = bindInfo->boundFunctionId;
        if (boundId <= 0 || static_cast<asUINT>(boundId) >= ctx.engine->scriptFunctions.GetLength()) {
            return EmitStatus::Unhandled;
        }
        asCScriptFunction* bound = ctx.engine->scriptFunctions[boundId];
        const auto fsPlan = (bound && bound->funcType == asFUNC_SYSTEM)
                                ? bc::helpers::ResolveFastSysCall(bound)
                                : bc::helpers::FastSysPlan{};
        if (fsPlan.kind == bc::helpers::FastSysDispatch::None) {
            return EmitStatus::Unhandled;
        }

        Label slow = cc.new_label(), done = cc.new_label();
        a64::Gp idPtr = cc.new_gp64("bndIdPtr");
        a64::Gp curId = cc.new_gp32("bndCurId");
        MovImmPtr(cc, idPtr, &bindInfo->boundFunctionId);
        cc.ldr(curId, a64::ptr(idPtr));
        CmpImm32(cc, curId, boundId);
        cc.b_ne(slow);

        if (!EmitFastSysCallSite(ctx, index, inst, ip, bound, fsPlan, false)) {
            return EmitStatus::Error;
        }
        cc.b(done);

        cc.bind(slow);
        if (!ctx.EmitHelperCall(inst, ip)) return EmitStatus::Error;
        cc.bind(done);
        return EmitStatus::Success;
    }

    case asBC_CALLSYS: {
        asCScriptFunction* target = ctx.engine->scriptFunctions[asBC_INTARG(ip)];
        const auto fsPlan = bc::helpers::ResolveFastSysCall(target);
        if (fsPlan.kind != bc::helpers::FastSysDispatch::None) {
            return EmitFastSysCallSite(ctx, index, inst, ip, target, fsPlan, true)
                       ? EmitStatus::Success
                       : EmitStatus::Error;
        }

        ctx.StoreProgramPointer(ip);

        a64::Gp popDwords = cc.new_gp32("popDw");
        InvokeNode* inv = nullptr;
        if (ctx.SafeInvokePtr(Out(inv), reinterpret_cast<const void*>(&bc::helpers::InvokeSystemFunctionSafe),
                              FuncSignature::build<int, asSVMRegisters*, int>()) != Error::kOk) {
            return EmitStatus::Error;
        }
        inv->set_arg(0, ctx.regs);
        inv->set_arg(1, Imm(asBC_INTARG(ip)));
        inv->set_ret(0, popDwords);

        a64::Gp sp = cc.new_gp64("sysSp");
        a64::Gp pop64 = cc.new_gp64("pop64");
        ctx.LoadSp(sp);
        cc.sxtw(pop64, popDwords);
        cc.lsl(pop64, pop64, 2);
        cc.add(sp, sp, pop64);
        ctx.StoreSp(sp);
        ctx.StoreProgramPointer(ip + inst.size);

        Label done = cc.new_label();
        a64::Gp susp = cc.new_gp32("sysSusp");
        Load8Z(cc, ctx.regs, bc::kRegDoProcessSuspend, susp);
        cc.cbz(susp, done);

        InvokeNode* fin = nullptr;
        const int32_t catchTgt = ctx.fa.catches.catchTarget[index];
        if (catchTgt >= 0) {
            if (ctx.SafeInvokePtr(Out(fin), reinterpret_cast<const void*>(&bc::helpers::FinishSystemCallAt),
                                  FuncSignature::build<int, asSVMRegisters*, asCScriptFunction*,
                                                       const asSTryCatchInfo*, int>()) != Error::kOk) {
                return EmitStatus::Error;
            }
            fin->set_arg(0, ctx.regs);
            fin->set_arg(1, Imm(reinterpret_cast<intptr_t>(ctx.fn)));
            fin->set_arg(2, Imm(reinterpret_cast<intptr_t>(ctx.fa.catches.catchInfo[index])));
            fin->set_arg(3, Imm(ctx.fa.catches.catchNeedsCleanup[index]));
        } else {
            if (ctx.SafeInvokePtr(Out(fin), reinterpret_cast<const void*>(&bc::helpers::FinishSystemCall),
                                  FuncSignature::build<int, asSVMRegisters*>()) != Error::kOk) {
                return EmitStatus::Error;
            }
            fin->set_arg(0, ctx.regs);
        }

        a64::Gp finRes = cc.new_gp32("finRes");
        fin->set_ret(0, finRes);
        if (catchTgt >= 0) {
            CmpImm32(cc, finRes, bc::kJitBcCaught);
            cc.b_eq(ctx.labels[static_cast<size_t>(catchTgt)]);
        }
        cc.cbnz(finRes, ctx.exitLabel);
        cc.bind(done);
        return EmitStatus::Success;
    }

    case asBC_Thiscall1: {
        asCScriptFunction* target = ctx.engine->scriptFunctions[asBC_INTARG(ip)];
        const auto fastThis1 = bc::helpers::GetFastThisCall1Helper(target);
        if (!fastThis1) {
            return EmitStatus::Unhandled;
        }

        a64::Gp sp = cc.new_gp64("tcSp");
        a64::Gp obj = cc.new_gp64("tcObj");
        a64::Gp arg = cc.new_gp32("tcArg");
        a64::Gp retPtr = cc.new_gp64("tcRet");
        Label nonNull = cc.new_label();
        Label noSusp = cc.new_label();

        ctx.LoadSp(sp);
        cc.ldr(obj, a64::ptr(sp));
        cc.cbnz(obj, nonNull);
        if (!ctx.EmitInternalException(index, ip, TXT_NULL_POINTER_ACCESS)) return EmitStatus::Error;

        cc.bind(nonNull);
        Load32(cc, sp, 8, arg);
        cc.add(sp, sp, 12);
        ctx.StoreSp(sp);
        ctx.StoreProgramPointer(ip);

        InvokeNode* inv = nullptr;
        if (ctx.InvokePtrNoFlush(Out(inv), reinterpret_cast<const void*>(fastThis1),
                                 FuncSignature::build<void*, asSVMRegisters*, asCScriptFunction*, void*, int>()) != Error::kOk) {
            return EmitStatus::Error;
        }
        inv->set_arg(0, ctx.regs);
        inv->set_arg(1, Imm(reinterpret_cast<intptr_t>(target)));
        inv->set_arg(2, obj);
        inv->set_arg(3, arg);
        inv->set_ret(0, retPtr);

        ctx.StoreProgramPointer(ip + inst.size);

        a64::Gp susp = cc.new_gp32("tcSusp");
        Load8Z(cc, ctx.regs, bc::kRegDoProcessSuspend, susp);
        cc.cbz(susp, noSusp);

        Store64(cc, ctx.regs, bc::kRegValueRegister, retPtr);
        InvokeNode* fin = nullptr;
        const int32_t catchTgt = ctx.fa.catches.catchTarget[index];
        if (catchTgt >= 0) {
            if (ctx.SafeInvokePtr(Out(fin), reinterpret_cast<const void*>(&bc::helpers::FinishSystemCallAt),
                                  FuncSignature::build<int, asSVMRegisters*, asCScriptFunction*,
                                                       const asSTryCatchInfo*, int>()) != Error::kOk) {
                return EmitStatus::Error;
            }
            fin->set_arg(0, ctx.regs);
            fin->set_arg(1, Imm(reinterpret_cast<intptr_t>(ctx.fn)));
            fin->set_arg(2, Imm(reinterpret_cast<intptr_t>(ctx.fa.catches.catchInfo[index])));
            fin->set_arg(3, Imm(ctx.fa.catches.catchNeedsCleanup[index]));
        } else {
            if (ctx.SafeInvokePtr(Out(fin), reinterpret_cast<const void*>(&bc::helpers::FinishSystemCall),
                                  FuncSignature::build<int, asSVMRegisters*>()) != Error::kOk) {
                return EmitStatus::Error;
            }
            fin->set_arg(0, ctx.regs);
        }
        a64::Gp finRes = cc.new_gp32("tcFinRes");
        fin->set_ret(0, finRes);
        if (catchTgt >= 0) {
            CmpImm32(cc, finRes, bc::kJitBcCaught);
            cc.b_eq(ctx.labels[static_cast<size_t>(catchTgt)]);
        }
        cc.cbnz(finRes, ctx.exitLabel);

        cc.bind(noSusp);
        ctx.StoreVrPtr(retPtr);
        return EmitStatus::Success;
    }

    default:
        return EmitStatus::Unhandled;
    }
}

} // namespace asjit::codegen::a64be
