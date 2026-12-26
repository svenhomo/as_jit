#include "codegen/x86/x86_emit_context.h"
#include "codegen/x86/x86_local_cache.h"
#include "bytecode/helpers/object_helpers.h"
#include "bytecode/helpers/runtime_helpers.h"

#include <as_callfunc.h>
#include <as_scriptengine.h>
#include <as_scriptfunction.h>
#include <as_texts.h>

namespace asjit::codegen::x86be {

namespace {

bool EmitNativeDirectScriptCall(X86EmitContext& ctx,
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

        x86::Gp jitFn = cc.new_gp_ptr("callJit");
        x86::Gp c = cc.new_gp_ptr("callCtx");
        x86::Gp sp = cc.new_gp_ptr("callSp");
        x86::Gp len = cc.new_gp32("callLen");
        x86::Gp savedLen = cc.new_gp32("callSavedLen");
        x86::Gp tmp = cc.new_gp_ptr("callTmp");
        x86::Gp dst = cc.new_gp_ptr("callDst");
        x86::Gp blocks = cc.new_gp_ptr("callBlocks");

        cc.cmp(x86::byte_ptr(ctx.regs, bc::kRegDoProcessSuspend), 0);
        cc.jne(slow);

        ctx.MovImmPtr(tmp, target);
        cc.mov(jitFn, ctx.PtrMem(tmp, bc::kFnScriptData));
        cc.mov(jitFn, ctx.PtrMem(jitFn, bc::kDataJitFunction));
        cc.test(jitFn, jitFn);
        cc.jz(slow);

        cc.mov(c, ctx.PtrMem(ctx.regs, bc::kRegCtx));
        cc.mov(len, x86::dword_ptr(c, bc::kCtxCallStack + bc::kArrayLength));
        // Bound direct recursion depth so native stack never overflows
        cc.cmp(len, Imm(static_cast<uint32_t>(bc::helpers::kDefaultMaxDirectCallDepth * CALLSTACK_FRAME_SIZE)));
        cc.jae(slow);
        cc.cmp(len, x86::dword_ptr(c, bc::kCtxCallStack + bc::kArrayMaxLength));
        cc.jae(slow);

        cc.mov(blocks, ctx.PtrMem(c, bc::kCtxStackBlocks + bc::kArrayData));
        x86::Gp sIdx = cc.new_gp32("stackIdx");
        cc.mov(sIdx, x86::dword_ptr(c, bc::kCtxStackIndex));
        if constexpr (kIs64) {
            cc.mov(blocks, ctx.PtrMem(blocks, sIdx.r64(), bc::kPtrShift));
        } else {
            cc.mov(blocks, ctx.PtrMem(blocks, sIdx, bc::kPtrShift));
        }

        ctx.LoadSp(sp);
        const int32_t neededBytes = static_cast<int32_t>((target->scriptData->stackNeeded + RESERVE_STACK) * 4);
        cc.lea(tmp, x86::ptr(sp, -neededBytes));
        cc.cmp(tmp, blocks);
        cc.jb(slow);

        // Push call state frame
        cc.mov(dst, ctx.PtrMem(c, bc::kCtxCallStack + bc::kArrayData));
        if constexpr (kIs64) {
            cc.lea(dst, x86::ptr(dst, len.r64(), bc::kPtrShift));
        } else {
            cc.lea(dst, x86::ptr(dst, len, bc::kPtrShift));
        }
        cc.mov(ctx.PtrMem(dst, bc::kCallFrameFpOff), ctx.fp);
        ctx.StoreImmPtr(ctx.PtrMem(dst, bc::kCallFrameFuncOff), ctx.fn);
        ctx.StoreImmPtr(ctx.PtrMem(dst, bc::kCallFramePcOff), ip + inst.size);
        cc.mov(ctx.PtrMem(dst, bc::kCallFrameSpOff), sp);
        if constexpr (kIs64) {
            cc.mov(ctx.PtrMem(dst, bc::kCallFrameStackIdxOff), sIdx.r64());
        } else {
            cc.mov(ctx.PtrMem(dst, bc::kCallFrameStackIdxOff), sIdx);
        }

        cc.mov(savedLen, len);
        cc.add(len, CALLSTACK_FRAME_SIZE);
        cc.mov(x86::dword_ptr(c, bc::kCtxCallStack + bc::kArrayLength), len);

        // Setup callee frame
        ctx.StoreImmPtr(ctx.PtrMem(c, bc::kCtxCurrentFunction), target);
        ctx.StoreImmPtr(ctx.PtrMem(ctx.regs, bc::kRegProgramPointer),
                        target->scriptData->byteCode.AddressOf());
        cc.mov(ctx.PtrMem(ctx.regs, bc::kRegStackFramePointer), sp);

        for (asUINT v = 0; v < target->scriptData->variables.GetLength(); ++v) {
            const asSScriptVariable* var = target->scriptData->variables[v];
            if (var->stackOffset <= 0 || !var->onHeap ||
                !(var->type.IsObject() || var->type.IsFuncdef())) {
                continue;
            }
            cc.mov(ctx.PtrMem(sp, -var->stackOffset * 4), 0);
        }

        const int32_t varBytes = static_cast<int32_t>(target->scriptData->variableSpace * 4);
        cc.lea(tmp, x86::ptr(sp, -varBytes));
        cc.mov(ctx.PtrMem(ctx.regs, bc::kRegStackPointer), tmp);

        InvokeNode* nativeInv = nullptr;
        if (cc.invoke(Out(nativeInv), jitFn,
                      FuncSignature::build<void, asSVMRegisters*, asPWORD>()) != Error::kOk) {
            return false;
        }
        nativeInv->set_arg(0, ctx.regs);
        nativeInv->set_arg(1, Imm(1));

        cc.cmp(x86::dword_ptr(c, bc::kCtxStatus), static_cast<int32_t>(asEXECUTION_ACTIVE));
        cc.jne(flushExit);
        cc.cmp(savedLen, x86::dword_ptr(c, bc::kCtxCallStack + bc::kArrayLength));
        cc.jne(flushExit);
        if (ctx.fa.catches.catchTarget[index] >= 0) {
            x86::Gp nextPc = cc.new_gp_ptr("nextPc");
            ctx.MovImmPtr(nextPc, ip + inst.size);
            cc.cmp(ctx.PtrMem(ctx.regs, bc::kRegProgramPointer), nextPc);
            cc.jne(flushExit);
        }
        cc.jmp(done);

        cc.bind(flushExit);
        ctx.FlushLocals();
        cc.jmp(ctx.exitLabel);

        cc.bind(slow);
    }

    InvokeNode* inv = nullptr;
    const auto helper = fastSimple ? &bc::helpers::FastCallSimpleScript : &bc::helpers::CallScriptFunction;
    if (ctx.SafeInvoke(Out(inv), Imm(reinterpret_cast<intptr_t>(helper)),
                       FuncSignature::build<int, asSVMRegisters*, asCScriptFunction*, const asDWORD*>()) != Error::kOk) {
        return false;
    }
    x86::Gp res = cc.new_gp32("callRes");
    inv->set_arg(0, ctx.regs);
    inv->set_arg(1, Imm(reinterpret_cast<intptr_t>(target)));
    inv->set_arg(2, Imm(reinterpret_cast<intptr_t>(ip + inst.size)));
    inv->set_ret(0, res);
    cc.test(res, res);
    cc.jnz(ctx.exitLabel);
    if (nativeCandidate) cc.bind(done);
    return true;
}

EmitStatus EmitGuardedInlineCall(X86EmitContext& ctx,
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

    cc.cmp(x86::byte_ptr(ctx.regs, bc::kRegDoProcessSuspend), 0);
    cc.jne(slow);

    if (isVirtual) {
        x86::Gp sp = cc.new_gp_ptr("vSp");
        x86::Gp obj = cc.new_gp_ptr("vObj");
        x86::Gp objType = cc.new_gp_ptr("vType");
        x86::Gp expType = cc.new_gp_ptr("vExpType");
        ctx.LoadSp(sp);
        cc.mov(obj, ctx.PtrMem(sp));
        cc.test(obj, obj);
        cc.jz(slow);

        // 2-instruction inline exact-type guard (skips C++ MatchesVirtualMethod in 99.9% of monomorphic calls)
        cc.mov(objType, ctx.PtrMem(obj, bc::kScriptObjTypeOff));
        ctx.MovImmPtr(expType, plan.target->objectType);
        cc.cmp(objType, expType);
        if (plan.virtualSlot >= 0) {
            Label guardOk = cc.new_label();
            cc.je(guardOk);
            x86::Gp matched = cc.new_gp32("vMatch");
            InvokeNode* guard = nullptr;
            if (ctx.InvokeNoFlush(Out(guard), Imm(reinterpret_cast<intptr_t>(&bc::helpers::MatchesVirtualMethod)),
                                  FuncSignature::build<bool, void*, int, asCScriptFunction*>()) != Error::kOk) {
                return EmitStatus::Error;
            }
            guard->set_arg(0, obj);
            guard->set_arg(1, Imm(plan.virtualSlot));
            guard->set_arg(2, Imm(reinterpret_cast<intptr_t>(plan.target)));
            guard->set_ret(0, matched);
            cc.test(matched.r8(), matched.r8());
            cc.jz(slow);
            cc.bind(guardOk);
        } else {
            cc.jne(slow);
        }
        ctx.devirtCount++;
    } else if (isIndirect) {
        x86::Gp actual = cc.new_gp_ptr("indFn");
        x86::Gp expected = cc.new_gp_ptr("expFn");
        cc.mov(actual, ctx.PtrMem(ctx.fp, -asBC_SWORDARG1(ip) * 4));
        ctx.MovImmPtr(expected, plan.target);
        cc.cmp(actual, expected);
        cc.jne(slow);
        ctx.devirtCount++;
    }

    if (plan.kind == analysis::CallSitePlanKind::VirtualDevirtDirect ||
        plan.kind == analysis::CallSitePlanKind::IndirectDevirtDirect) {
        if (!EmitNativeDirectScriptCall(ctx, index, plan.target, inst, ip)) return EmitStatus::Error;
        cc.jmp(done);
    } else {
        if (!EmitInlineScriptBody(ctx, plan.body, fastDone)) return EmitStatus::Error;
        cc.bind(fastDone);
        if (plan.body.returnDwords != 0) {
            x86::Gp sp = cc.new_gp_ptr("inlRetSp");
            ctx.LoadSp(sp);
            cc.add(sp, plan.body.returnDwords * 4);
            ctx.StoreSp(sp);
        }
        ctx.StoreImmPtr(ctx.PtrMem(ctx.regs, bc::kRegProgramPointer), ip + inst.size);
        cc.jmp(done);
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

bool EmitFastSysCallSite(X86EmitContext& ctx,
                         size_t index,
                         const bc::Instruction& inst,
                         const asDWORD* ip,
                         asCScriptFunction* target,
                         const bc::helpers::FastSysPlan& plan,
                         bool allowVrForward) {
    using namespace asmjit;
    using bc::helpers::FastSysDispatch;
    auto& cc = ctx.cc;

    ctx.StoreImmPtr(ctx.PtrMem(ctx.regs, bc::kRegProgramPointer), ip);

    x86::Gp sp;
    const int32_t popBytes = plan.paramDwords * 4;
    auto popSpNow = [&]() {
        if (popBytes != 0) {
            cc.add(sp, popBytes);
            ctx.StoreSp(sp);
        }
    };

    bool hasRet32 = false;
    x86::Gp ret32;
    InvokeNode* inv = nullptr;

    switch (plan.kind) {
    case FastSysDispatch::I32_0_R32: {
        hasRet32 = true;
        ret32 = cc.new_gp32("fsRet32");
        if (ctx.InvokeNoFlush(Out(inv), Imm(reinterpret_cast<intptr_t>(plan.helper)),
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
        sp = cc.new_gp_ptr("fsSp");
        x86::Gp a0 = cc.new_gp32("fsA0");
        ret32 = cc.new_gp32("fsRet32");
        ctx.LoadSp(sp);
        cc.mov(a0, x86::dword_ptr(sp));
        popSpNow();
        if (ctx.InvokeNoFlush(Out(inv), Imm(reinterpret_cast<intptr_t>(plan.helper)),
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
        sp = cc.new_gp_ptr("fsSp");
        x86::Gp a0 = cc.new_gp32("fsA0");
        x86::Gp a1 = cc.new_gp32("fsA1");
        ret32 = cc.new_gp32("fsRet32");
        ctx.LoadSp(sp);
        cc.mov(a0, x86::dword_ptr(sp));
        cc.mov(a1, x86::dword_ptr(sp, 4));
        popSpNow();
        if (ctx.InvokeNoFlush(Out(inv), Imm(reinterpret_cast<intptr_t>(plan.helper)),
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
        if constexpr (kIs64) {
            sp = cc.new_gp_ptr("fsSp");
            x86::Gp a0 = cc.new_gp64("fsA0");
            x86::Gp ret64 = cc.new_gp64("fsRet64");
            ctx.LoadSp(sp);
            cc.mov(a0, x86::qword_ptr(sp));
            popSpNow();
            if (ctx.InvokeNoFlush(Out(inv), Imm(reinterpret_cast<intptr_t>(plan.helper)),
                                  FuncSignature::build<asQWORD, asSVMRegisters*, asCScriptFunction*, asQWORD>()) != Error::kOk) {
                return false;
            }
            inv->set_arg(0, ctx.regs);
            inv->set_arg(1, Imm(reinterpret_cast<intptr_t>(target)));
            inv->set_arg(2, a0);
            inv->set_ret(0, ret64);
            cc.mov(x86::qword_ptr(ctx.regs, bc::kRegValueRegister), ret64);
            break;
        }
        return false;
    }
    case FastSysDispatch::I64_2_R64: {
        if constexpr (kIs64) {
            sp = cc.new_gp_ptr("fsSp");
            x86::Gp a0 = cc.new_gp64("fsA0");
            x86::Gp a1 = cc.new_gp64("fsA1");
            x86::Gp ret64 = cc.new_gp64("fsRet64");
            ctx.LoadSp(sp);
            cc.mov(a0, x86::qword_ptr(sp));
            cc.mov(a1, x86::qword_ptr(sp, 8));
            popSpNow();
            if (ctx.InvokeNoFlush(Out(inv), Imm(reinterpret_cast<intptr_t>(plan.helper)),
                                  FuncSignature::build<asQWORD, asSVMRegisters*, asCScriptFunction*, asQWORD, asQWORD>()) != Error::kOk) {
                return false;
            }
            inv->set_arg(0, ctx.regs);
            inv->set_arg(1, Imm(reinterpret_cast<intptr_t>(target)));
            inv->set_arg(2, a0);
            inv->set_arg(3, a1);
            inv->set_ret(0, ret64);
            cc.mov(x86::qword_ptr(ctx.regs, bc::kRegValueRegister), ret64);
            break;
        }
        return false;
    }
    case FastSysDispatch::F32_1_RF32: {
        if constexpr (kIs64) {
            sp = cc.new_gp_ptr("fsSp");
            x86::Vec a0 = cc.new_xmm_ss("fsF0");
            x86::Vec retF = cc.new_xmm_ss("fsRetF");
            ctx.LoadSp(sp);
            if (ctx.UseAvx()) cc.vmovss(a0, x86::dword_ptr(sp));
            else              cc.movss(a0, x86::dword_ptr(sp));
            popSpNow();
            if (ctx.InvokeNoFlush(Out(inv), Imm(reinterpret_cast<intptr_t>(plan.helper)),
                                  FuncSignature::build<float, asSVMRegisters*, asCScriptFunction*, float>()) != Error::kOk) {
                return false;
            }
            inv->set_arg(0, ctx.regs);
            inv->set_arg(1, Imm(reinterpret_cast<intptr_t>(target)));
            inv->set_arg(2, a0);
            inv->set_ret(0, retF);
            if (ctx.UseAvx()) cc.vmovss(x86::dword_ptr(ctx.regs, bc::kRegValueRegister), retF);
            else              cc.movss(x86::dword_ptr(ctx.regs, bc::kRegValueRegister), retF);
            break;
        }
        return false;
    }
    case FastSysDispatch::F64_1_RF64: {
        if constexpr (kIs64) {
            sp = cc.new_gp_ptr("fsSp");
            x86::Vec a0 = cc.new_xmm_sd("fsD0");
            x86::Vec retD = cc.new_xmm_sd("fsRetD");
            ctx.LoadSp(sp);
            if (ctx.UseAvx()) cc.vmovsd(a0, x86::qword_ptr(sp));
            else              cc.movsd(a0, x86::qword_ptr(sp));
            popSpNow();
            if (ctx.InvokeNoFlush(Out(inv), Imm(reinterpret_cast<intptr_t>(plan.helper)),
                                  FuncSignature::build<double, asSVMRegisters*, asCScriptFunction*, double>()) != Error::kOk) {
                return false;
            }
            inv->set_arg(0, ctx.regs);
            inv->set_arg(1, Imm(reinterpret_cast<intptr_t>(target)));
            inv->set_arg(2, a0);
            inv->set_ret(0, retD);
            if (ctx.UseAvx()) cc.vmovsd(x86::qword_ptr(ctx.regs, bc::kRegValueRegister), retD);
            else              cc.movsd(x86::qword_ptr(ctx.regs, bc::kRegValueRegister), retD);
            break;
        }
        return false;
    }
    case FastSysDispatch::GenericFast: {
        if (ctx.InvokeNoFlush(Out(inv), Imm(reinterpret_cast<intptr_t>(plan.helper)),
                              FuncSignature::build<int, asSVMRegisters*, asCScriptFunction*>()) != Error::kOk) {
            return false;
        }
        inv->set_arg(0, ctx.regs);
        inv->set_arg(1, Imm(reinterpret_cast<intptr_t>(target)));
        if (popBytes != 0) {
            sp = cc.new_gp_ptr("fsSp");
            ctx.LoadSp(sp);
            cc.add(sp, popBytes);
            ctx.StoreSp(sp);
        }
        break;
    }
    default:
        return false;
    }

    ctx.StoreImmPtr(ctx.PtrMem(ctx.regs, bc::kRegProgramPointer), ip + inst.size);

    if (hasRet32 && !allowVrForward) {
        cc.mov(x86::dword_ptr(ctx.regs, bc::kRegValueRegister), ret32);
    }

    Label noSusp = cc.new_label();
    cc.cmp(x86::byte_ptr(ctx.regs, bc::kRegDoProcessSuspend), 0);
    cc.je(noSusp);

    if (hasRet32 && allowVrForward) {
        cc.mov(x86::dword_ptr(ctx.regs, bc::kRegValueRegister), ret32);
    }

    InvokeNode* fin = nullptr;
    const int32_t catchTgt = ctx.fa.catches.catchTarget[index];
    if (catchTgt >= 0) {
        if (ctx.SafeInvoke(Out(fin), Imm(reinterpret_cast<intptr_t>(&bc::helpers::FinishSystemCallAt)),
                           FuncSignature::build<int, asSVMRegisters*, asCScriptFunction*,
                                                const asSTryCatchInfo*, int>()) != Error::kOk) {
            return false;
        }
        fin->set_arg(0, ctx.regs);
        fin->set_arg(1, Imm(reinterpret_cast<intptr_t>(ctx.fn)));
        fin->set_arg(2, Imm(reinterpret_cast<intptr_t>(ctx.fa.catches.catchInfo[index])));
        fin->set_arg(3, Imm(ctx.fa.catches.catchNeedsCleanup[index]));
    } else {
        if (ctx.SafeInvoke(Out(fin), Imm(reinterpret_cast<intptr_t>(&bc::helpers::FinishSystemCall)),
                           FuncSignature::build<int, asSVMRegisters*>()) != Error::kOk) {
            return false;
        }
        fin->set_arg(0, ctx.regs);
    }
    x86::Gp finRes = cc.new_gp32("finRes");
    fin->set_ret(0, finRes);
    if (catchTgt >= 0) {
        cc.cmp(finRes, bc::kJitBcCaught);
        cc.je(ctx.labels[static_cast<size_t>(catchTgt)]);
    }
    cc.test(finRes, finRes);
    cc.jnz(ctx.exitLabel);

    cc.bind(noSusp);
    if (hasRet32 && allowVrForward) {
        ctx.StoreVr32(ret32);
    }
    return true;
}

} // namespace

EmitStatus EmitCalls(X86EmitContext& ctx,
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
        cc.cmp(x86::byte_ptr(ctx.regs, bc::kRegDoProcessSuspend), 0);
        cc.jne(slow);

        x86::Gp sp = cc.new_gp_ptr("allocSp");
        x86::Gp obj = cc.new_gp_ptr("allocObj");
        x86::Gp dst = cc.new_gp_ptr("allocDst");
        x86::Gp ctorFrame = cc.new_gp_ptr("ctorFrame");
        ctx.LoadSp(sp);
        ctx.StoreImmPtr(ctx.PtrMem(ctx.regs, bc::kRegProgramPointer), ip);

        InvokeNode* inv = nullptr;
        if (ctx.InvokeNoFlush(Out(inv), Imm(reinterpret_cast<intptr_t>(&bc::helpers::CreateScriptObject)),
                              FuncSignature::build<void*, asSVMRegisters*, asCObjectType*>()) != Error::kOk) {
            return EmitStatus::Error;
        }
        inv->set_arg(0, ctx.regs);
        inv->set_arg(1, Imm(reinterpret_cast<intptr_t>(plan.factory.objectType)));
        inv->set_ret(0, obj);

        const int32_t argDwords = plan.factory.constructor->GetSpaceNeededForArguments();
        cc.mov(dst, ctx.PtrMem(sp, argDwords * 4));
        cc.test(dst, dst);
        cc.jz(dstDone);
        cc.mov(ctx.PtrMem(dst), obj);
        cc.bind(dstDone);

        cc.mov(ctorFrame, sp);
        cc.sub(ctorFrame, static_cast<int32_t>(bc::kPtrSize));
        cc.mov(ctx.PtrMem(ctorFrame), obj);
        if (!EmitSimpleConstructorBody(ctx, plan.factory.constructor, ctorFrame)) {
            return EmitStatus::Error;
        }
        if (argDwords != 0) cc.add(sp, argDwords * 4);
        ctx.StoreSp(sp);
        ctx.StoreImmPtr(ctx.PtrMem(ctx.regs, bc::kRegProgramPointer), ip + inst.size);
        cc.jmp(done);

        cc.bind(slow);
        if (!ctx.EmitHelperCall(inst, ip)) return EmitStatus::Error;
        cc.bind(done);
        return EmitStatus::Success;
    }

    case asBC_CALL: {
        asCScriptFunction* target = ctx.engine->scriptFunctions[asBC_INTARG(ip)];
        if (plan.kind == analysis::CallSitePlanKind::SimpleFactory) {
            Label slow = cc.new_label(), done = cc.new_label();
            cc.cmp(x86::byte_ptr(ctx.regs, bc::kRegDoProcessSuspend), 0);
            cc.jne(slow);
            if (!EmitSimpleFactory(ctx, target, plan.factory, ip)) return EmitStatus::Error;
            ctx.StoreImmPtr(ctx.PtrMem(ctx.regs, bc::kRegProgramPointer), ip + inst.size);
            cc.jmp(done);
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
                if (ctx.SafeInvoke(Out(inv),
                                   Imm(reinterpret_cast<intptr_t>(&bc::helpers::CallInterfaceMethodProfiled)),
                                   FuncSignature::build<int, asSVMRegisters*, const asDWORD*,
                                                        hotspot::CallSiteProfile*>()) != Error::kOk) {
                    return EmitStatus::Error;
                }
                x86::Gp res = cc.new_gp32("intfRes");
                inv->set_arg(0, ctx.regs);
                inv->set_arg(1, Imm(reinterpret_cast<intptr_t>(ip)));
                inv->set_arg(2, Imm(reinterpret_cast<intptr_t>(prof)));
                inv->set_ret(0, res);
                cc.test(res, res);
                cc.jnz(ctx.exitLabel);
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
                x86::Gp fn = cc.new_gp_ptr("ptrFn");
                cc.mov(fn, ctx.PtrMem(ctx.fp, -asBC_SWORDARG1(ip) * 4));
                InvokeNode* inv = nullptr;
                if (ctx.SafeInvoke(Out(inv),
                                   Imm(reinterpret_cast<intptr_t>(&bc::helpers::CallFunctionPointerProfiled)),
                                   FuncSignature::build<int, asSVMRegisters*, asCScriptFunction*,
                                                        const asDWORD*, const asDWORD*,
                                                        hotspot::CallSiteProfile*>()) != Error::kOk) {
                    return EmitStatus::Error;
                }
                x86::Gp res = cc.new_gp32("ptrRes");
                inv->set_arg(0, ctx.regs);
                inv->set_arg(1, fn);
                inv->set_arg(2, Imm(reinterpret_cast<intptr_t>(ip)));
                inv->set_arg(3, Imm(reinterpret_cast<intptr_t>(ip + inst.size)));
                inv->set_arg(4, Imm(reinterpret_cast<intptr_t>(prof)));
                inv->set_ret(0, res);
                cc.test(res, res);
                cc.jnz(ctx.exitLabel);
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
                x86::Gp actual = cc.new_gp_ptr("indFn");
                x86::Gp expected = cc.new_gp_ptr("expFn");
                cc.mov(actual, ctx.PtrMem(ctx.fp, -asBC_SWORDARG1(ip) * 4));
                ctx.MovImmPtr(expected, plan.target);
                cc.cmp(actual, expected);
                cc.jne(slow);
                ctx.devirtCount++;

                if (!EmitFastSysCallSite(ctx, index, inst, ip, plan.target, fsPlan, false)) {
                    return EmitStatus::Error;
                }
                cc.jmp(done);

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
        x86::Gp idPtr = cc.new_gp_ptr("bndIdPtr");
        ctx.MovImmPtr(idPtr, &bindInfo->boundFunctionId);
        cc.cmp(x86::dword_ptr(idPtr), Imm(boundId));
        cc.jne(slow);

        if (!EmitFastSysCallSite(ctx, index, inst, ip, bound, fsPlan, false)) {
            return EmitStatus::Error;
        }
        cc.jmp(done);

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

        ctx.StoreImmPtr(ctx.PtrMem(ctx.regs, bc::kRegProgramPointer), ip);

        x86::Gp popDwords = cc.new_gp32("popDw");
        InvokeNode* inv = nullptr;
        if (ctx.SafeInvoke(Out(inv), Imm(reinterpret_cast<intptr_t>(&bc::helpers::InvokeSystemFunctionSafe)),
                           FuncSignature::build<int, asSVMRegisters*, int>()) != Error::kOk) {
            return EmitStatus::Error;
        }
        inv->set_arg(0, ctx.regs);
        inv->set_arg(1, Imm(asBC_INTARG(ip)));
        inv->set_ret(0, popDwords);

        x86::Gp sp = cc.new_gp_ptr("sysSp");
        ctx.LoadSp(sp);
        if constexpr (kIs64) {
            x86::Gp pop64 = cc.new_gp64("pop64");
            cc.movsxd(pop64, popDwords);
            cc.shl(pop64, 2);
            cc.add(sp, pop64);
        } else {
            cc.shl(popDwords, 2);
            cc.add(sp, popDwords);
        }
        ctx.StoreSp(sp);
        ctx.StoreImmPtr(ctx.PtrMem(ctx.regs, bc::kRegProgramPointer), ip + inst.size);

        Label done = cc.new_label();
        cc.cmp(x86::byte_ptr(ctx.regs, bc::kRegDoProcessSuspend), 0);
        cc.je(done);

        InvokeNode* fin = nullptr;
        const int32_t catchTgt = ctx.fa.catches.catchTarget[index];
        if (catchTgt >= 0) {
            if (ctx.SafeInvoke(Out(fin), Imm(reinterpret_cast<intptr_t>(&bc::helpers::FinishSystemCallAt)),
                               FuncSignature::build<int, asSVMRegisters*, asCScriptFunction*,
                                                    const asSTryCatchInfo*, int>()) != Error::kOk) {
                return EmitStatus::Error;
            }
            fin->set_arg(0, ctx.regs);
            fin->set_arg(1, Imm(reinterpret_cast<intptr_t>(ctx.fn)));
            fin->set_arg(2, Imm(reinterpret_cast<intptr_t>(ctx.fa.catches.catchInfo[index])));
            fin->set_arg(3, Imm(ctx.fa.catches.catchNeedsCleanup[index]));
        } else {
            if (ctx.SafeInvoke(Out(fin), Imm(reinterpret_cast<intptr_t>(&bc::helpers::FinishSystemCall)),
                               FuncSignature::build<int, asSVMRegisters*>()) != Error::kOk) {
                return EmitStatus::Error;
            }
            fin->set_arg(0, ctx.regs);
        }

        x86::Gp finRes = cc.new_gp32("finRes");
        fin->set_ret(0, finRes);
        if (catchTgt >= 0) {
            cc.cmp(finRes, bc::kJitBcCaught);
            cc.je(ctx.labels[static_cast<size_t>(catchTgt)]);
        }
        cc.test(finRes, finRes);
        cc.jnz(ctx.exitLabel);
        cc.bind(done);
        return EmitStatus::Success;
    }

    case asBC_Thiscall1: {
        asCScriptFunction* target = ctx.engine->scriptFunctions[asBC_INTARG(ip)];
        const auto fastThis1 = bc::helpers::GetFastThisCall1Helper(target);
        if (!fastThis1) {
            return EmitStatus::Unhandled;
        }

        x86::Gp sp = cc.new_gp_ptr("tcSp");
        x86::Gp obj = cc.new_gp_ptr("tcObj");
        x86::Gp arg = cc.new_gp32("tcArg");
        x86::Gp retPtr = cc.new_gp_ptr("tcRet");
        Label nonNull = cc.new_label();
        Label noSusp = cc.new_label();

        ctx.LoadSp(sp);
        cc.mov(obj, ctx.PtrMem(sp));
        cc.test(obj, obj);
        cc.jnz(nonNull);
        if (!ctx.EmitInternalException(index, ip, TXT_NULL_POINTER_ACCESS)) return EmitStatus::Error;

        cc.bind(nonNull);
        cc.mov(arg, x86::dword_ptr(sp, static_cast<int32_t>(bc::kPtrSize)));
        cc.add(sp, static_cast<int32_t>(bc::kPtrSize + 4));
        ctx.StoreSp(sp);
        ctx.StoreImmPtr(ctx.PtrMem(ctx.regs, bc::kRegProgramPointer), ip);

        InvokeNode* inv = nullptr;
        if (ctx.InvokeNoFlush(Out(inv), Imm(reinterpret_cast<intptr_t>(fastThis1)),
                              FuncSignature::build<void*, asSVMRegisters*, asCScriptFunction*, void*, int>()) != Error::kOk) {
            return EmitStatus::Error;
        }
        inv->set_arg(0, ctx.regs);
        inv->set_arg(1, Imm(reinterpret_cast<intptr_t>(target)));
        inv->set_arg(2, obj);
        inv->set_arg(3, arg);
        inv->set_ret(0, retPtr);

        ctx.StoreImmPtr(ctx.PtrMem(ctx.regs, bc::kRegProgramPointer), ip + inst.size);

        cc.cmp(x86::byte_ptr(ctx.regs, bc::kRegDoProcessSuspend), 0);
        cc.je(noSusp);

        // Cold path: materialize valueRegister before FinishSystemCall / suspend / catch
        cc.mov(ctx.PtrMem(ctx.regs, bc::kRegValueRegister), retPtr);
        InvokeNode* fin = nullptr;
        const int32_t catchTgt = ctx.fa.catches.catchTarget[index];
        if (catchTgt >= 0) {
            if (ctx.SafeInvoke(Out(fin), Imm(reinterpret_cast<intptr_t>(&bc::helpers::FinishSystemCallAt)),
                               FuncSignature::build<int, asSVMRegisters*, asCScriptFunction*,
                                                    const asSTryCatchInfo*, int>()) != Error::kOk) {
                return EmitStatus::Error;
            }
            fin->set_arg(0, ctx.regs);
            fin->set_arg(1, Imm(reinterpret_cast<intptr_t>(ctx.fn)));
            fin->set_arg(2, Imm(reinterpret_cast<intptr_t>(ctx.fa.catches.catchInfo[index])));
            fin->set_arg(3, Imm(ctx.fa.catches.catchNeedsCleanup[index]));
        } else {
            if (ctx.SafeInvoke(Out(fin), Imm(reinterpret_cast<intptr_t>(&bc::helpers::FinishSystemCall)),
                               FuncSignature::build<int, asSVMRegisters*>()) != Error::kOk) {
                return EmitStatus::Error;
            }
            fin->set_arg(0, ctx.regs);
        }
        x86::Gp finRes = cc.new_gp32("tcFinRes");
        fin->set_ret(0, finRes);
        if (catchTgt >= 0) {
            cc.cmp(finRes, bc::kJitBcCaught);
            cc.je(ctx.labels[static_cast<size_t>(catchTgt)]);
        }
        cc.test(finRes, finRes);
        cc.jnz(ctx.exitLabel);

        cc.bind(noSusp);
        ctx.StoreVrPtr(retPtr);
        return EmitStatus::Success;
    }

    default:
        return EmitStatus::Unhandled;
    }
}

} // namespace asjit::codegen::x86be
