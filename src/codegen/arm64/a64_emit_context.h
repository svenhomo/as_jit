#pragma once

#include "analysis/function_analysis.h"
#include "bytecode/bc_helpers.h"
#include "bytecode/context_layout.h"
#include "bytecode/helpers/runtime_helpers.h"
#include "codegen/arm64/a64_addr_helper.h"
#include "hotspot/profile_data.h"

#include <asjit/config.hpp>
#include <asmjit/a64.h>

#include <cstdint>
#include <vector>

class asCScriptEngine;
class asCScriptFunction;

namespace asjit::codegen::a64be {

class A64LocalCache;

enum class EmitStatus : uint8_t {
    Unhandled = 0,
    Success   = 1,
    Error     = 2,
};

struct PendingJumpTable {
    asmjit::Label              tableLabel;
    std::vector<asmjit::Label> targets;
};

struct A64EmitContext {
    asmjit::a64::Compiler&            cc;
    const analysis::FunctionAnalysis& fa;
    hotspot::FunctionEntry*           entry   = nullptr;
    hotspot::CompileTier              tier    = hotspot::CompileTier::Tier1Baseline;
    const JitConfig&                  config;
    const analysis::ArchBudget&       budget;
    A64LocalCache&                    locals;

    asCScriptEngine*                  engine  = nullptr;
    asCScriptFunction*                fn      = nullptr;

    asmjit::a64::Gp                   regs;
    asmjit::a64::Gp                   jitArg;
    asmjit::a64::Gp                   fp;

    std::vector<asmjit::Label>        labels;
    asmjit::Label                     exitLabel;
    std::vector<PendingJumpTable>     jumpTables;

    // Value-register forwarding state (Tier 2 only)
    asmjit::a64::Gp                   vrShadow;
    bool                              vrShadowIsPtr = false;
    bool                              vrProduce     = false;
    bool                              vrConsume     = false;
    bool                              vrActive      = false;
    bool                              vrDeadAfter   = false;

    uint32_t                          devirtCount   = 0;

    [[nodiscard]] bool UseSimd() const noexcept { return budget.enableSimd; }
    [[nodiscard]] bool IsTier1() const noexcept { return tier == hotspot::CompileTier::Tier1Baseline; }

    void LoadSp(const asmjit::a64::Gp& dstX) const {
        Load64(cc, regs, bc::kRegStackPointer, dstX);
    }

    void StoreSp(const asmjit::a64::Gp& srcX) const {
        Store64(cc, regs, bc::kRegStackPointer, srcX);
    }

    void StoreProgramPointer(const asDWORD* ip) const {
        StoreImmPtr(cc, regs, bc::kRegProgramPointer, ip);
    }

    void StoreVr32(const asmjit::a64::Gp& valW);
    void StoreVrPtr(const asmjit::a64::Gp& valX);
    void LoadVr32(const asmjit::a64::Gp& dstW) const;
    void LoadVrPtr(const asmjit::a64::Gp& dstX) const;
    void FinishVrForward();

    void FlushLocals();
    void ReloadLocals();

    // Always invoke indirect via GP register (BLR) so targets beyond +-128MB always work on AArch64.
    template <typename Signature>
    asmjit::Error SafeInvokePtr(asmjit::Out<asmjit::InvokeNode*> out,
                                const void* fnPtr,
                                Signature&& sig) {
        FlushLocals();
        asmjit::a64::Gp targetReg = cc.new_gp64("callFn");
        MovImmPtr(cc, targetReg, fnPtr);
        const asmjit::Error err = cc.invoke(out, targetReg, std::forward<Signature>(sig));
        ReloadLocals();
        return err;
    }

    template <typename Signature>
    asmjit::Error InvokePtrNoFlush(asmjit::Out<asmjit::InvokeNode*> out,
                                   const void* fnPtr,
                                   Signature&& sig) {
        asmjit::a64::Gp targetReg = cc.new_gp64("callFn");
        MovImmPtr(cc, targetReg, fnPtr);
        return cc.invoke(out, targetReg, std::forward<Signature>(sig));
    }

    template <typename Signature>
    asmjit::Error SafeInvokeReg(asmjit::Out<asmjit::InvokeNode*> out,
                                const asmjit::a64::Gp& targetReg,
                                Signature&& sig) {
        FlushLocals();
        const asmjit::Error err = cc.invoke(out, targetReg, std::forward<Signature>(sig));
        ReloadLocals();
        return err;
    }

    bool EmitHelperCall(const bc::Instruction& inst, const asDWORD* ip);
    bool EmitInternalException(size_t index, const asDWORD* ip, const char* message);
};

// Focused SRP emitter entry points
void       EmitEntryDispatch(A64EmitContext& ctx);
EmitStatus EmitControlFlow(A64EmitContext& ctx, size_t index, const bc::Instruction& inst, const asDWORD* ip);
EmitStatus EmitStackAndMemory(A64EmitContext& ctx, size_t index, const bc::Instruction& inst, const asDWORD* ip);
size_t     EmitCoalescedPushes(A64EmitContext& ctx, size_t index);
EmitStatus EmitNumeric(A64EmitContext& ctx, size_t index, const bc::Instruction& inst, const asDWORD* ip);
size_t     EmitSimdWindow(A64EmitContext& ctx, size_t index);
EmitStatus EmitCalls(A64EmitContext& ctx, size_t index, const bc::Instruction& inst, const asDWORD* ip);
EmitStatus EmitObjects(A64EmitContext& ctx, size_t index, const bc::Instruction& inst, const asDWORD* ip);

bool EmitSimpleConstructorBody(A64EmitContext& ctx, asCScriptFunction* ctor, const asmjit::a64::Gp& frame);
bool EmitSimpleFactory(A64EmitContext& ctx, asCScriptFunction* factory, const analysis::SimpleFactoryInfo& info,
                       const asDWORD* ip);
bool EmitInlineScriptBody(A64EmitContext& ctx, const analysis::InlineBody& body,
                          const asmjit::Label& fastDone);

} // namespace asjit::codegen::a64be
