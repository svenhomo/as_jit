#include "bytecode/helpers/all_helpers.h"
#include "bytecode/helpers/helper_context.h"
#include "bytecode/helpers/runtime_helpers.h"
#include "hotspot/profile_data.h"

#include <as_callfunc.h>
#include <as_objecttype.h>
#include <as_scriptengine.h>
#include <as_scriptfunction.h>
#include <as_scriptobject.h>
#include <as_texts.h>

#include <bit>
#include <cassert>
#include <cstring>

namespace asjit::bc::helpers {

namespace {

bool PushJitCallState(asCContext* ctx) {
    const asUINT len = ctx->m_callStack.GetLength();
    if (len >= ctx->m_callStack.GetCapacity()) {
        return ctx->PushCallState() >= 0;
    }

    asPWORD saved[5];
    saved[0] = reinterpret_cast<asPWORD>(ctx->m_regs.stackFramePointer);
    saved[1] = reinterpret_cast<asPWORD>(ctx->m_currentFunction);
    saved[2] = reinterpret_cast<asPWORD>(ctx->m_regs.programPointer);
    saved[3] = reinterpret_cast<asPWORD>(ctx->m_regs.stackPointer);
    saved[4] = ctx->m_stackIndex;

    ctx->m_callStack.SetLengthNoAllocate(len + CALLSTACK_FRAME_SIZE);
    asPWORD* dst = ctx->m_callStack.AddressOf() + len;
    for (unsigned i = 0; i < 5; ++i) {
        dst[i] = saved[i];
    }
    return true;
}

void PopJitCallState(asCContext* ctx) {
    const asUINT newLen = ctx->m_callStack.GetLength() - CALLSTACK_FRAME_SIZE;
    const asPWORD* src = ctx->m_callStack.AddressOf() + newLen;
    asPWORD saved[5];
    for (unsigned i = 0; i < 5; ++i) {
        saved[i] = src[i];
    }
    ctx->m_regs.stackFramePointer = reinterpret_cast<asDWORD*>(saved[0]);
    ctx->m_currentFunction        = reinterpret_cast<asCScriptFunction*>(saved[1]);
    ctx->m_regs.programPointer    = reinterpret_cast<asDWORD*>(saved[2]);
    ctx->m_regs.stackPointer      = reinterpret_cast<asDWORD*>(saved[3]);
    ctx->m_stackIndex             = static_cast<asUINT>(saved[4]);
    ctx->m_callStack.SetLengthNoAllocate(newLen);
}

bool ReserveJitStackSpace(asCContext* ctx, asUINT size) {
    if (ctx->m_stackBlocks.GetLength() > 0 &&
        ctx->m_regs.stackPointer - (size + RESERVE_STACK) >= ctx->m_stackBlocks[ctx->m_stackIndex]) {
        return true;
    }
    return ctx->ReserveStackSpace(size);
}

void InitHeapObjectLocals(asCContext* ctx, asCScriptFunction* function) noexcept {
    const auto& vars = function->scriptData->variables;
    for (asUINT i = vars.GetLength(); i-- > 0;) {
        const asSScriptVariable* var = vars[i];
        if (var->stackOffset <= 0) continue;
        if (var->onHeap && (var->type.IsObject() || var->type.IsFuncdef())) {
            StoreUnaligned<asPWORD>(ctx->m_regs.stackFramePointer - var->stackOffset, 0);
        }
    }
}

void PrepareScriptCall(asCContext* ctx, asCScriptFunction* function) {
    assert(function->scriptData != nullptr);
    if (!PushJitCallState(ctx)) {
        return;
    }

    ctx->m_currentFunction = function;
    ctx->m_regs.programPointer = function->scriptData->byteCode.AddressOf();

    asDWORD* oldSp = ctx->m_regs.stackPointer;
    if (!ReserveJitStackSpace(ctx, static_cast<asUINT>(function->scriptData->stackNeeded))) {
        return;
    }

    if (ctx->m_regs.stackPointer != oldSp) {
        const int argDwords = function->GetSpaceNeededForArguments() +
                              (function->objectType ? AS_PTR_SIZE : 0) +
                              (function->DoesReturnOnStack() ? AS_PTR_SIZE : 0);
        std::memcpy(ctx->m_regs.stackPointer, oldSp, static_cast<size_t>(argDwords) * sizeof(asDWORD));
    }

    ctx->m_regs.stackFramePointer = ctx->m_regs.stackPointer;
    InitHeapObjectLocals(ctx, function);
    ctx->m_regs.stackPointer -= function->scriptData->variableSpace;

    if (ctx->m_regs.doProcessSuspend) {
        if (ctx->m_lineCallback) ctx->CallLineCallback();
        if (ctx->m_doSuspend) ctx->m_status = asEXECUTION_SUSPENDED;
    }
}

asCScriptFunction* ResolveScriptMethod(asCScriptObject* object, asCScriptFunction* function) noexcept {
    auto* objType = static_cast<asCObjectType*>(object->asCScriptObject::GetObjectType());
    if (function->funcType == asFUNC_VIRTUAL) {
        if (function->vfTableIdx >= 0 &&
            static_cast<asUINT>(function->vfTableIdx) < objType->virtualFunctionTable.GetLength()) {
            return objType->virtualFunctionTable[function->vfTableIdx];
        }
        return nullptr;
    }
    if (function->funcType == asFUNC_INTERFACE) {
        for (asUINT i = 0; i < objType->interfaces.GetLength(); ++i) {
            if (objType->interfaces[i] == function->objectType) {
                const asUINT idx = static_cast<asUINT>(function->vfTableIdx) + objType->interfaceVFTOffsets[i];
                if (idx < objType->virtualFunctionTable.GetLength()) {
                    return objType->virtualFunctionTable[idx];
                }
                return nullptr;
            }
        }
    }
    return nullptr;
}

void RecordProfileTarget(hotspot::CallSiteProfile* profile, void* target) noexcept {
    if (!profile || !target) return;
    profile->Record(target);
}

void CatchLocalException(asCContext* ctx, asSVMRegisters* regs,
                         asCScriptFunction* function,
                         const asSTryCatchInfo* catchInfo,
                         int catchNeedsCleanup) {
    if (!catchNeedsCleanup && ctx->m_status == asEXECUTION_EXCEPTION &&
        ctx->m_currentFunction == function && function->scriptData &&
        !ctx->m_needToCleanupArgs && !ctx->m_isStackMemoryNotAllocated &&
        !ctx->m_inExceptionHandler && regs->programPointer) {
        asDWORD* bytecode = function->scriptData->byteCode.AddressOf();
        const auto pos = static_cast<asUINT>(regs->programPointer - bytecode);
        if (pos >= catchInfo->tryPos && pos < catchInfo->catchPos) {
            regs->programPointer = bytecode + catchInfo->catchPos;
            ctx->m_status = asEXECUTION_ACTIVE;
            regs->doProcessSuspend = ctx->m_lineCallback || ctx->m_doSuspend ||
                                     ctx->m_doAbort || ctx->m_externalSuspendRequest;
            return;
        }
    }
    ctx->CleanStack(true);
    if (ctx->m_status == asEXECUTION_ACTIVE) {
        regs->doProcessSuspend = ctx->m_lineCallback || ctx->m_doSuspend ||
                                 ctx->m_doAbort || ctx->m_externalSuspendRequest;
    }
}

} // namespace

bool CanFastCallSimpleScript(const asCScriptFunction* function) noexcept {
    return function != nullptr &&
           function->funcType == asFUNC_SCRIPT &&
           function->scriptData != nullptr &&
           function->scriptData->tryCatchInfo.GetLength() == 0 &&
           function->scriptData->objVariableInfo.GetLength() == 0;
}

bool MatchesVirtualMethod(void* object, int slot, asCScriptFunction* expected) noexcept {
    if (!object || !expected) return false;
    auto* objType = static_cast<asCObjectType*>(
        static_cast<asCScriptObject*>(object)->asCScriptObject::GetObjectType());
    if (objType == expected->objectType) return true;
    if (slot < 0) return false;
    return static_cast<asUINT>(slot) < objType->virtualFunctionTable.GetLength() &&
           objType->virtualFunctionTable[slot] == expected;
}

int ResumeJitCallChain(asSVMRegisters* regs, asUINT callerCallStackLength, uint32_t maxDirectDepth) {
    auto* ctx = Ctx(regs);
    if (callerCallStackLength / CALLSTACK_FRAME_SIZE >= maxDirectDepth) {
        return kJitBcExit;
    }

    while (ctx->m_status == asEXECUTION_ACTIVE &&
           ctx->m_callStack.GetLength() > callerCallStackLength) {
        asCScriptFunction* fn = ctx->m_currentFunction;
        asDWORD* pc = regs->programPointer;
        if (!fn || !fn->scriptData || !fn->scriptData->jitFunction ||
            !pc || (*pc & 0xFFu) != asBC_JitEntry) {
            return kJitBcExit;
        }
        const asPWORD jitArg = asBC_PTRARG(pc);
        if (jitArg == 0) {
            return kJitBcExit;
        }
        asDWORD* beforePc = pc;
        fn->scriptData->jitFunction(regs, jitArg);
        // If Tier 0 cold trampoline simply stepped past asBC_JitEntry, hand back to interpreter
        if (ctx->m_status == asEXECUTION_ACTIVE &&
            ctx->m_currentFunction == fn &&
            regs->programPointer == beforePc + 1 + AS_PTR_SIZE) {
            return kJitBcExit;
        }
    }

    return (ctx->m_status == asEXECUTION_ACTIVE &&
            ctx->m_callStack.GetLength() == callerCallStackLength)
               ? kJitBcContinue
               : kJitBcExit;
}

int FastCallSimpleScript(asSVMRegisters* regs, asCScriptFunction* function, const asDWORD* nextBc) {
    if (regs->doProcessSuspend) [[unlikely]] {
        return CallScriptFunction(regs, function, nextBc);
    }

    auto* ctx = Ctx(regs);
    const asUINT callerLen = ctx->m_callStack.GetLength();
    if (callerLen / CALLSTACK_FRAME_SIZE >= kDefaultMaxDirectCallDepth) {
        regs->programPointer = const_cast<asDWORD*>(nextBc);
        PrepareScriptCall(ctx, function);
        return kJitBcExit;
    }

    regs->programPointer = const_cast<asDWORD*>(nextBc);
    if (!PushJitCallState(ctx)) {
        return kJitBcExit;
    }

    ctx->m_currentFunction = function;
    ctx->m_regs.programPointer = function->scriptData->byteCode.AddressOf();

    asDWORD* oldSp = ctx->m_regs.stackPointer;
    if (!ReserveJitStackSpace(ctx, static_cast<asUINT>(function->scriptData->stackNeeded))) {
        return kJitBcExit;
    }
    if (ctx->m_regs.stackPointer != oldSp) {
        const int argDwords = function->GetSpaceNeededForArguments() +
                              (function->objectType ? AS_PTR_SIZE : 0) +
                              (function->DoesReturnOnStack() ? AS_PTR_SIZE : 0);
        std::memcpy(ctx->m_regs.stackPointer, oldSp, static_cast<size_t>(argDwords) * sizeof(asDWORD));
    }

    ctx->m_regs.stackFramePointer = ctx->m_regs.stackPointer;
    InitHeapObjectLocals(ctx, function);
    ctx->m_regs.stackPointer -= function->scriptData->variableSpace;

    if (asJITFunction jit = function->scriptData->jitFunction) {
        jit(regs, 1);
        return (ctx->m_status == asEXECUTION_ACTIVE &&
                ctx->m_callStack.GetLength() == callerLen)
                   ? kJitBcContinue
                   : kJitBcExit;
    }
    return kJitBcExit;
}

int CallScriptFunction(asSVMRegisters* regs, asCScriptFunction* function, const asDWORD* nextBc) {
    auto* ctx = Ctx(regs);
    const asUINT callerLen = ctx->m_callStack.GetLength();
    regs->programPointer = const_cast<asDWORD*>(nextBc);
    PrepareScriptCall(ctx, function);
    if (ctx->m_status != asEXECUTION_ACTIVE) {
        return kJitBcExit;
    }
    if (callerLen / CALLSTACK_FRAME_SIZE >= kDefaultMaxDirectCallDepth) {
        return kJitBcExit;
    }
    asJITFunction jit = function->scriptData ? function->scriptData->jitFunction : nullptr;
    if (jit) {
        jit(regs, 1);
        return (ctx->m_status == asEXECUTION_ACTIVE &&
                ctx->m_callStack.GetLength() == callerLen)
                   ? kJitBcContinue
                   : kJitBcExit;
    }
    return kJitBcExit;
}

int InvokeSystemFunctionSafe(asSVMRegisters* regs, int funcId) {
    return CallSystemFunction(funcId, Ctx(regs));
}

enum class FastSysKind : uint8_t {
    None = 0,
    Int32Args,      // 0..4 x 32-bit int/uint/bool -> void / 32-bit / 64-bit int
    Int64Arg1,      // 1 x 64-bit int -> 64-bit int / 32-bit int / void
    Int64Arg2,      // 2 x 64-bit int -> 64-bit int / 32-bit int / void
    Float1ToFloat,  // float(float)
    Float2ToFloat,  // float(float, float)
    Double1ToDouble,// double(double)
    Double2ToDouble,// double(double, double)
};

FastSysKind ClassifyFastSysCall(const asCScriptFunction* function) noexcept {
    if (!function || function->funcType != asFUNC_SYSTEM || !function->sysFuncIntf ||
        function->DoesReturnOnStack()) {
        return FastSysKind::None;
    }
    const asSSystemFunctionInterface* sys = function->sysFuncIntf;
    if (sys->callConv != ICC_CDECL || sys->auxiliary != nullptr ||
        sys->takesObjByVal || sys->returnAutoHandle ||
        sys->cleanArgs.GetLength() != 0 || sys->hostReturnInMemory ||
        sys->hostReturnSize > 2) {
        return FastSysKind::None;
    }
    const asUINT argc = function->parameterTypes.GetLength();
    if (sys->hostReturnFloat) {
        if (function->returnType.IsFloatType() && sys->hostReturnSize == 1) {
            if (argc == 1 && function->parameterTypes[0].IsFloatType() && !function->parameterTypes[0].IsReference())
                return FastSysKind::Float1ToFloat;
            if (argc == 2 && function->parameterTypes[0].IsFloatType() && !function->parameterTypes[0].IsReference() &&
                function->parameterTypes[1].IsFloatType() && !function->parameterTypes[1].IsReference())
                return FastSysKind::Float2ToFloat;
        }
        if (function->returnType.IsDoubleType() && sys->hostReturnSize == 2) {
            if (argc == 1 && function->parameterTypes[0].IsDoubleType() && !function->parameterTypes[0].IsReference())
                return FastSysKind::Double1ToDouble;
            if (argc == 2 && function->parameterTypes[0].IsDoubleType() && !function->parameterTypes[0].IsReference() &&
                function->parameterTypes[1].IsDoubleType() && !function->parameterTypes[1].IsReference())
                return FastSysKind::Double2ToDouble;
        }
        return FastSysKind::None;
    }
    if ((function->returnType.IsObject() || function->returnType.IsFuncdef()) &&
        !function->returnType.IsReference() && !function->returnType.IsObjectHandle()) {
        return FastSysKind::None;
    }

    auto isInt32Param = [](const asCDataType& dt) noexcept {
        return !dt.IsReference() && !dt.IsObject() && !dt.IsFuncdef() &&
               !dt.IsFloatType() && !dt.IsDoubleType() && dt.GetSizeOnStackDWords() == 1;
    };
    auto isInt64Param = [](const asCDataType& dt) noexcept {
        return !dt.IsReference() && !dt.IsObject() && !dt.IsFuncdef() &&
               !dt.IsFloatType() && !dt.IsDoubleType() && dt.GetSizeOnStackDWords() == 2;
    };

    if (argc <= 4 && static_cast<asUINT>(sys->paramSize) == argc) {
        bool all32 = true;
        for (asUINT i = 0; i < argc; ++i) {
            if (!isInt32Param(function->parameterTypes[i])) { all32 = false; break; }
        }
        if (all32) return FastSysKind::Int32Args;
    }
    if (argc == 1 && sys->paramSize == 2 && isInt64Param(function->parameterTypes[0])) {
        return FastSysKind::Int64Arg1;
    }
    if (argc == 2 && sys->paramSize == 4 &&
        isInt64Param(function->parameterTypes[0]) && isInt64Param(function->parameterTypes[1])) {
        return FastSysKind::Int64Arg2;
    }
    return FastSysKind::None;
}

FastSysPlan ResolveFastSysCall(const asCScriptFunction* function) noexcept {
    const FastSysKind kind = ClassifyFastSysCall(function);
    if (kind == FastSysKind::None) return FastSysPlan{};

    const asSSystemFunctionInterface* sys = function->sysFuncIntf;
    const int paramDw = sys->paramSize;
    const bool isPrimRet = !function->returnType.IsObject() && !function->returnType.IsFuncdef();
    constexpr bool k64 = (sizeof(void*) == 8);

    switch (kind) {
    case FastSysKind::Int32Args:
        if (isPrimRet && sys->hostReturnSize == 1) {
            if (paramDw == 0) return {FastSysDispatch::I32_0_R32, reinterpret_cast<const void*>(&FastSysI32_0_R32), 0};
            if (paramDw == 1) return {FastSysDispatch::I32_1_R32, reinterpret_cast<const void*>(&FastSysI32_1_R32), 1};
            if (paramDw == 2) return {FastSysDispatch::I32_2_R32, reinterpret_cast<const void*>(&FastSysI32_2_R32), 2};
        }
        return {FastSysDispatch::GenericFast, reinterpret_cast<const void*>(&FastSysCallI32), paramDw};
    case FastSysKind::Int64Arg1:
        if constexpr (k64) {
            if (isPrimRet && sys->hostReturnSize == 2) {
                return {FastSysDispatch::I64_1_R64, reinterpret_cast<const void*>(&FastSysI64_1_R64), 2};
            }
        }
        return {FastSysDispatch::GenericFast, reinterpret_cast<const void*>(&FastSysCallI64), 2};
    case FastSysKind::Int64Arg2:
        if constexpr (k64) {
            if (isPrimRet && sys->hostReturnSize == 2) {
                return {FastSysDispatch::I64_2_R64, reinterpret_cast<const void*>(&FastSysI64_2_R64), 4};
            }
        }
        return {FastSysDispatch::GenericFast, reinterpret_cast<const void*>(&FastSysCallI64), 4};
    case FastSysKind::Float1ToFloat:
        if constexpr (k64) {
            return {FastSysDispatch::F32_1_RF32, reinterpret_cast<const void*>(&FastSysF32_1_RF32), 1};
        } else {
            return {FastSysDispatch::GenericFast, reinterpret_cast<const void*>(&FastSysCallF32), 1};
        }
    case FastSysKind::Float2ToFloat:
        return {FastSysDispatch::GenericFast, reinterpret_cast<const void*>(&FastSysCallF32), 2};
    case FastSysKind::Double1ToDouble:
        if constexpr (k64) {
            return {FastSysDispatch::F64_1_RF64, reinterpret_cast<const void*>(&FastSysF64_1_RF64), 2};
        } else {
            return {FastSysDispatch::GenericFast, reinterpret_cast<const void*>(&FastSysCallF64), 2};
        }
    case FastSysKind::Double2ToDouble:
        return {FastSysDispatch::GenericFast, reinterpret_cast<const void*>(&FastSysCallF64), 4};
    default:
        return FastSysPlan{};
    }
}

FastSysHelperFn GetFastSysHelper(const asCScriptFunction* function) noexcept {
    switch (ClassifyFastSysCall(function)) {
    case FastSysKind::Int32Args:      return &FastSysCallI32;
    case FastSysKind::Int64Arg1:
    case FastSysKind::Int64Arg2:      return &FastSysCallI64;
    case FastSysKind::Float1ToFloat:
    case FastSysKind::Float2ToFloat:  return &FastSysCallF32;
    case FastSysKind::Double1ToDouble:
    case FastSysKind::Double2ToDouble:return &FastSysCallF64;
    default:                          return nullptr;
    }
}

bool CanUseFastScalarSysCall(const asCScriptFunction* function) noexcept {
    return GetFastSysHelper(function) != nullptr;
}

int FastSysCallI32(asSVMRegisters* regs, asCScriptFunction* function) {
    auto* ctx = Ctx(regs);
    const asSSystemFunctionInterface* sys = function->sysFuncIntf;
    const asDWORD* args = regs->stackPointer;
    const int n = sys->paramSize;
    const asPWORD addr = FuncPtrToUInt(sys->func);

    regs->objectType = function->returnType.GetTypeInfo();
    ctx->m_callingSystemFunction = function;

    auto call32 = [&]<typename Ret>() -> Ret {
        switch (n) {
        case 0: return reinterpret_cast<Ret (*)()>(addr)();
        case 1: return reinterpret_cast<Ret (*)(asDWORD)>(addr)(args[0]);
        case 2: return reinterpret_cast<Ret (*)(asDWORD, asDWORD)>(addr)(args[0], args[1]);
        case 3: return reinterpret_cast<Ret (*)(asDWORD, asDWORD, asDWORD)>(addr)(args[0], args[1], args[2]);
        default: return reinterpret_cast<Ret (*)(asDWORD, asDWORD, asDWORD, asDWORD)>(addr)(args[0], args[1], args[2], args[3]);
        }
    };

    asQWORD result = 0;
#ifdef AS_NO_EXCEPTIONS
    if (sys->hostReturnSize == 0)      call32.template operator()<void>();
    else if (sys->hostReturnSize == 1) result = call32.template operator()<asDWORD>();
    else                               result = call32.template operator()<asQWORD>();
#else
    try {
        if (sys->hostReturnSize == 0)      call32.template operator()<void>();
        else if (sys->hostReturnSize == 1) result = call32.template operator()<asDWORD>();
        else                               result = call32.template operator()<asQWORD>();
    } catch (...) {
        ctx->HandleAppException();
    }
#endif
    ctx->m_callingSystemFunction = nullptr;

    if ((function->returnType.IsObject() || function->returnType.IsFuncdef()) &&
        !function->returnType.IsReference()) {
        regs->objectRegister = reinterpret_cast<void*>(static_cast<asPWORD>(result));
    } else if (sys->hostReturnSize == 1) {
        StoreValueReg32(regs, static_cast<asDWORD>(result));
    } else if (sys->hostReturnSize == 2) {
        regs->valueRegister = result;
    }
    return n;
}

int FastSysCallI64(asSVMRegisters* regs, asCScriptFunction* function) {
    auto* ctx = Ctx(regs);
    const asSSystemFunctionInterface* sys = function->sysFuncIntf;
    const asDWORD* args = regs->stackPointer;
    const int paramDwords = sys->paramSize;
    const asPWORD addr = FuncPtrToUInt(sys->func);

    regs->objectType = function->returnType.GetTypeInfo();
    ctx->m_callingSystemFunction = function;

    auto dispatch = [&]() -> asQWORD {
        const asQWORD a0 = LoadUnaligned<asQWORD>(args);
        if (paramDwords == 2) {
            if (sys->hostReturnSize == 0) { reinterpret_cast<void (*)(asQWORD)>(addr)(a0); return 0; }
            if (sys->hostReturnSize == 1) return reinterpret_cast<asDWORD (*)(asQWORD)>(addr)(a0);
            return reinterpret_cast<asQWORD (*)(asQWORD)>(addr)(a0);
        }
        const asQWORD a1 = LoadUnaligned<asQWORD>(args + 2);
        if (sys->hostReturnSize == 0) { reinterpret_cast<void (*)(asQWORD, asQWORD)>(addr)(a0, a1); return 0; }
        if (sys->hostReturnSize == 1) return reinterpret_cast<asDWORD (*)(asQWORD, asQWORD)>(addr)(a0, a1);
        return reinterpret_cast<asQWORD (*)(asQWORD, asQWORD)>(addr)(a0, a1);
    };

    asQWORD result = 0;
#ifdef AS_NO_EXCEPTIONS
    result = dispatch();
#else
    try {
        result = dispatch();
    } catch (...) {
        ctx->HandleAppException();
    }
#endif
    ctx->m_callingSystemFunction = nullptr;

    if (sys->hostReturnSize == 1)      StoreValueReg32(regs, static_cast<asDWORD>(result));
    else if (sys->hostReturnSize == 2) regs->valueRegister = result;
    return paramDwords;
}

int FastSysCallF32(asSVMRegisters* regs, asCScriptFunction* function) {
    auto* ctx = Ctx(regs);
    const asSSystemFunctionInterface* sys = function->sysFuncIntf;
    const asDWORD* args = regs->stackPointer;
    const int paramDwords = sys->paramSize;
    const asPWORD addr = FuncPtrToUInt(sys->func);

    regs->objectType = nullptr;
    ctx->m_callingSystemFunction = function;

    float r = 0.0f;
#ifdef AS_NO_EXCEPTIONS
    r = (paramDwords == 1)
            ? reinterpret_cast<float (*)(float)>(addr)(LoadUnaligned<float>(args))
            : reinterpret_cast<float (*)(float, float)>(addr)(LoadUnaligned<float>(args), LoadUnaligned<float>(args + 1));
#else
    try {
        r = (paramDwords == 1)
                ? reinterpret_cast<float (*)(float)>(addr)(LoadUnaligned<float>(args))
                : reinterpret_cast<float (*)(float, float)>(addr)(LoadUnaligned<float>(args), LoadUnaligned<float>(args + 1));
    } catch (...) {
        ctx->HandleAppException();
    }
#endif
    ctx->m_callingSystemFunction = nullptr;
    StoreValueReg32(regs, std::bit_cast<asDWORD>(r));
    return paramDwords;
}

int FastSysCallF64(asSVMRegisters* regs, asCScriptFunction* function) {
    auto* ctx = Ctx(regs);
    const asSSystemFunctionInterface* sys = function->sysFuncIntf;
    const asDWORD* args = regs->stackPointer;
    const int paramDwords = sys->paramSize;
    const asPWORD addr = FuncPtrToUInt(sys->func);

    regs->objectType = nullptr;
    ctx->m_callingSystemFunction = function;

    double r = 0.0;
#ifdef AS_NO_EXCEPTIONS
    r = (paramDwords == 2)
            ? reinterpret_cast<double (*)(double)>(addr)(LoadUnaligned<double>(args))
            : reinterpret_cast<double (*)(double, double)>(addr)(LoadUnaligned<double>(args), LoadUnaligned<double>(args + 2));
#else
    try {
        r = (paramDwords == 2)
                ? reinterpret_cast<double (*)(double)>(addr)(LoadUnaligned<double>(args))
                : reinterpret_cast<double (*)(double, double)>(addr)(LoadUnaligned<double>(args), LoadUnaligned<double>(args + 2));
    } catch (...) {
        ctx->HandleAppException();
    }
#endif
    ctx->m_callingSystemFunction = nullptr;
    regs->valueRegister = std::bit_cast<asQWORD>(r);
    return paramDwords;
}

asDWORD FastSysI32_0_R32(asSVMRegisters* regs, asCScriptFunction* function) {
    auto* ctx = Ctx(regs);
    const asPWORD addr = FuncPtrToUInt(function->sysFuncIntf->func);
    ctx->m_callingSystemFunction = function;
    asDWORD r = 0;
#ifdef AS_NO_EXCEPTIONS
    r = reinterpret_cast<asDWORD (*)()>(addr)();
#else
    try { r = reinterpret_cast<asDWORD (*)()>(addr)(); } catch (...) { ctx->HandleAppException(); }
#endif
    ctx->m_callingSystemFunction = nullptr;
    return r;
}

asDWORD FastSysI32_1_R32(asSVMRegisters* regs, asCScriptFunction* function, asDWORD a0) {
    auto* ctx = Ctx(regs);
    const asPWORD addr = FuncPtrToUInt(function->sysFuncIntf->func);
    ctx->m_callingSystemFunction = function;
    asDWORD r = 0;
#ifdef AS_NO_EXCEPTIONS
    r = reinterpret_cast<asDWORD (*)(asDWORD)>(addr)(a0);
#else
    try { r = reinterpret_cast<asDWORD (*)(asDWORD)>(addr)(a0); } catch (...) { ctx->HandleAppException(); }
#endif
    ctx->m_callingSystemFunction = nullptr;
    return r;
}

asDWORD FastSysI32_2_R32(asSVMRegisters* regs, asCScriptFunction* function, asDWORD a0, asDWORD a1) {
    auto* ctx = Ctx(regs);
    const asPWORD addr = FuncPtrToUInt(function->sysFuncIntf->func);
    ctx->m_callingSystemFunction = function;
    asDWORD r = 0;
#ifdef AS_NO_EXCEPTIONS
    r = reinterpret_cast<asDWORD (*)(asDWORD, asDWORD)>(addr)(a0, a1);
#else
    try { r = reinterpret_cast<asDWORD (*)(asDWORD, asDWORD)>(addr)(a0, a1); } catch (...) { ctx->HandleAppException(); }
#endif
    ctx->m_callingSystemFunction = nullptr;
    return r;
}

asQWORD FastSysI64_1_R64(asSVMRegisters* regs, asCScriptFunction* function, asQWORD a0) {
    auto* ctx = Ctx(regs);
    const asPWORD addr = FuncPtrToUInt(function->sysFuncIntf->func);
    ctx->m_callingSystemFunction = function;
    asQWORD r = 0;
#ifdef AS_NO_EXCEPTIONS
    r = reinterpret_cast<asQWORD (*)(asQWORD)>(addr)(a0);
#else
    try { r = reinterpret_cast<asQWORD (*)(asQWORD)>(addr)(a0); } catch (...) { ctx->HandleAppException(); }
#endif
    ctx->m_callingSystemFunction = nullptr;
    return r;
}

asQWORD FastSysI64_2_R64(asSVMRegisters* regs, asCScriptFunction* function, asQWORD a0, asQWORD a1) {
    auto* ctx = Ctx(regs);
    const asPWORD addr = FuncPtrToUInt(function->sysFuncIntf->func);
    ctx->m_callingSystemFunction = function;
    asQWORD r = 0;
#ifdef AS_NO_EXCEPTIONS
    r = reinterpret_cast<asQWORD (*)(asQWORD, asQWORD)>(addr)(a0, a1);
#else
    try { r = reinterpret_cast<asQWORD (*)(asQWORD, asQWORD)>(addr)(a0, a1); } catch (...) { ctx->HandleAppException(); }
#endif
    ctx->m_callingSystemFunction = nullptr;
    return r;
}

float FastSysF32_1_RF32(asSVMRegisters* regs, asCScriptFunction* function, float a0) {
    auto* ctx = Ctx(regs);
    const asPWORD addr = FuncPtrToUInt(function->sysFuncIntf->func);
    ctx->m_callingSystemFunction = function;
    float r = 0.0f;
#ifdef AS_NO_EXCEPTIONS
    r = reinterpret_cast<float (*)(float)>(addr)(a0);
#else
    try { r = reinterpret_cast<float (*)(float)>(addr)(a0); } catch (...) { ctx->HandleAppException(); }
#endif
    ctx->m_callingSystemFunction = nullptr;
    return r;
}

double FastSysF64_1_RF64(asSVMRegisters* regs, asCScriptFunction* function, double a0) {
    auto* ctx = Ctx(regs);
    const asPWORD addr = FuncPtrToUInt(function->sysFuncIntf->func);
    ctx->m_callingSystemFunction = function;
    double r = 0.0;
#ifdef AS_NO_EXCEPTIONS
    r = reinterpret_cast<double (*)(double)>(addr)(a0);
#else
    try { r = reinterpret_cast<double (*)(double)>(addr)(a0); } catch (...) { ctx->HandleAppException(); }
#endif
    ctx->m_callingSystemFunction = nullptr;
    return r;
}

FastThisCall1Fn GetFastThisCall1Helper(const asCScriptFunction* function) noexcept {
    if (!function || function->funcType != asFUNC_SYSTEM || !function->sysFuncIntf) {
        return nullptr;
    }
    const asSSystemFunctionInterface* sys = function->sysFuncIntf;
    if (sys->baseOffset != 0 || sys->compositeOffset != 0 ||
        sys->isCompositeIndirect || sys->auxiliary != nullptr ||
        sys->hostReturnInMemory) {
        return nullptr;
    }
    if (sys->callConv == ICC_THISCALL)       return &FastThisCall1Member;
    if (sys->callConv == ICC_CDECL_OBJFIRST) return &FastThisCall1ObjFirst;
    if (sys->callConv == ICC_CDECL_OBJLAST)  return &FastThisCall1ObjLast;
    return nullptr;
}

void* FastThisCall1Member(asSVMRegisters* regs, asCScriptFunction* function, void* obj, int arg) {
    auto* ctx = Ctx(regs);
    const asPWORD addr = FuncPtrToUInt(function->sysFuncIntf->func);
    ctx->m_callingSystemFunction = function;
    void* ptr = nullptr;
    auto callFn = [&]() -> void* {
#if defined(_MSC_VER) && defined(_M_IX86)
        using Mfn = void* (__thiscall*)(void*, int);
        return reinterpret_cast<Mfn>(addr)(obj, arg);
#else
        using Fn = void* (*)(void*, int);
        return reinterpret_cast<Fn>(addr)(obj, arg);
#endif
    };
#ifdef AS_NO_EXCEPTIONS
    ptr = callFn();
#else
    try {
        ptr = callFn();
    } catch (...) {
        ctx->HandleAppException();
    }
#endif
    ctx->m_callingSystemFunction = nullptr;
    return ptr;
}

void* FastThisCall1ObjFirst(asSVMRegisters* regs, asCScriptFunction* function, void* obj, int arg) {
    auto* ctx = Ctx(regs);
    const asPWORD addr = FuncPtrToUInt(function->sysFuncIntf->func);
    ctx->m_callingSystemFunction = function;
    void* ptr = nullptr;
#ifdef AS_NO_EXCEPTIONS
    ptr = reinterpret_cast<void* (*)(void*, int)>(addr)(obj, arg);
#else
    try {
        ptr = reinterpret_cast<void* (*)(void*, int)>(addr)(obj, arg);
    } catch (...) {
        ctx->HandleAppException();
    }
#endif
    ctx->m_callingSystemFunction = nullptr;
    return ptr;
}

void* FastThisCall1ObjLast(asSVMRegisters* regs, asCScriptFunction* function, void* obj, int arg) {
    auto* ctx = Ctx(regs);
    const asPWORD addr = FuncPtrToUInt(function->sysFuncIntf->func);
    ctx->m_callingSystemFunction = function;
    void* ptr = nullptr;
#ifdef AS_NO_EXCEPTIONS
    ptr = reinterpret_cast<void* (*)(int, void*)>(addr)(arg, obj);
#else
    try {
        ptr = reinterpret_cast<void* (*)(int, void*)>(addr)(arg, obj);
    } catch (...) {
        ctx->HandleAppException();
    }
#endif
    ctx->m_callingSystemFunction = nullptr;
    return ptr;
}

template <typename T>
inline void ForwardAppExceptionIfSupported(T* ctx) {
    if constexpr (requires(T* c) { c->ForwardAppException(); }) {
        ctx->ForwardAppException();
    }
}

int FinishSystemCall(asSVMRegisters* regs) {
    auto* ctx = Ctx(regs);
    ForwardAppExceptionIfSupported(ctx);
    if (ctx->m_doSuspend) {
        ctx->m_status = asEXECUTION_SUSPENDED;
        return kJitBcExit;
    }
    return ctx->m_status == asEXECUTION_ACTIVE ? kJitBcContinue : kJitBcExit;
}

int FinishSystemCallAt(asSVMRegisters* regs, asCScriptFunction* function,
                       const asSTryCatchInfo* catchInfo, int catchNeedsCleanup) {
    auto* ctx = Ctx(regs);
    ForwardAppExceptionIfSupported(ctx);
    if (ctx->m_status == asEXECUTION_EXCEPTION && ctx->m_exceptionWillBeCaught) {
        CatchLocalException(ctx, regs, function, catchInfo, catchNeedsCleanup);
        const asDWORD* catchBc = function->scriptData->byteCode.AddressOf() + catchInfo->catchPos;
        if (ctx->m_status == asEXECUTION_ACTIVE &&
            ctx->m_currentFunction == function &&
            regs->programPointer == catchBc) {
            return kJitBcCaught;
        }
        return kJitBcExit;
    }
    return FinishSystemCall(regs);
}

void RaiseInternalException(asSVMRegisters* regs, const asDWORD* bc, const char* message) {
    regs->programPointer = const_cast<asDWORD*>(bc);
    Ctx(regs)->SetInternalException(message);
}

int RaiseAndCatchInternalException(asSVMRegisters* regs, const asDWORD* bc,
                                   const char* message, asCScriptFunction* function,
                                   const asSTryCatchInfo* catchInfo, int catchNeedsCleanup) {
    auto* ctx = Ctx(regs);
    regs->programPointer = const_cast<asDWORD*>(bc);
    ctx->SetInternalException(message, true);
    if (ctx->m_exceptionWillBeCaught) {
        CatchLocalException(ctx, regs, function, catchInfo, catchNeedsCleanup);
    }
    const asDWORD* catchBc = function->scriptData->byteCode.AddressOf() + catchInfo->catchPos;
    return (ctx->m_status == asEXECUTION_ACTIVE &&
            ctx->m_currentFunction == function &&
            regs->programPointer == catchBc)
               ? kJitBcContinue
               : kJitBcExit;
}

int CallFunctionPointerProfiled(asSVMRegisters* regs, asCScriptFunction* func,
                                const asDWORD* callBc, const asDWORD* nextBc,
                                hotspot::CallSiteProfile* profile) {
    auto* ctx = Ctx(regs);
    const asUINT callerLen = ctx->m_callStack.GetLength();
    bool systemCall = false;
    bool scriptCall = false;
    regs->programPointer = const_cast<asDWORD*>(callBc);

    if (!func) [[unlikely]] {
        regs->programPointer = const_cast<asDWORD*>(nextBc);
        ctx->m_needToCleanupArgs = true;
        ctx->SetInternalException(TXT_UNBOUND_FUNCTION);
        return kJitBcExit;
    }

    RecordProfileTarget(profile, func);

    if (func->funcType == asFUNC_SCRIPT) {
        regs->programPointer = const_cast<asDWORD*>(nextBc);
        PrepareScriptCall(ctx, func);
        scriptCall = true;
    } else if (func->funcType == asFUNC_DELEGATE) {
        PushPtr(regs, reinterpret_cast<asPWORD>(func->objForDelegate));
        if (func->funcForDelegate->funcType == asFUNC_SYSTEM) {
            regs->stackPointer += CallSystemFunction(func->funcForDelegate->id, ctx);
            regs->programPointer = const_cast<asDWORD*>(nextBc);
            systemCall = true;
        } else {
            regs->programPointer = const_cast<asDWORD*>(nextBc);
            ctx->CallInterfaceMethod(func->funcForDelegate);
            scriptCall = true;
        }
    } else if (func->funcType == asFUNC_SYSTEM) {
        regs->stackPointer += CallSystemFunction(func->id, ctx);
        regs->programPointer = const_cast<asDWORD*>(nextBc);
        systemCall = true;
    } else if (func->funcType == asFUNC_IMPORTED) {
        regs->programPointer = const_cast<asDWORD*>(nextBc);
        const int funcId = ctx->m_engine->importedFunctions[func->id & ~FUNC_IMPORTED]->boundFunctionId;
        if (funcId > 0) {
            asCScriptFunction* bound = ctx->m_engine->scriptFunctions[funcId];
            if (bound->funcType == asFUNC_SCRIPT) {
                PrepareScriptCall(ctx, bound);
                scriptCall = true;
            } else if (bound->funcType == asFUNC_SYSTEM) {
                regs->stackPointer += CallSystemFunction(bound->id, ctx);
                systemCall = true;
            } else {
                ctx->CallScriptFunction(bound);
                scriptCall = true;
            }
        } else {
            ctx->m_needToCleanupArgs = true;
            ctx->SetInternalException(TXT_UNBOUND_FUNCTION);
        }
    } else {
        assert(false);
    }

    if (scriptCall) {
        return ResumeJitCallChain(regs, callerLen);
    }
    return (systemCall && ctx->m_status == asEXECUTION_ACTIVE && !ctx->m_doSuspend)
               ? kJitBcContinue
               : kJitBcExit;
}

int CallFunctionPointer(asSVMRegisters* regs, asCScriptFunction* func,
                        const asDWORD* callBc, const asDWORD* nextBc) {
    return CallFunctionPointerProfiled(regs, func, callBc, nextBc, nullptr);
}

int CallInterfaceMethodProfiled(asSVMRegisters* regs, const asDWORD* bc,
                                hotspot::CallSiteProfile* profile) {
    auto* ctx = Ctx(regs);
    const asDWORD* nextBc = NextBc(bc, 2);
    auto* object = reinterpret_cast<asCScriptObject*>(LoadUnaligned<asPWORD>(regs->stackPointer));
    if (!object) [[unlikely]] {
        regs->programPointer = const_cast<asDWORD*>(nextBc);
        ctx->m_needToCleanupArgs = true;
        ctx->SetInternalException(TXT_NULL_POINTER_ACCESS);
        return kJitBcExit;
    }
    auto* decl = ctx->m_engine->GetScriptFunction(asBC_INTARG(bc));
    asCScriptFunction* realFn = ResolveScriptMethod(object, decl);
    if (!realFn) [[unlikely]] {
        regs->programPointer = const_cast<asDWORD*>(nextBc);
        ctx->m_needToCleanupArgs = true;
        ctx->SetInternalException(TXT_NULL_POINTER_ACCESS);
        return kJitBcExit;
    }
    RecordProfileTarget(profile, realFn);
    return CallScriptFunction(regs, realFn, nextBc);
}

int BcJitEntry(asSVMRegisters* regs, const asDWORD* bc) {
    regs->programPointer = NextBc(bc, 1 + AS_PTR_SIZE);
    return kJitBcContinue;
}

int BcCall(asSVMRegisters* regs, const asDWORD* bc) {
    auto* ctx = Ctx(regs);
    return CallScriptFunction(regs, ctx->m_engine->scriptFunctions[asBC_INTARG(bc)], NextBc(bc, 2));
}

int BcRet(asSVMRegisters* regs, const asDWORD* bc) {
    auto* ctx = Ctx(regs);
    if (ctx->m_callStack.GetLength() == 0 ||
        ctx->m_callStack[ctx->m_callStack.GetLength() - CALLSTACK_FRAME_SIZE] == 0) {
        ctx->m_status = asEXECUTION_FINISHED;
        return kJitBcExit;
    }
    const asWORD popSize = asBC_WORDARG0(bc);
    PopJitCallState(ctx);
    regs->stackPointer += popSize;
    return kJitBcExit;
}

int BcCallSys(asSVMRegisters* regs, const asDWORD* bc) {
    auto* ctx = Ctx(regs);
    const int i = asBC_INTARG(bc);
    regs->programPointer = const_cast<asDWORD*>(bc);
    regs->stackPointer += CallSystemFunction(i, ctx);
    regs->programPointer = NextBc(bc, 2);
    return regs->doProcessSuspend ? FinishSystemCall(regs) : kJitBcContinue;
}

int BcCallBnd(asSVMRegisters* regs, const asDWORD* bc) {
    auto* ctx = Ctx(regs);
    const int i = asBC_INTARG(bc);
    regs->programPointer = const_cast<asDWORD*>(bc);
    const int funcId = ctx->m_engine->importedFunctions[i & ~FUNC_IMPORTED]->boundFunctionId;
    if (funcId == -1) [[unlikely]] {
        regs->programPointer = NextBc(bc, 2);
        ctx->m_needToCleanupArgs = true;
        ctx->SetInternalException(TXT_UNBOUND_FUNCTION);
        return kJitBcExit;
    }
    asCScriptFunction* func = ctx->m_engine->GetScriptFunction(funcId);
    if (func->funcType == asFUNC_SCRIPT) {
        return CallScriptFunction(regs, func, NextBc(bc, 2));
    }
    if (func->funcType == asFUNC_SYSTEM) {
        regs->stackPointer += CallSystemFunction(func->id, ctx);
        regs->programPointer = NextBc(bc, 2);
        return regs->doProcessSuspend ? FinishSystemCall(regs) : kJitBcContinue;
    }
    if (func->funcType == asFUNC_DELEGATE) {
        return CallFunctionPointer(regs, func, bc, NextBc(bc, 2));
    }
    assert(false);
    return kJitBcExit;
}

int BcCallIntf(asSVMRegisters* regs, const asDWORD* bc) {
    return CallInterfaceMethodProfiled(regs, bc, nullptr);
}

int BcCallPtr(asSVMRegisters* regs, const asDWORD* bc) {
    auto* func = reinterpret_cast<asCScriptFunction*>(LoadLocal<asPWORD>(regs, asBC_SWORDARG1(bc)));
    return CallFunctionPointerProfiled(regs, func, bc, NextBc(bc, 2), nullptr);
}

int BcThiscall1(asSVMRegisters* regs, const asDWORD* bc) {
    auto* ctx = Ctx(regs);
    const int i = asBC_INTARG(bc);
    regs->programPointer = const_cast<asDWORD*>(bc);
    auto* obj = reinterpret_cast<void*>(LoadUnaligned<asPWORD>(regs->stackPointer));
    if (!obj) [[unlikely]] {
        ctx->SetInternalException(TXT_NULL_POINTER_ACCESS);
        return kJitBcExit;
    }
    regs->stackPointer += AS_PTR_SIZE;
    const int arg = static_cast<int>(*regs->stackPointer);
    ++regs->stackPointer;

    ctx->m_callingSystemFunction = ctx->m_engine->scriptFunctions[i];
    void* ptr = nullptr;
#ifdef AS_NO_EXCEPTIONS
    ptr = ctx->m_engine->CallObjectMethodRetPtr(obj, arg, ctx->m_callingSystemFunction);
#else
    try {
        ptr = ctx->m_engine->CallObjectMethodRetPtr(obj, arg, ctx->m_callingSystemFunction);
    } catch (...) {
        ctx->HandleAppException();
    }
#endif
    ctx->m_callingSystemFunction = nullptr;
    ForwardAppExceptionIfSupported(ctx);
    StoreValueRegPtr(regs, reinterpret_cast<asPWORD>(ptr));
    regs->programPointer = NextBc(bc, 2);
    if (regs->doProcessSuspend) {
        if (ctx->m_doSuspend) {
            ctx->m_status = asEXECUTION_SUSPENDED;
            return kJitBcExit;
        }
        if (ctx->m_status != asEXECUTION_ACTIVE) {
            return kJitBcExit;
        }
    }
    return kJitBcContinue;
}

int BcJmpP(asSVMRegisters* regs, const asDWORD* bc) {
    const int idx = LoadLocal<int>(regs, asBC_SWORDARG0(bc));
    regs->programPointer = const_cast<asDWORD*>(bc + 1 + static_cast<ptrdiff_t>(idx) * 2);
    return kJitBcExit;
}

int BcSuspend(asSVMRegisters* regs, const asDWORD* bc) {
    auto* ctx = Ctx(regs);
    if (regs->doProcessSuspend) {
        if (ctx->m_lineCallback) {
            regs->programPointer = const_cast<asDWORD*>(bc);
            ctx->CallLineCallback();
        }
        if (ctx->m_doSuspend) {
            regs->programPointer = NextBc(bc, 1);
            ctx->m_status = asEXECUTION_SUSPENDED;
            return kJitBcExit;
        }
    }
    regs->programPointer = NextBc(bc, 1);
    return kJitBcContinue;
}

} // namespace asjit::bc::helpers
