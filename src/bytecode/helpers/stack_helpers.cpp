#include "bytecode/helpers/all_helpers.h"
#include "bytecode/helpers/helper_context.h"

#include <as_texts.h>

namespace asjit::bc::helpers {

int BcPopPtr(asSVMRegisters* regs, const asDWORD* bc) {
    regs->stackPointer += AS_PTR_SIZE;
    regs->programPointer = NextBc(bc, 1);
    return kJitBcContinue;
}

int BcPshGPtr(asSVMRegisters* regs, const asDWORD* bc) {
    const auto* addr = reinterpret_cast<const void*>(asBC_PTRARG(bc));
    PushPtr(regs, LoadUnaligned<asPWORD>(addr));
    regs->programPointer = NextBc(bc, 1 + AS_PTR_SIZE);
    return kJitBcContinue;
}

int BcPshC4(asSVMRegisters* regs, const asDWORD* bc) {
    Push32(regs, asBC_DWORDARG(bc));
    regs->programPointer = NextBc(bc, 2);
    return kJitBcContinue;
}

int BcPshV4(asSVMRegisters* regs, const asDWORD* bc) {
    Push32(regs, LoadLocal<asDWORD>(regs, asBC_SWORDARG0(bc)));
    regs->programPointer = NextBc(bc, 1);
    return kJitBcContinue;
}

int BcPSF(asSVMRegisters* regs, const asDWORD* bc) {
    const auto addr = reinterpret_cast<asPWORD>(regs->stackFramePointer - asBC_SWORDARG0(bc));
    PushPtr(regs, addr);
    regs->programPointer = NextBc(bc, 1);
    return kJitBcContinue;
}

int BcSwapPtr(asSVMRegisters* regs, const asDWORD* bc) {
    const asPWORD first = LoadUnaligned<asPWORD>(regs->stackPointer);
    const asPWORD second = LoadUnaligned<asPWORD>(regs->stackPointer + AS_PTR_SIZE);
    StoreUnaligned<asPWORD>(regs->stackPointer, second);
    StoreUnaligned<asPWORD>(regs->stackPointer + AS_PTR_SIZE, first);
    regs->programPointer = NextBc(bc, 1);
    return kJitBcContinue;
}

int BcPshG4(asSVMRegisters* regs, const asDWORD* bc) {
    const auto* addr = reinterpret_cast<const void*>(asBC_PTRARG(bc));
    Push32(regs, LoadUnaligned<asDWORD>(addr));
    regs->programPointer = NextBc(bc, 1 + AS_PTR_SIZE);
    return kJitBcContinue;
}

int BcPshC8(asSVMRegisters* regs, const asDWORD* bc) {
    Push64(regs, asBC_QWORDARG(bc));
    regs->programPointer = NextBc(bc, 3);
    return kJitBcContinue;
}

int BcPshVPtr(asSVMRegisters* regs, const asDWORD* bc) {
    PushPtr(regs, LoadLocal<asPWORD>(regs, asBC_SWORDARG0(bc)));
    regs->programPointer = NextBc(bc, 1);
    return kJitBcContinue;
}

int BcRdsPtr(asSVMRegisters* regs, const asDWORD* bc) {
    const asPWORD ptr = LoadUnaligned<asPWORD>(regs->stackPointer);
    if (ptr == 0) [[unlikely]] {
        regs->programPointer = const_cast<asDWORD*>(bc);
        Ctx(regs)->SetInternalException(TXT_NULL_POINTER_ACCESS);
        return kJitBcExit;
    }
    StoreUnaligned<asPWORD>(regs->stackPointer, LoadUnaligned<asPWORD>(reinterpret_cast<const void*>(ptr)));
    regs->programPointer = NextBc(bc, 1);
    return kJitBcContinue;
}

int BcPopRPtr(asSVMRegisters* regs, const asDWORD* bc) {
    StoreValueRegPtr(regs, PopPtr(regs));
    regs->programPointer = NextBc(bc, 1);
    return kJitBcContinue;
}

int BcPshRPtr(asSVMRegisters* regs, const asDWORD* bc) {
    PushPtr(regs, LoadValueRegPtr(regs));
    regs->programPointer = NextBc(bc, 1);
    return kJitBcContinue;
}

int BcStr(asSVMRegisters* regs, const asDWORD* bc) {
    regs->programPointer = NextBc(bc, 1);
    return kJitBcContinue;
}

int BcAddSi(asSVMRegisters* regs, const asDWORD* bc) {
    const asPWORD ptr = LoadUnaligned<asPWORD>(regs->stackPointer);
    if (ptr == 0) [[unlikely]] {
        regs->programPointer = const_cast<asDWORD*>(bc);
        Ctx(regs)->SetInternalException(TXT_NULL_POINTER_ACCESS);
        return kJitBcExit;
    }
    const auto adjusted = static_cast<asPWORD>(static_cast<intptr_t>(ptr) + asBC_SWORDARG0(bc));
    StoreUnaligned<asPWORD>(regs->stackPointer, adjusted);
    regs->programPointer = NextBc(bc, 2);
    return kJitBcContinue;
}

int BcPga(asSVMRegisters* regs, const asDWORD* bc) {
    PushPtr(regs, asBC_PTRARG(bc));
    regs->programPointer = NextBc(bc, 1 + AS_PTR_SIZE);
    return kJitBcContinue;
}

int BcVar(asSVMRegisters* regs, const asDWORD* bc) {
    PushPtr(regs, static_cast<asPWORD>(static_cast<intptr_t>(asBC_SWORDARG0(bc))));
    regs->programPointer = NextBc(bc, 1);
    return kJitBcContinue;
}

int BcPshV8(asSVMRegisters* regs, const asDWORD* bc) {
    Push64(regs, LoadLocal<asQWORD>(regs, asBC_SWORDARG0(bc)));
    regs->programPointer = NextBc(bc, 1);
    return kJitBcContinue;
}

int BcPshNull(asSVMRegisters* regs, const asDWORD* bc) {
    PushPtr(regs, 0);
    regs->programPointer = NextBc(bc, 1);
    return kJitBcContinue;
}

int BcObjType(asSVMRegisters* regs, const asDWORD* bc) {
    PushPtr(regs, asBC_PTRARG(bc));
    regs->programPointer = NextBc(bc, 1 + AS_PTR_SIZE);
    return kJitBcContinue;
}

int BcTypeId(asSVMRegisters* regs, const asDWORD* bc) {
    Push32(regs, asBC_DWORDARG(bc));
    regs->programPointer = NextBc(bc, 2);
    return kJitBcContinue;
}

int BcFuncPtr(asSVMRegisters* regs, const asDWORD* bc) {
    PushPtr(regs, asBC_PTRARG(bc));
    regs->programPointer = NextBc(bc, 1 + AS_PTR_SIZE);
    return kJitBcContinue;
}

} // namespace asjit::bc::helpers
