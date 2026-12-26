#include "codegen/arm64/a64_emit_context.h"
#include "codegen/arm64/a64_local_cache.h"
#include "hotspot/osr_dispatcher.h"

#include <as_scriptfunction.h>

namespace asjit::codegen::a64be {

void EmitEntryDispatch(A64EmitContext& ctx) {
    using namespace asmjit;
    auto& cc = ctx.cc;
    const auto& entries = ctx.fa.decoded.jitEntryInstrIndices;
    if (entries.empty()) {
        cc.b(ctx.exitLabel);
        return;
    }

    Label nonEntry1 = cc.new_label();
    CmpImm64(cc, ctx.jitArg, 1);
    cc.b_ne(nonEntry1);
    ctx.locals.LoadEntryFromFrame();
    cc.b(ctx.labels[entries.front()]);

    cc.bind(nonEntry1);
    if (entries.size() == 1) {
        cc.b(ctx.exitLabel);
        return;
    }

    ctx.locals.LoadAllFromFrame();

    auto emitBinarySearch = [&](auto&& self, size_t first, size_t last) -> void {
        const size_t mid = first + (last - first) / 2;
        CmpImm64(cc, ctx.jitArg, static_cast<int64_t>(mid + 1));
        cc.b_eq(ctx.labels[entries[mid]]);
        if (first < mid && mid < last) {
            Label lower = cc.new_label();
            cc.b_lo(lower);
            self(self, mid + 1, last);
            cc.bind(lower);
            self(self, first, mid - 1);
        } else if (first < mid) {
            cc.b_hi(ctx.exitLabel);
            self(self, first, mid - 1);
        } else if (mid < last) {
            cc.b_lo(ctx.exitLabel);
            self(self, mid + 1, last);
        } else {
            cc.b(ctx.exitLabel);
        }
    };
    emitBinarySearch(emitBinarySearch, 1, entries.size() - 1);
}

namespace {

bool EmitTier1HeatCheck(A64EmitContext& ctx, uint32_t entryId, const asDWORD* ip) {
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

    a64::Gp heatPtr = cc.new_gp64("heatPtr");
    a64::Gp heatVal = cc.new_gp32("heatVal");
    MovImmPtr(cc, heatPtr, &ctx.entry->heat);
    cc.ldr(heatVal, a64::ptr(heatPtr));
    AddImm32(cc, heatVal, heatVal, static_cast<int32_t>(weight));
    cc.str(heatVal, a64::ptr(heatPtr));

    Label stayTier1 = cc.new_label();
    CmpImmU32(cc, heatVal, threshold);
    cc.b_lo(stayTier1);

    ctx.StoreProgramPointer(ip);
    InvokeNode* inv = nullptr;
    const Error err = ctx.SafeInvokePtr(
        Out(inv),
        reinterpret_cast<const void*>(&hotspot::OnTier1HotspotPromote),
        FuncSignature::build<int, asSVMRegisters*, hotspot::FunctionEntry*, asPWORD>());
    if (err != Error::kOk) return false;
    a64::Gp res = cc.new_gp32("osrRes");
    inv->set_arg(0, ctx.regs);
    inv->set_arg(1, Imm(reinterpret_cast<intptr_t>(ctx.entry)));
    inv->set_arg(2, Imm(static_cast<asPWORD>(entryId)));
    inv->set_ret(0, res);
    cc.cbnz(res, ctx.exitLabel);

    cc.bind(stayTier1);
    return true;
}

} // namespace

EmitStatus EmitControlFlow(A64EmitContext& ctx,
                           size_t index,
                           const bc::Instruction& inst,
                           const asDWORD* ip) {
    using namespace asmjit;
    auto& cc = ctx.cc;

    switch (inst.op) {
    case asBC_JitEntry: {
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
        cc.b(ctx.labels[static_cast<size_t>(target)]);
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

        const Label& dst = ctx.labels[static_cast<size_t>(target)];
        a64::Gp vr = cc.new_gp32("vr");
        if (inst.op == asBC_JLowZ || inst.op == asBC_JLowNZ) {
            Load8Z(cc, ctx.regs, bc::kRegValueRegister, vr);
            if (inst.op == asBC_JLowZ) cc.cbz(vr, dst);
            else                       cc.cbnz(vr, dst);
            return EmitStatus::Success;
        }

        Load32(cc, ctx.regs, bc::kRegValueRegister, vr);
        switch (inst.op) {
        case asBC_JZ:  cc.cbz(vr, dst); break;
        case asBC_JNZ: cc.cbnz(vr, dst); break;
        case asBC_JS:  cc.cmp(vr, 0); cc.b_lt(dst); break;
        case asBC_JNS: cc.cmp(vr, 0); cc.b_ge(dst); break;
        case asBC_JP:  cc.cmp(vr, 0); cc.b_gt(dst); break;
        case asBC_JNP: cc.cmp(vr, 0); cc.b_le(dst); break;
        default: break;
        }
        return EmitStatus::Success;
    }

    case asBC_JMPP: {
        a64::Gp sel = cc.new_gp32("jmpSel");
        ctx.locals.Load32(asBC_SWORDARG0(ip), sel);
        std::vector<Label> targets;
        const auto& insns = ctx.fa.decoded.instructions;
        for (size_t j = index + 1; j < insns.size(); ++j) {
            if (insns[j].op != asBC_JMP) break;
            const int32_t target = ctx.fa.decoded.BranchTargetIndex(j);
            if (target < 0) return EmitStatus::Error;
            targets.push_back(ctx.labels[static_cast<size_t>(target)]);
        }

        if (targets.size() >= 5 && insns.size() < 8192) {
            Label slow = cc.new_label();
            CmpImmU32(cc, sel, static_cast<uint32_t>(targets.size()));
            cc.b_hs(slow);

            JumpAnnotation* ann = cc.new_jump_annotation();
            for (const Label& lbl : targets) ann->add_label(lbl);
            Label tableLabel = cc.new_label();
            a64::Gp base = cc.new_gp64("jtBase");
            a64::Gp delta = cc.new_gp64("jtDelta");
            a64::Gp tgt = cc.new_gp64("jtTgt");
            a64::Gp sel64 = cc.new_gp64("jtSel64");
            cc.mov(sel64.w(), sel);
            cc.adr(base, tableLabel);
            cc.ldrsw(delta, a64::ptr(base, sel64, a64::lsl(2)));
            cc.add(tgt, base, delta);
            cc.br(tgt, ann);

            cc.bind(slow);
            ctx.jumpTables.push_back(PendingJumpTable{tableLabel, std::move(targets)});
            return ctx.EmitHelperCall(inst, ip) ? EmitStatus::Success : EmitStatus::Error;
        }

        for (uint32_t tableIdx = 0; tableIdx < targets.size(); ++tableIdx) {
            CmpImmU32(cc, sel, tableIdx);
            cc.b_eq(targets[tableIdx]);
        }
        return ctx.EmitHelperCall(inst, ip) ? EmitStatus::Success : EmitStatus::Error;
    }

    case asBC_RET: {
        Label slow = cc.new_label();
        a64::Gp c = cc.new_gp64("retCtx");
        a64::Gp len = cc.new_gp32("retLen");
        a64::Gp newLen = cc.new_gp32("retNewLen");
        a64::Gp src = cc.new_gp64("retFrame");
        a64::Gp off = cc.new_gp64("retOff");
        a64::Gp tmp = cc.new_gp64("retTmp");

        Load64(cc, ctx.regs, bc::kRegCtx, c);
        Load32(cc, c, bc::kCtxCallStack + bc::kArrayLength, len);
        cc.cbz(len, slow);

        SubImm32(cc, newLen, len, CALLSTACK_FRAME_SIZE);
        Load64(cc, c, bc::kCtxCallStack + bc::kArrayData, src);
        cc.lsl(off, newLen.x(), bc::kPtrShift);
        cc.add(src, src, off);

        Load64(cc, src, bc::kCallFrameFpOff, tmp);
        cc.cbz(tmp, slow);

        Store64(cc, ctx.regs, bc::kRegStackFramePointer, tmp);
        Load64(cc, src, bc::kCallFrameFuncOff, tmp);
        Store64(cc, c, bc::kCtxCurrentFunction, tmp);
        Load64(cc, src, bc::kCallFramePcOff, tmp);
        Store64(cc, ctx.regs, bc::kRegProgramPointer, tmp);
        Load64(cc, src, bc::kCallFrameSpOff, tmp);
        const int64_t popBytes = static_cast<int64_t>(asBC_WORDARG0(ip)) * 4;
        if (popBytes != 0) AddImm64(cc, tmp, tmp, popBytes);
        Store64(cc, ctx.regs, bc::kRegStackPointer, tmp);
        Load64(cc, src, bc::kCallFrameStackIdxOff, tmp);
        Store32(cc, c, bc::kCtxStackIndex, tmp.w());

        Store32(cc, c, bc::kCtxCallStack + bc::kArrayLength, newLen);
        cc.b(ctx.exitLabel);

        cc.bind(slow);
        if (!ctx.EmitHelperCall(inst, ip)) return EmitStatus::Error;
        cc.b(ctx.exitLabel);
        return EmitStatus::Success;
    }

    case asBC_SUSPEND: {
        Label done = cc.new_label();
        a64::Gp flag = cc.new_gp32("suspFlag");
        Load8Z(cc, ctx.regs, bc::kRegDoProcessSuspend, flag);
        cc.cbz(flag, done);
        if (!ctx.EmitHelperCall(inst, ip)) return EmitStatus::Error;
        cc.bind(done);
        return EmitStatus::Success;
    }

    default:
        return EmitStatus::Unhandled;
    }
}

} // namespace asjit::codegen::a64be
