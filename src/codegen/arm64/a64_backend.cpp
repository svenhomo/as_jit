#include "codegen/target_backend.h"
#include "codegen/arm64/a64_emit_context.h"
#include "codegen/arm64/a64_local_cache.h"

#include <as_scriptengine.h>
#include <as_scriptfunction.h>

#include <cstdio>
#include <cstdlib>

namespace asjit::codegen::a64be {

void A64EmitContext::FlushLocals() {
    locals.FlushAll();
}

void A64EmitContext::ReloadLocals() {
    locals.ReloadAll();
}

void A64EmitContext::StoreVr32(const asmjit::a64::Gp& valW) {
    if (!vrProduce) {
        Store32(cc, regs, bc::kRegValueRegister, valW);
        return;
    }
    vrShadow = cc.new_gp32("vr32");
    vrShadowIsPtr = false;
    cc.mov(vrShadow, valW);
    vrActive = true;
}

void A64EmitContext::StoreVrPtr(const asmjit::a64::Gp& valX) {
    if (!vrProduce) {
        Store64(cc, regs, bc::kRegValueRegister, valX);
        return;
    }
    vrShadow = cc.new_gp64("vrPtr");
    vrShadowIsPtr = true;
    cc.mov(vrShadow, valX);
    vrActive = true;
}

void A64EmitContext::LoadVr32(const asmjit::a64::Gp& dstW) const {
    if (vrActive && vrConsume) {
        cc.mov(dstW, vrShadow.w());
        return;
    }
    Load32(cc, regs, bc::kRegValueRegister, dstW);
}

void A64EmitContext::LoadVrPtr(const asmjit::a64::Gp& dstX) const {
    if (vrActive && vrConsume && vrShadowIsPtr) {
        cc.mov(dstX, vrShadow);
        return;
    }
    Load64(cc, regs, bc::kRegValueRegister, dstX);
}

void A64EmitContext::FinishVrForward() {
    if (!vrActive) return;
    if (!vrDeadAfter) {
        if (vrShadowIsPtr) {
            Store64(cc, regs, bc::kRegValueRegister, vrShadow);
        } else {
            Store32(cc, regs, bc::kRegValueRegister, vrShadow.w());
        }
    }
    vrActive = false;
}

bool A64EmitContext::EmitHelperCall(const bc::Instruction& inst, const asDWORD* ip) {
    using namespace asmjit;
    bc::BcHelperFn helper = bc::GetBcHelper(inst.op);
    if (!helper) return false;

    FlushLocals();
    a64::Gp fnReg = cc.new_gp64("hlpFn");
    MovImmPtr(cc, fnReg, reinterpret_cast<const void*>(helper));
    InvokeNode* inv = nullptr;
    if (cc.invoke(Out(inv), fnReg,
                  FuncSignature::build<int, asSVMRegisters*, const asDWORD*>()) != Error::kOk) {
        return false;
    }
    a64::Gp res = cc.new_gp32("hlpRes");
    inv->set_arg(0, regs);
    inv->set_arg(1, Imm(reinterpret_cast<intptr_t>(ip)));
    inv->set_ret(0, res);
    if (inst.op != asBC_RET) {
        ReloadLocals();
    }
    cc.cbnz(res, exitLabel);
    return true;
}

bool A64EmitContext::EmitInternalException(size_t index, const asDWORD* ip, const char* message) {
    using namespace asmjit;
    FlushLocals();
    InvokeNode* inv = nullptr;
    const int32_t catchTgt = fa.catches.catchTarget[index];
    if (catchTgt >= 0) {
        a64::Gp fnReg = cc.new_gp64("excFn");
        MovImmPtr(cc, fnReg, reinterpret_cast<const void*>(&bc::helpers::RaiseAndCatchInternalException));
        if (cc.invoke(Out(inv), fnReg,
                      FuncSignature::build<int, asSVMRegisters*, const asDWORD*, const char*,
                                           asCScriptFunction*, const asSTryCatchInfo*, int>()) != Error::kOk) {
            return false;
        }
        a64::Gp res = cc.new_gp32("excRes");
        inv->set_arg(0, regs);
        inv->set_arg(1, Imm(reinterpret_cast<intptr_t>(ip)));
        inv->set_arg(2, Imm(reinterpret_cast<intptr_t>(message)));
        inv->set_arg(3, Imm(reinterpret_cast<intptr_t>(fn)));
        inv->set_arg(4, Imm(reinterpret_cast<intptr_t>(fa.catches.catchInfo[index])));
        inv->set_arg(5, Imm(fa.catches.catchNeedsCleanup[index]));
        inv->set_ret(0, res);
        cc.cbnz(res, exitLabel);
        ReloadLocals();
        cc.b(labels[static_cast<size_t>(catchTgt)]);
    } else {
        a64::Gp fnReg = cc.new_gp64("excFn");
        MovImmPtr(cc, fnReg, reinterpret_cast<const void*>(&bc::helpers::RaiseInternalException));
        if (cc.invoke(Out(inv), fnReg,
                      FuncSignature::build<void, asSVMRegisters*, const asDWORD*, const char*>()) != Error::kOk) {
            return false;
        }
        inv->set_arg(0, regs);
        inv->set_arg(1, Imm(reinterpret_cast<intptr_t>(ip)));
        inv->set_arg(2, Imm(reinterpret_cast<intptr_t>(message)));
        cc.b(exitLabel);
    }
    return true;
}

} // namespace asjit::codegen::a64be

namespace asjit::codegen {

analysis::ArchBudget QueryTargetBudget(const JitConfig& config,
                                       const asmjit::CpuFeatures& features) noexcept {
    analysis::ArchBudget b{};
    b.is64Bit        = true;
    b.enableSimd     = config.enableSimd && features.arm().has_asimd();
    b.enableAvx2     = false;
    b.maxGpCached    = 14;
    b.maxFpCached    = 10;
    b.maxSimdFloatW  = 4u;
    b.maxSimdDoubleW = 2u;
    return b;
}

std::optional<CompiledArtifact> CompileTargetFunction(asmjit::JitRuntime& runtime,
                                                      const CompileRequest& req) {
    using namespace asmjit;
    using namespace a64be;

    CodeHolder code;
    if (code.init(runtime.environment(), runtime.cpu_features()) != Error::kOk) {
        return std::nullopt;
    }

    std::unique_ptr<FileLogger> logger;
    if (std::getenv("ASJIT_LOG")) {
        if (FILE* f = std::fopen("asjit.log", "a")) {
            logger = std::make_unique<FileLogger>(f);
            code.set_logger(logger.get());
        }
    }

    a64::Compiler cc(&code);
    FuncNode* fnNode = cc.add_func(FuncSignature::build<void, asSVMRegisters*, asPWORD>());
    if (!fnNode) return std::nullopt;

    a64::Gp regs   = cc.new_gp64("regs");
    a64::Gp jitArg = cc.new_gp64("jitArg");
    fnNode->set_arg(0, regs);
    fnNode->set_arg(1, jitArg);

    a64::Gp fp = cc.new_gp64("fp");
    Load64(cc, regs, bc::kRegStackFramePointer, fp);

    A64LocalCache localCache(cc, fp, req.analysis.locals);

    A64EmitContext ctx{
        .cc        = cc,
        .fa        = req.analysis,
        .entry     = req.entry,
        .tier      = req.tier,
        .config    = req.config,
        .budget    = req.budget,
        .locals    = localCache,
        .engine    = static_cast<asCScriptEngine*>(req.analysis.function->GetEngine()),
        .fn        = req.analysis.function,
        .regs      = regs,
        .jitArg    = jitArg,
        .fp        = fp,
        .labels    = std::vector<Label>(req.analysis.decoded.instructions.size()),
        .exitLabel = cc.new_label(),
        .jumpTables = {},
        .vrShadow  = {},
    };

    for (size_t i = 0; i < req.analysis.decoded.instructions.size(); ++i) {
        if (req.analysis.cfg.needsLabel[i]) {
            ctx.labels[i] = cc.new_label();
        }
    }

    EmitEntryDispatch(ctx);

    const auto& insns = req.analysis.decoded.instructions;
    for (size_t i = 0; i < insns.size(); ++i) {
        if (req.analysis.peephole.skipByCmpFusion[i]) continue;
        if (req.analysis.peephole.refCopySkip[i]) continue;
        if (req.analysis.cfg.needsLabel[i]) {
            cc.bind(ctx.labels[i]);
        }

        if (req.tier == hotspot::CompileTier::Tier2Opt) {
            if (const size_t simdSpan = EmitSimdWindow(ctx, i); simdSpan > 0) {
                i += simdSpan - 1;
                continue;
            }
        }
        if (const size_t pushSpan = EmitCoalescedPushes(ctx, i); pushSpan > 0) {
            i += pushSpan - 1;
            continue;
        }

        const auto& inst = insns[i];
        const asDWORD* ip = req.analysis.decoded.IpOf(i);

        ctx.vrProduce   = (req.tier == hotspot::CompileTier::Tier2Opt) && (req.analysis.peephole.vrForwardSpan[i] != 0);
        ctx.vrConsume   = (req.tier == hotspot::CompileTier::Tier2Opt) && (req.analysis.peephole.vrForwardConsume[i] != 0);
        ctx.vrDeadAfter = (req.tier == hotspot::CompileTier::Tier2Opt) && (req.analysis.peephole.vrForwardDead[i] != 0);

        EmitStatus status = EmitControlFlow(ctx, i, inst, ip);
        if (status == EmitStatus::Unhandled) status = EmitCalls(ctx, i, inst, ip);
        if (status == EmitStatus::Unhandled) status = EmitObjects(ctx, i, inst, ip);
        if (status == EmitStatus::Unhandled) status = EmitStackAndMemory(ctx, i, inst, ip);
        if (status == EmitStatus::Unhandled) status = EmitNumeric(ctx, i, inst, ip);
        if (status == EmitStatus::Unhandled) {
            status = ctx.EmitHelperCall(inst, ip) ? EmitStatus::Success : EmitStatus::Error;
        }
        if (status == EmitStatus::Error) {
            if (logger) { std::fclose(logger->file()); }
            return std::nullopt;
        }

        if (ctx.vrConsume) {
            ctx.FinishVrForward();
        }
        ctx.vrProduce = false;
        ctx.vrConsume = false;
    }

    cc.bind(ctx.exitLabel);
    cc.end_func();

    for (const auto& jt : ctx.jumpTables) {
        cc.align(AlignMode::kData, 4);
        cc.bind(jt.tableLabel);
        for (const Label& t : jt.targets) {
            cc.embed_label_delta(t, jt.tableLabel, 4);
        }
    }

    if (cc.finalize() != Error::kOk) {
        if (logger) { std::fclose(logger->file()); }
        return std::nullopt;
    }

    const size_t codeBytes = code.code_size();
    asJITFunction compiledFn = nullptr;
    if (runtime.add(&compiledFn, &code) != Error::kOk) {
        if (logger) { std::fclose(logger->file()); }
        return std::nullopt;
    }
    if (logger) {
        std::fflush(logger->file());
        std::fclose(logger->file());
    }

    return CompiledArtifact{
        .fn          = compiledFn,
        .codeBytes   = codeBytes,
        .devirtCount = ctx.devirtCount,
    };
}

} // namespace asjit::codegen
