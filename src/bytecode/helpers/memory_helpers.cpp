#include "bytecode/helpers/all_helpers.h"
#include "bytecode/helpers/helper_context.h"

#include <as_texts.h>

#include <cstring>

namespace asjit::bc::helpers {

int BcLdGRdR4(asSVMRegisters* regs, const asDWORD* bc) {
    const asPWORD ptr = asBC_PTRARG(bc);
    StoreValueRegPtr(regs, ptr);
    StoreLocal<asDWORD>(regs, asBC_SWORDARG0(bc), LoadUnaligned<asDWORD>(reinterpret_cast<const void*>(ptr)));
    regs->programPointer = NextBc(bc, 1 + AS_PTR_SIZE);
    return kJitBcContinue;
}

int BcCopy(asSVMRegisters* regs, const asDWORD* bc) {
    auto* dst = reinterpret_cast<void*>(PopPtr(regs));
    const auto* src = reinterpret_cast<const void*>(LoadUnaligned<asPWORD>(regs->stackPointer));
    if (!dst || !src) [[unlikely]] {
        regs->programPointer = const_cast<asDWORD*>(bc);
        Ctx(regs)->SetInternalException(TXT_NULL_POINTER_ACCESS);
        return kJitBcExit;
    }
    std::memcpy(dst, src, static_cast<size_t>(asBC_WORDARG0(bc)) * 4u);
    StoreUnaligned<asPWORD>(regs->stackPointer, reinterpret_cast<asPWORD>(dst));
    regs->programPointer = NextBc(bc, 2);
    return kJitBcContinue;
}

int BcSetV1(asSVMRegisters* regs, const asDWORD* bc) {
    StoreLocal<asDWORD>(regs, asBC_SWORDARG0(bc), asBC_DWORDARG(bc));
    regs->programPointer = NextBc(bc, 2);
    return kJitBcContinue;
}

int BcSetV2(asSVMRegisters* regs, const asDWORD* bc) {
    StoreLocal<asDWORD>(regs, asBC_SWORDARG0(bc), asBC_DWORDARG(bc));
    regs->programPointer = NextBc(bc, 2);
    return kJitBcContinue;
}

int BcSetV4(asSVMRegisters* regs, const asDWORD* bc) {
    StoreLocal<asDWORD>(regs, asBC_SWORDARG0(bc), asBC_DWORDARG(bc));
    regs->programPointer = NextBc(bc, 2);
    return kJitBcContinue;
}

int BcSetV8(asSVMRegisters* regs, const asDWORD* bc) {
    StoreLocal<asQWORD>(regs, asBC_SWORDARG0(bc), asBC_QWORDARG(bc));
    regs->programPointer = NextBc(bc, 3);
    return kJitBcContinue;
}

int BcSetG4(asSVMRegisters* regs, const asDWORD* bc) {
    auto* addr = reinterpret_cast<void*>(asBC_PTRARG(bc));
    StoreUnaligned<asDWORD>(addr, asBC_DWORDARG(bc + AS_PTR_SIZE));
    regs->programPointer = NextBc(bc, 2 + AS_PTR_SIZE);
    return kJitBcContinue;
}

int BcCpyVtoV4(asSVMRegisters* regs, const asDWORD* bc) {
    StoreLocal<asDWORD>(regs, asBC_SWORDARG0(bc), LoadLocal<asDWORD>(regs, asBC_SWORDARG1(bc)));
    regs->programPointer = NextBc(bc, 2);
    return kJitBcContinue;
}

int BcCpyVtoV8(asSVMRegisters* regs, const asDWORD* bc) {
    StoreLocal<asQWORD>(regs, asBC_SWORDARG0(bc), LoadLocal<asQWORD>(regs, asBC_SWORDARG1(bc)));
    regs->programPointer = NextBc(bc, 2);
    return kJitBcContinue;
}

int BcCpyVtoR4(asSVMRegisters* regs, const asDWORD* bc) {
    StoreValueReg32(regs, LoadLocal<asDWORD>(regs, asBC_SWORDARG0(bc)));
    regs->programPointer = NextBc(bc, 1);
    return kJitBcContinue;
}

int BcCpyVtoR8(asSVMRegisters* regs, const asDWORD* bc) {
    regs->valueRegister = LoadLocal<asQWORD>(regs, asBC_SWORDARG0(bc));
    regs->programPointer = NextBc(bc, 1);
    return kJitBcContinue;
}

int BcCpyVtoG4(asSVMRegisters* regs, const asDWORD* bc) {
    auto* addr = reinterpret_cast<void*>(asBC_PTRARG(bc));
    StoreUnaligned<asDWORD>(addr, LoadLocal<asDWORD>(regs, asBC_SWORDARG0(bc)));
    regs->programPointer = NextBc(bc, 1 + AS_PTR_SIZE);
    return kJitBcContinue;
}

int BcCpyRtoV4(asSVMRegisters* regs, const asDWORD* bc) {
    StoreLocal<asDWORD>(regs, asBC_SWORDARG0(bc), LoadValueReg32(regs));
    regs->programPointer = NextBc(bc, 1);
    return kJitBcContinue;
}

int BcCpyRtoV8(asSVMRegisters* regs, const asDWORD* bc) {
    StoreLocal<asQWORD>(regs, asBC_SWORDARG0(bc), regs->valueRegister);
    regs->programPointer = NextBc(bc, 1);
    return kJitBcContinue;
}

int BcCpyGtoV4(asSVMRegisters* regs, const asDWORD* bc) {
    const auto* addr = reinterpret_cast<const void*>(asBC_PTRARG(bc));
    StoreLocal<asDWORD>(regs, asBC_SWORDARG0(bc), LoadUnaligned<asDWORD>(addr));
    regs->programPointer = NextBc(bc, 1 + AS_PTR_SIZE);
    return kJitBcContinue;
}

int BcWrtV1(asSVMRegisters* regs, const asDWORD* bc) {
    auto* dst = reinterpret_cast<void*>(LoadValueRegPtr(regs));
    StoreUnaligned<asBYTE>(dst, LoadLocal<asBYTE>(regs, asBC_SWORDARG0(bc)));
    regs->programPointer = NextBc(bc, 1);
    return kJitBcContinue;
}

int BcWrtV2(asSVMRegisters* regs, const asDWORD* bc) {
    auto* dst = reinterpret_cast<void*>(LoadValueRegPtr(regs));
    StoreUnaligned<asWORD>(dst, LoadLocal<asWORD>(regs, asBC_SWORDARG0(bc)));
    regs->programPointer = NextBc(bc, 1);
    return kJitBcContinue;
}

int BcWrtV4(asSVMRegisters* regs, const asDWORD* bc) {
    auto* dst = reinterpret_cast<void*>(LoadValueRegPtr(regs));
    StoreUnaligned<asDWORD>(dst, LoadLocal<asDWORD>(regs, asBC_SWORDARG0(bc)));
    regs->programPointer = NextBc(bc, 1);
    return kJitBcContinue;
}

int BcWrtV8(asSVMRegisters* regs, const asDWORD* bc) {
    auto* dst = reinterpret_cast<void*>(LoadValueRegPtr(regs));
    StoreUnaligned<asQWORD>(dst, LoadLocal<asQWORD>(regs, asBC_SWORDARG0(bc)));
    regs->programPointer = NextBc(bc, 1);
    return kJitBcContinue;
}

int BcRdr1(asSVMRegisters* regs, const asDWORD* bc) {
    const auto* src = reinterpret_cast<const void*>(LoadValueRegPtr(regs));
    const asDWORD val = LoadUnaligned<asBYTE>(src);
    StoreLocal<asDWORD>(regs, asBC_SWORDARG0(bc), val);
    regs->programPointer = NextBc(bc, 1);
    return kJitBcContinue;
}

int BcRdr2(asSVMRegisters* regs, const asDWORD* bc) {
    const auto* src = reinterpret_cast<const void*>(LoadValueRegPtr(regs));
    const asDWORD val = LoadUnaligned<asWORD>(src);
    StoreLocal<asDWORD>(regs, asBC_SWORDARG0(bc), val);
    regs->programPointer = NextBc(bc, 1);
    return kJitBcContinue;
}

int BcRdr4(asSVMRegisters* regs, const asDWORD* bc) {
    const auto* src = reinterpret_cast<const void*>(LoadValueRegPtr(regs));
    StoreLocal<asDWORD>(regs, asBC_SWORDARG0(bc), LoadUnaligned<asDWORD>(src));
    regs->programPointer = NextBc(bc, 1);
    return kJitBcContinue;
}

int BcRdr8(asSVMRegisters* regs, const asDWORD* bc) {
    const auto* src = reinterpret_cast<const void*>(LoadValueRegPtr(regs));
    StoreLocal<asQWORD>(regs, asBC_SWORDARG0(bc), LoadUnaligned<asQWORD>(src));
    regs->programPointer = NextBc(bc, 1);
    return kJitBcContinue;
}

int BcLdg(asSVMRegisters* regs, const asDWORD* bc) {
    StoreValueRegPtr(regs, asBC_PTRARG(bc));
    regs->programPointer = NextBc(bc, 1 + AS_PTR_SIZE);
    return kJitBcContinue;
}

int BcLdv(asSVMRegisters* regs, const asDWORD* bc) {
    StoreValueRegPtr(regs, reinterpret_cast<asPWORD>(regs->stackFramePointer - asBC_SWORDARG0(bc)));
    regs->programPointer = NextBc(bc, 1);
    return kJitBcContinue;
}

int BcClrVPtr(asSVMRegisters* regs, const asDWORD* bc) {
    StoreLocal<asPWORD>(regs, asBC_SWORDARG0(bc), 0);
    regs->programPointer = NextBc(bc, 1);
    return kJitBcContinue;
}

int BcLoadThisR(asSVMRegisters* regs, const asDWORD* bc) {
    const asPWORD base = LoadUnaligned<asPWORD>(regs->stackFramePointer);
    if (base == 0) [[unlikely]] {
        regs->programPointer = const_cast<asDWORD*>(bc);
        Ctx(regs)->SetInternalException(TXT_NULL_POINTER_ACCESS);
        return kJitBcExit;
    }
    StoreValueRegPtr(regs, static_cast<asPWORD>(static_cast<intptr_t>(base) + asBC_SWORDARG0(bc)));
    regs->programPointer = NextBc(bc, 2);
    return kJitBcContinue;
}

int BcLoadRObjR(asSVMRegisters* regs, const asDWORD* bc) {
    const asPWORD base = LoadLocal<asPWORD>(regs, asBC_SWORDARG0(bc));
    if (base == 0) [[unlikely]] {
        regs->programPointer = const_cast<asDWORD*>(bc);
        Ctx(regs)->SetInternalException(TXT_NULL_POINTER_ACCESS);
        return kJitBcExit;
    }
    StoreValueRegPtr(regs, static_cast<asPWORD>(static_cast<intptr_t>(base) + asBC_SWORDARG1(bc)));
    regs->programPointer = NextBc(bc, 3);
    return kJitBcContinue;
}

int BcLoadVObjR(asSVMRegisters* regs, const asDWORD* bc) {
    const auto base = reinterpret_cast<intptr_t>(regs->stackFramePointer - asBC_SWORDARG0(bc));
    StoreValueRegPtr(regs, static_cast<asPWORD>(base + asBC_SWORDARG1(bc)));
    regs->programPointer = NextBc(bc, 3);
    return kJitBcContinue;
}

} // namespace asjit::bc::helpers
