#pragma once

#include <angelscript.h>

class asCContext;
class asCScriptFunction;
struct asSTryCatchInfo;

namespace asjit::hotspot {
struct CallSiteProfile;
}

namespace asjit::bc::helpers {

constexpr uint32_t kDefaultMaxDirectCallDepth = 128;

[[nodiscard]] bool CanFastCallSimpleScript(const asCScriptFunction* function) noexcept;

int ResumeJitCallChain(asSVMRegisters* regs, asUINT callerCallStackLength,
                       uint32_t maxDirectDepth = kDefaultMaxDirectCallDepth);

int FastCallSimpleScript(asSVMRegisters* regs, asCScriptFunction* function,
                         const asDWORD* nextBc);

int CallScriptFunction(asSVMRegisters* regs, asCScriptFunction* function,
                       const asDWORD* nextBc);

int CallFunctionPointer(asSVMRegisters* regs, asCScriptFunction* func,
                        const asDWORD* callBc, const asDWORD* nextBc);

int CallFunctionPointerProfiled(asSVMRegisters* regs, asCScriptFunction* func,
                                const asDWORD* callBc, const asDWORD* nextBc,
                                hotspot::CallSiteProfile* profile);

int CallInterfaceMethodProfiled(asSVMRegisters* regs, const asDWORD* bc,
                                hotspot::CallSiteProfile* profile);

[[nodiscard]] bool MatchesVirtualMethod(void* object, int slot,
                                        asCScriptFunction* expected) noexcept;

int FinishSystemCall(asSVMRegisters* regs);
int FinishSystemCallAt(asSVMRegisters* regs, asCScriptFunction* function,
                       const asSTryCatchInfo* catchInfo, int catchNeedsCleanup);

void RaiseInternalException(asSVMRegisters* regs, const asDWORD* bc, const char* message);

int RaiseAndCatchInternalException(asSVMRegisters* regs, const asDWORD* bc,
                                   const char* message, asCScriptFunction* function,
                                   const asSTryCatchInfo* catchInfo, int catchNeedsCleanup);

// Exception-safe system call helper for all platforms/ABIs
int InvokeSystemFunctionSafe(asSVMRegisters* regs, int funcId);

// Fast native C++ exception-safe scalar system call wrappers (resolved at compile time, zero runtime dispatch)
enum class FastSysDispatch : uint8_t {
    None = 0,
    GenericFast, // int (*)(asSVMRegisters*, asCScriptFunction*)
    I32_0_R32,   // asDWORD (*)(asSVMRegisters*, asCScriptFunction*)
    I32_1_R32,   // asDWORD (*)(asSVMRegisters*, asCScriptFunction*, asDWORD)
    I32_2_R32,   // asDWORD (*)(asSVMRegisters*, asCScriptFunction*, asDWORD, asDWORD)
    I64_1_R64,   // asQWORD (*)(asSVMRegisters*, asCScriptFunction*, asQWORD)
    I64_2_R64,   // asQWORD (*)(asSVMRegisters*, asCScriptFunction*, asQWORD, asQWORD)
    F32_1_RF32,  // float   (*)(asSVMRegisters*, asCScriptFunction*, float)
    F64_1_RF64,  // double  (*)(asSVMRegisters*, asCScriptFunction*, double)
};

struct FastSysPlan {
    FastSysDispatch kind        = FastSysDispatch::None;
    const void*     helper      = nullptr;
    int             paramDwords = 0;
};

using FastSysHelperFn = int (*)(asSVMRegisters*, asCScriptFunction*);
[[nodiscard]] FastSysPlan     ResolveFastSysCall(const asCScriptFunction* function) noexcept;
[[nodiscard]] FastSysHelperFn GetFastSysHelper(const asCScriptFunction* function) noexcept;
[[nodiscard]] bool            CanUseFastScalarSysCall(const asCScriptFunction* function) noexcept;
int     FastSysCallI32(asSVMRegisters* regs, asCScriptFunction* function);
int     FastSysCallI64(asSVMRegisters* regs, asCScriptFunction* function);
int     FastSysCallF32(asSVMRegisters* regs, asCScriptFunction* function);
int     FastSysCallF64(asSVMRegisters* regs, asCScriptFunction* function);
asDWORD FastSysI32_0_R32(asSVMRegisters* regs, asCScriptFunction* function);
asDWORD FastSysI32_1_R32(asSVMRegisters* regs, asCScriptFunction* function, asDWORD a0);
asDWORD FastSysI32_2_R32(asSVMRegisters* regs, asCScriptFunction* function, asDWORD a0, asDWORD a1);
asQWORD FastSysI64_1_R64(asSVMRegisters* regs, asCScriptFunction* function, asQWORD a0);
asQWORD FastSysI64_2_R64(asSVMRegisters* regs, asCScriptFunction* function, asQWORD a0, asQWORD a1);
float   FastSysF32_1_RF32(asSVMRegisters* regs, asCScriptFunction* function, float a0);
double  FastSysF64_1_RF64(asSVMRegisters* regs, asCScriptFunction* function, double a0);

// Fast native C++ exception-safe THISCALL1 helpers (array<T>::opIndex and 1-int-arg methods returning ptr/ref)
using FastThisCall1Fn = void* (*)(asSVMRegisters*, asCScriptFunction*, void*, int);
[[nodiscard]] FastThisCall1Fn GetFastThisCall1Helper(const asCScriptFunction* function) noexcept;
void* FastThisCall1Member(asSVMRegisters* regs, asCScriptFunction* function, void* obj, int arg);
void* FastThisCall1ObjFirst(asSVMRegisters* regs, asCScriptFunction* function, void* obj, int arg);
void* FastThisCall1ObjLast(asSVMRegisters* regs, asCScriptFunction* function, void* obj, int arg);

} // namespace asjit::bc::helpers
