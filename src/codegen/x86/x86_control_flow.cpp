#include "codegen/x86/x86_emit_context.h"
#include "codegen/x86/x86_local_cache.h"
#include "hotspot/osr_dispatcher.h"

#include <as_scriptfunction.h>

namespace asjit::codegen::x86be {

void EmitEntryDispatch(X86EmitContext& ctx) {
    using namespace asmjit;
    auto& cc = ctx.cc;
    const auto& entries = ctx.fa.decoded.jitEntryInstrIndices;
    if (entries.empty()) {
        cc.jmp(ctx.exitLabel);
        return;
    }

    Label nonEntry1 = cc.new_label();
    cc.cmp(ctx.jitArg, 1);
    cc.jne(nonEntry1);
    ctx.locals.LoadEntryFromFrame();
    cc.jmp(ctx.labels[entries.front()]);

    cc.bind(nonEntry1);
    if (entries.size() == 1) {
        cc.jmp(ctx.exitLabel);
        return;
    }

    ctx.locals.LoadAllFromFrame();

    auto emitBinarySearch = [&](auto&& self, size_t first, size_t last) -> void {
        const size_t mid = first + (last - first) / 2;
        cc.cmp(ctx.jitArg, Imm(static_cast<asPWORD>(mid + 1)));
        cc.je(ctx.labels[entries[mid]]);
        if (first < mid && mid < last) {
            Label lower = cc.new_label();
            cc.jb(lower);
            self(self, mid + 1, last);
            cc.bind(lower);
            self(self, first, mid - 1);
        } else if (first < mid) {
            cc.ja(ctx.exitLabel);
            self(self, first, mid - 1);
        } else if (mid < last) {
            cc.jb(ctx.exitLabel);
            self(self, mid + 1, last);
        } else {
            cc.jmp(ctx.exitLabel);
        }
    };
    emitBinarySearch(emitBinarySearch, 1, entries.size() - 1);
}

namespace {

bool EmitTier1HeatCheck(X86EmitContext& ctx, uint32_t entryId, const asDWORD* ip) {
    using namespace asmjit;
    if (!ctx.IsTier1() || !ctx.entry || ctx.config.mode != CompileMode::Tiered) {
        return true;
    }
    const bool isFunctionEntry = (entryId == 1);
    if (!isFunctionEntry && !ctx.config.enableOsr) {
        return true;
    }

    auto& cc = ctx.cc;
    const uint32_t weight = isFunctionEntry ? ctx.config.callWeight : ctx.config.backedgeWeight;
    const uint32_t threshold = ctx.config.tier2Threshold;

    x86::Gp heatPtr = cc.new_gp_ptr("heatPtr");
    x86::Gp heatVal = cc.new_gp32("heatVal");
    ctx.MovImmPtr(heatPtr, &ctx.entry->heat);
    cc.mov(heatVal, x86::dword_ptr(heatPtr));
    cc.add(heatVal, Imm(weight));
    cc.mov(x86::dword_ptr(heatPtr), heatVal);

    Label stayTier1 = cc.new_label();
    cc.cmp(heatVal, Imm(threshold));
    cc.jb(stayTier1);

    // Cold path: sync programPointer and promote to Tier 2 (OSR)
    ctx.StoreImmPtr(ctx.PtrMem(ctx.regs, bc::kRegProgramPointer), ip);
    InvokeNode* inv = nullptr;
    const Error err = ctx.SafeInvoke(
        Out(inv),
        Imm(reinterpret_cast<intptr_t>(&hotspot::OnTier1HotspotPromote)),
        FuncSignature::build<int, asSVMRegisters*, hotspot::FunctionEntry*, asPWORD>());
    if (err != Error::kOk) return false;
    x86::Gp res = cc.new_gp32("osrRes");
    inv->set_arg(0, ctx.regs);
    inv->set_arg(1, Imm(reinterpret_cast<intptr_t>(ctx.entry)));
    inv->set_arg(2, Imm(static_cast<asPWORD>(entryId)));
    inv->set_ret(0, res);
    cc.test(res, res);
    cc.jnz(ctx.exitLabel);

    cc.bind(stayTier1);
    return true;
}

} // namespace

EmitStatus EmitControlFlow(X86EmitContext& ctx,
                           size_t index,
                           const bc::Instruction& inst,
                           const asDWORD* ip) {
    using namespace asmjit;
    auto& cc = ctx.cc;

    switch (inst.op) {
    case asBC_JitEntry: {
        // Instrument entry 1 and loop-header OSR points in Tier 1 for hotspot/OSR promotion
        const bool shouldCount = (inst.jitEntryId == 1) ||
                                 (index < ctx.fa.cfg.isOsrPoint.size() && ctx.fa.cfg.isOsrPoint[index]);
        if (shouldCount && !EmitTier1HeatCheck(ctx, inst.jitEntryId, ip)) {
            return EmitStatus::Error;
        }
        return EmitStatus::Success;
    }

    case asBC_JMP: {
        const int32_t target = ctx.fa.decoded.BranchTargetIndex(index);
        if (target < 0) return EmitStatus::Error;
        if (static_cast<size_t>(target) == index + 1) return EmitStatus::Success;
        cc.jmp(ctx.labels[static_cast<size_t>(target)]);
        return EmitStatus::Success;
    }

    case asBC_JZ:
    case asBC_JNZ:
    case asBC_JS:
    case asBC_JNS:
    case asBC_JP:
    case asBC_JNP:
    case asBC_JLowZ:
    case asBC_JLowNZ: {
        const int32_t target = ctx.fa.decoded.BranchTargetIndex(index);
        if (target < 0) return EmitStatus::Error;
        if (static_cast<size_t>(target) == index + 1) return EmitStatus::Success;

        if (inst.op == asBC_JLowZ || inst.op == asBC_JLowNZ) {
            cc.cmp(x86::byte_ptr(ctx.regs, bc::kRegValueRegister), 0);
        } else {
            cc.cmp(x86::dword_ptr(ctx.regs, bc::kRegValueRegister), 0);
        }

        const Label& dst = ctx.labels[static_cast<size_t>(target)];
        switch (inst.op) {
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
        return EmitStatus::Success;
    }

    case asBC_JMPP: {
        x86::Gp sel = cc.new_gp32("jmpSel");
        ctx.locals.Load32(asBC_SWORDARG0(ip), sel);
        std::vector<Label> targets;
        const auto& insns = ctx.fa.decoded.instructions;
        for (size_t j = index + 1; j < insns.size(); ++j) {
            if (insns[j].op != asBC_JMP) break;
            const int32_t target = ctx.fa.decoded.BranchTargetIndex(j);
            if (target < 0) return EmitStatus::Error;
            targets.push_back(ctx.labels[static_cast<size_t>(target)]);
        }

        if (targets.size() >= 5) {
            Label slow = cc.new_label();
            cc.cmp(sel, Imm(static_cast<uint32_t>(targets.size())));
            cc.jae(slow);

            JumpAnnotation* ann = cc.new_jump_annotation();
            for (const Label& lbl : targets) ann->add_label(lbl);
            Label tableLabel = cc.new_label();
            x86::Gp base = cc.new_gp_ptr("jtBase");
            x86::Gp tgt = cc.new_gp_ptr("jtTgt");
            cc.lea(base, x86::ptr(tableLabel));
            if constexpr (kIs64) {
                x86::Gp sel64 = cc.new_gp64("jtSel64");
                cc.mov(sel64.r32(), sel);
                cc.movsxd(tgt, x86::dword_ptr(base, sel64, 2));
            } else {
                cc.mov(tgt, x86::dword_ptr(base, sel, 2));
            }
            cc.add(tgt, base);
            cc.jmp(tgt, ann);

            cc.bind(slow);
            ctx.jumpTables.push_back(PendingJumpTable{tableLabel, std::move(targets)});
            return ctx.EmitHelperCall(inst, ip) ? EmitStatus::Success : EmitStatus::Error;
        }

        for (uint32_t tableIdx = 0; tableIdx < targets.size(); ++tableIdx) {
            cc.cmp(sel, Imm(static_cast<int32_t>(tableIdx)));
            cc.je(targets[tableIdx]);
        }
        return ctx.EmitHelperCall(inst, ip) ? EmitStatus::Success : EmitStatus::Error;
    }

    case asBC_RET: {
        Label slow = cc.new_label();
        x86::Gp c = cc.new_gp_ptr("retCtx");
        x86::Gp len = cc.new_gp32("retLen");
        x86::Gp src = cc.new_gp_ptr("retFrame");
        x86::Gp tmp = cc.new_gp_ptr("retTmp");

        cc.mov(c, ctx.PtrMem(ctx.regs, bc::kRegCtx));
        cc.mov(len, x86::dword_ptr(c, bc::kCtxCallStack + bc::kArrayLength));
        cc.test(len, len);
        cc.jz(slow);

        cc.mov(src, ctx.PtrMem(c, bc::kCtxCallStack + bc::kArrayData));
        if constexpr (kIs64) {
            x86::Gp len64 = len.r64(); // mov r32 already zero-extended to 64-bit
            cc.lea(src, x86::ptr(src, len64, bc::kPtrShift, -static_cast<int32_t>(bc::kCallFrameBytes)));
        } else {
            cc.lea(src, x86::ptr(src, len, bc::kPtrShift, -static_cast<int32_t>(bc::kCallFrameBytes)));
        }

        cc.mov(tmp, ctx.PtrMem(src, bc::kCallFrameFpOff));
        cc.test(tmp, tmp);
        cc.jz(slow);

        cc.mov(ctx.PtrMem(ctx.regs, bc::kRegStackFramePointer), tmp);
        cc.mov(tmp, ctx.PtrMem(src, bc::kCallFrameFuncOff));
        cc.mov(ctx.PtrMem(c, bc::kCtxCurrentFunction), tmp);
        cc.mov(tmp, ctx.PtrMem(src, bc::kCallFramePcOff));
        cc.mov(ctx.PtrMem(ctx.regs, bc::kRegProgramPointer), tmp);
        cc.mov(tmp, ctx.PtrMem(src, bc::kCallFrameSpOff));
        const int32_t popBytes = static_cast<int32_t>(asBC_WORDARG0(ip)) * 4;
        if (popBytes != 0) cc.add(tmp, popBytes);
        cc.mov(ctx.PtrMem(ctx.regs, bc::kRegStackPointer), tmp);
        cc.mov(tmp, ctx.PtrMem(src, bc::kCallFrameStackIdxOff));
        cc.mov(x86::dword_ptr(c, bc::kCtxStackIndex), tmp.r32());

        cc.sub(len, CALLSTACK_FRAME_SIZE);
        cc.mov(x86::dword_ptr(c, bc::kCtxCallStack + bc::kArrayLength), len);
        cc.jmp(ctx.exitLabel);

        cc.bind(slow);
        if (!ctx.EmitHelperCall(inst, ip)) return EmitStatus::Error;
        cc.jmp(ctx.exitLabel);
        return EmitStatus::Success;
    }

    case asBC_SUSPEND: {
        Label done = cc.new_label();
        cc.cmp(x86::byte_ptr(ctx.regs, bc::kRegDoProcessSuspend), 0);
        cc.je(done);
        if (!ctx.EmitHelperCall(inst, ip)) return EmitStatus::Error;
        cc.bind(done);
        return EmitStatus::Success;
    }

    default:
        return EmitStatus::Unhandled;
    }
}

} // namespace asjit::codegen::x86be
