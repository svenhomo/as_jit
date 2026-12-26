#include "codegen/target_backend.h"
#include "codegen/x86/x86_emit_context.h"
#include "codegen/x86/x86_local_cache.h"

#include <as_scriptengine.h>
#include <as_scriptfunction.h>

#include <cstdio>
#include <cstdlib>

namespace asjit::codegen::x86be {

void X86EmitContext::FlushLocals() {
    locals.FlushAll();
}

void X86EmitContext::ReloadLocals() {
    locals.ReloadAll();
}

void X86EmitContext::StoreVr32(const asmjit::x86::Gp& val) {
    if (!vrProduce) {
        cc.mov(asmjit::x86::dword_ptr(regs, bc::kRegValueRegister), val);
        return;
    }
    vrShadow = cc.new_gp32("vr32");
    vrShadowIsPtr = false;
    cc.mov(vrShadow, val);
    vrActive = true;
}

void X86EmitContext::StoreVrPtr(const asmjit::x86::Gp& val) {
    if (!vrProduce) {
        cc.mov(PtrMem(regs, bc::kRegValueRegister), val);
        return;
    }
    vrShadow = cc.new_gp_ptr("vrPtr");
    vrShadowIsPtr = true;
    cc.mov(vrShadow, val);
    vrActive = true;
}

void X86EmitContext::LoadVr32(const asmjit::x86::Gp& dst) const {
    if (vrActive && vrConsume) {
        cc.mov(dst, vrShadow.r32());
        return;
    }
    cc.mov(dst, asmjit::x86::dword_ptr(regs, bc::kRegValueRegister));
}

void X86EmitContext::LoadVrPtr(const asmjit::x86::Gp& dst) const {
    if (vrActive && vrConsume && vrShadowIsPtr) {
        cc.mov(dst, vrShadow);
        return;
    }
    cc.mov(dst, PtrMem(regs, bc::kRegValueRegister));
}

void X86EmitContext::FinishVrForward() {
    if (!vrActive) return;
    if (!vrDeadAfter) {
        if (vrShadowIsPtr) {
            cc.mov(PtrMem(regs, bc::kRegValueRegister), vrShadow);
        } else {
            cc.mov(asmjit::x86::dword_ptr(regs, bc::kRegValueRegister), vrShadow.r32());
        }
    }
    vrActive = false;
}

bool X86EmitContext::EmitHelperCall(const bc::Instruction& inst, const asDWORD* ip) {
    using namespace asmjit;
    bc::BcHelperFn helper = bc::GetBcHelper(inst.op);
    if (!helper) return false;

    FlushLocals();
    InvokeNode* inv = nullptr;
    if (cc.invoke(Out(inv), Imm(reinterpret_cast<intptr_t>(helper)),
                  FuncSignature::build<int, asSVMRegisters*, const asDWORD*>()) != Error::kOk) {
        return false;
    }
    x86::Gp res = cc.new_gp32("hlpRes");
    inv->set_arg(0, regs);
    inv->set_arg(1, Imm(reinterpret_cast<intptr_t>(ip)));
    inv->set_ret(0, res);
    if (inst.op != asBC_RET) {
        ReloadLocals();
    }
    cc.test(res, res);
    cc.jnz(exitLabel);
    return true;
}

bool X86EmitContext::EmitInternalException(size_t index, const asDWORD* ip, const char* message) {
    using namespace asmjit;
    FlushLocals();
    InvokeNode* inv = nullptr;
    const int32_t catchTgt = fa.catches.catchTarget[index];
    if (catchTgt >= 0) {
        if (cc.invoke(Out(inv), Imm(reinterpret_cast<intptr_t>(&bc::helpers::RaiseAndCatchInternalException)),
                      FuncSignature::build<int, asSVMRegisters*, const asDWORD*, const char*,
                                           asCScriptFunction*, const asSTryCatchInfo*, int>()) != Error::kOk) {
            return false;
        }
        x86::Gp res = cc.new_gp32("excRes");
        inv->set_arg(0, regs);
        inv->set_arg(1, Imm(reinterpret_cast<intptr_t>(ip)));
        inv->set_arg(2, Imm(reinterpret_cast<intptr_t>(message)));
        inv->set_arg(3, Imm(reinterpret_cast<intptr_t>(fn)));
        inv->set_arg(4, Imm(reinterpret_cast<intptr_t>(fa.catches.catchInfo[index])));
        inv->set_arg(5, Imm(fa.catches.catchNeedsCleanup[index]));
        inv->set_ret(0, res);
        cc.test(res, res);
        cc.jnz(exitLabel);
        ReloadLocals();
        cc.jmp(labels[static_cast<size_t>(catchTgt)]);
    } else {
        if (cc.invoke(Out(inv), Imm(reinterpret_cast<intptr_t>(&bc::helpers::RaiseInternalException)),
                      FuncSignature::build<void, asSVMRegisters*, const asDWORD*, const char*>()) != Error::kOk) {
            return false;
        }
        inv->set_arg(0, regs);
        inv->set_arg(1, Imm(reinterpret_cast<intptr_t>(ip)));
        inv->set_arg(2, Imm(reinterpret_cast<intptr_t>(message)));
        cc.jmp(exitLabel);
    }
    return true;
}

} // namespace asjit::codegen::x86be

namespace asjit::codegen {

analysis::ArchBudget QueryTargetBudget(const JitConfig& config,
                                       const asmjit::CpuFeatures& features) noexcept {
    analysis::ArchBudget b{};
    b.is64Bit = x86be::kIs64;
    const bool hasSse2 = features.x86().has_sse2();
    const bool hasAvx2 = features.x86().has_avx2();
    b.enableSimd = config.enableSimd && hasSse2;
    b.enableAvx2 = b.enableSimd && config.enableAvx2 && hasAvx2;

    if constexpr (x86be::kIs64) {
        b.maxGpCached = 10;
        b.maxFpCached = 8;
    } else {
        b.maxGpCached = 3;
        b.maxFpCached = b.enableSimd ? 4 : 0;
    }

    b.maxSimdFloatW  = b.enableAvx2 ? 8u : 4u;
    b.maxSimdDoubleW = b.enableAvx2 ? 4u : 2u;
    return b;
}

std::optional<CompiledArtifact> CompileTargetFunction(asmjit::JitRuntime& runtime,
                                                      const CompileRequest& req) {
    using namespace asmjit;
    using namespace x86be;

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

    x86::Compiler cc(&code);
    FuncNode* fnNode = cc.add_func(FuncSignature::build<void, asSVMRegisters*, asPWORD>());
    if (!fnNode) return std::nullopt;

    if (req.budget.enableAvx2) {
        fnNode->frame().set_avx_enabled();
        fnNode->frame().set_avx_auto_cleanup();
    }

    x86::Gp regs   = cc.new_gp_ptr("regs");
    x86::Gp jitArg = cc.new_gp_ptr("jitArg");
    fnNode->set_arg(0, regs);
    fnNode->set_arg(1, jitArg);

    x86::Gp fp = cc.new_gp_ptr("fp");
    if constexpr (kIs64) {
        cc.mov(fp, x86::qword_ptr(regs, bc::kRegStackFramePointer));
    } else {
        cc.mov(fp, x86::dword_ptr(regs, bc::kRegStackFramePointer));
    }

    X86LocalCache localCache(cc, fp, req.analysis.locals, req.budget.enableAvx2);

    X86EmitContext ctx{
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
