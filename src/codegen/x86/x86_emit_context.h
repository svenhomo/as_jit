#pragma once

#include "analysis/function_analysis.h"
#include "bytecode/bc_helpers.h"
#include "bytecode/context_layout.h"
#include "bytecode/helpers/runtime_helpers.h"
#include "hotspot/profile_data.h"

#include <asjit/config.hpp>
#include <asmjit/x86.h>

#include <cstdint>
#include <vector>

class asCScriptEngine;
class asCScriptFunction;

namespace asjit::codegen::x86be {

inline constexpr bool kIs64 = (sizeof(void*) == 8);

class X86LocalCache;

enum class EmitStatus : uint8_t {
    Unhandled = 0,
    Success   = 1,
    Error     = 2,
};

struct PendingJumpTable {
    asmjit::Label              tableLabel;
    std::vector<asmjit::Label> targets;
};

struct X86EmitContext {
    asmjit::x86::Compiler&            cc;
    const analysis::FunctionAnalysis& fa;
    hotspot::FunctionEntry*           entry   = nullptr;
    hotspot::CompileTier              tier    = hotspot::CompileTier::Tier1Baseline;
    const JitConfig&                  config;
    const analysis::ArchBudget&       budget;
    X86LocalCache&                    locals;

    asCScriptEngine*                  engine  = nullptr;
    asCScriptFunction*                fn      = nullptr;

    asmjit::x86::Gp                   regs;
    asmjit::x86::Gp                   jitArg;
    asmjit::x86::Gp                   fp;

    std::vector<asmjit::Label>        labels;
    asmjit::Label                     exitLabel;
    std::vector<PendingJumpTable>     jumpTables;

    // Value-register forwarding state (Tier 2 only)
    asmjit::x86::Gp                   vrShadow;
    bool                              vrShadowIsPtr = false;
    bool                              vrProduce     = false;
    bool                              vrConsume     = false;
    bool                              vrActive      = false;
    bool                              vrDeadAfter   = false;

    uint32_t                          devirtCount   = 0;

    [[nodiscard]] bool UseAvx() const noexcept { return budget.enableAvx2; }
    [[nodiscard]] bool UseSimd() const noexcept { return budget.enableSimd; }
    [[nodiscard]] bool IsTier1() const noexcept { return tier == hotspot::CompileTier::Tier1Baseline; }

    [[nodiscard]] asmjit::x86::Mem PtrMem(const asmjit::x86::Gp& base, int32_t disp = 0) const noexcept {
        if constexpr (kIs64) {
            return asmjit::x86::qword_ptr(base, disp);
        } else {
            return asmjit::x86::dword_ptr(base, disp);
        }
    }

    [[nodiscard]] asmjit::x86::Mem PtrMem(const asmjit::x86::Gp& base,
                                          const asmjit::x86::Gp& index,
                                          uint32_t shift,
                                          int32_t disp = 0) const noexcept {
        if constexpr (kIs64) {
            return asmjit::x86::qword_ptr(base, index, shift, disp);
        } else {
            return asmjit::x86::dword_ptr(base, index, shift, disp);
        }
    }

    void MovImmPtr(const asmjit::x86::Gp& dst, const void* ptr) const {
        cc.mov(dst, asmjit::Imm(reinterpret_cast<intptr_t>(ptr)));
    }

    void StoreImmPtr(const asmjit::x86::Mem& dst, const void* ptr) const {
        if constexpr (kIs64) {
            asmjit::x86::Gp tmp = cc.new_gp64("immPtr");
            cc.mov(tmp, asmjit::Imm(reinterpret_cast<intptr_t>(ptr)));
            cc.mov(dst, tmp);
        } else {
            cc.mov(dst, asmjit::Imm(reinterpret_cast<intptr_t>(ptr)));
        }
    }

    void LoadSp(const asmjit::x86::Gp& dst) const {
        cc.mov(dst, PtrMem(regs, bc::kRegStackPointer));
    }

    void StoreSp(const asmjit::x86::Gp& src) const {
        cc.mov(PtrMem(regs, bc::kRegStackPointer), src);
    }

    void StoreVr32(const asmjit::x86::Gp& val);
    void StoreVrPtr(const asmjit::x86::Gp& val);
    void LoadVr32(const asmjit::x86::Gp& dst) const;
    void LoadVrPtr(const asmjit::x86::Gp& dst) const;
    void FinishVrForward();

    void FlushLocals();
    void ReloadLocals();

    template <typename Target, typename Signature>
    asmjit::Error SafeInvoke(asmjit::Out<asmjit::InvokeNode*> out,
                             Target&& target,
                             Signature&& sig) {
        FlushLocals();
        const asmjit::Error err = cc.invoke(out, std::forward<Target>(target), std::forward<Signature>(sig));
        ReloadLocals();
        return err;
    }

    // Invoke a helper that cannot observe or mutate non-address-taken cached local slots.
    template <typename Target, typename Signature>
    asmjit::Error InvokeNoFlush(asmjit::Out<asmjit::InvokeNode*> out,
                                Target&& target,
                                Signature&& sig) {
        return cc.invoke(out, std::forward<Target>(target), std::forward<Signature>(sig));
    }

    bool EmitHelperCall(const bc::Instruction& inst, const asDWORD* ip);
    bool EmitInternalException(size_t index, const asDWORD* ip, const char* message);
};

// Focused SRP emitter entry points
void       EmitEntryDispatch(X86EmitContext& ctx);
EmitStatus EmitControlFlow(X86EmitContext& ctx, size_t index, const bc::Instruction& inst, const asDWORD* ip);
EmitStatus EmitStackAndMemory(X86EmitContext& ctx, size_t index, const bc::Instruction& inst, const asDWORD* ip);
size_t     EmitCoalescedPushes(X86EmitContext& ctx, size_t index);
EmitStatus EmitNumeric(X86EmitContext& ctx, size_t index, const bc::Instruction& inst, const asDWORD* ip);
size_t     EmitSimdWindow(X86EmitContext& ctx, size_t index);
EmitStatus EmitCalls(X86EmitContext& ctx, size_t index, const bc::Instruction& inst, const asDWORD* ip);
EmitStatus EmitObjects(X86EmitContext& ctx, size_t index, const bc::Instruction& inst, const asDWORD* ip);

bool EmitSimpleConstructorBody(X86EmitContext& ctx, asCScriptFunction* ctor, const asmjit::x86::Gp& frame);
bool EmitSimpleFactory(X86EmitContext& ctx, asCScriptFunction* factory, const analysis::SimpleFactoryInfo& info,
                       const asDWORD* ip);
bool EmitInlineScriptBody(X86EmitContext& ctx, const analysis::InlineBody& body,
                          const asmjit::Label& fastDone);

} // namespace asjit::codegen::x86be
