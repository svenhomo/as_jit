#include "bytecode/helpers/all_helpers.h"
#include "bytecode/helpers/helper_context.h"

namespace asjit::bc::helpers {

namespace {

template <typename T>
inline int CompareThreeWay(T a, T b) noexcept {
    if (a == b) return 0;
    if (a < b)  return -1;
    return 1;
}

} // namespace

int BcTz(asSVMRegisters* regs, const asDWORD* bc) {
    const int val = static_cast<int>(LoadValueReg32(regs));
    StoreValueRegBool(regs, val == 0);
    regs->programPointer = NextBc(bc, 1);
    return kJitBcContinue;
}

int BcTnz(asSVMRegisters* regs, const asDWORD* bc) {
    const int val = static_cast<int>(LoadValueReg32(regs));
    StoreValueRegBool(regs, val != 0);
    regs->programPointer = NextBc(bc, 1);
    return kJitBcContinue;
}

int BcTs(asSVMRegisters* regs, const asDWORD* bc) {
    const int val = static_cast<int>(LoadValueReg32(regs));
    StoreValueRegBool(regs, val < 0);
    regs->programPointer = NextBc(bc, 1);
    return kJitBcContinue;
}

int BcTns(asSVMRegisters* regs, const asDWORD* bc) {
    const int val = static_cast<int>(LoadValueReg32(regs));
    StoreValueRegBool(regs, val >= 0);
    regs->programPointer = NextBc(bc, 1);
    return kJitBcContinue;
}

int BcTp(asSVMRegisters* regs, const asDWORD* bc) {
    const int val = static_cast<int>(LoadValueReg32(regs));
    StoreValueRegBool(regs, val > 0);
    regs->programPointer = NextBc(bc, 1);
    return kJitBcContinue;
}

int BcTnp(asSVMRegisters* regs, const asDWORD* bc) {
    const int val = static_cast<int>(LoadValueReg32(regs));
    StoreValueRegBool(regs, val <= 0);
    regs->programPointer = NextBc(bc, 1);
    return kJitBcContinue;
}

int BcCmpd(asSVMRegisters* regs, const asDWORD* bc) {
    const double a = LoadLocal<double>(regs, asBC_SWORDARG0(bc));
    const double b = LoadLocal<double>(regs, asBC_SWORDARG1(bc));
    StoreValueReg32(regs, static_cast<asDWORD>(CompareThreeWay(a, b)));
    regs->programPointer = NextBc(bc, 2);
    return kJitBcContinue;
}

int BcCmpu(asSVMRegisters* regs, const asDWORD* bc) {
    const asDWORD a = LoadLocal<asDWORD>(regs, asBC_SWORDARG0(bc));
    const asDWORD b = LoadLocal<asDWORD>(regs, asBC_SWORDARG1(bc));
    StoreValueReg32(regs, static_cast<asDWORD>(CompareThreeWay(a, b)));
    regs->programPointer = NextBc(bc, 2);
    return kJitBcContinue;
}

int BcCmpf(asSVMRegisters* regs, const asDWORD* bc) {
    const float a = LoadLocal<float>(regs, asBC_SWORDARG0(bc));
    const float b = LoadLocal<float>(regs, asBC_SWORDARG1(bc));
    StoreValueReg32(regs, static_cast<asDWORD>(CompareThreeWay(a, b)));
    regs->programPointer = NextBc(bc, 2);
    return kJitBcContinue;
}

int BcCmpi(asSVMRegisters* regs, const asDWORD* bc) {
    const int a = LoadLocal<int>(regs, asBC_SWORDARG0(bc));
    const int b = LoadLocal<int>(regs, asBC_SWORDARG1(bc));
    StoreValueReg32(regs, static_cast<asDWORD>(CompareThreeWay(a, b)));
    regs->programPointer = NextBc(bc, 2);
    return kJitBcContinue;
}

int BcCmpIi(asSVMRegisters* regs, const asDWORD* bc) {
    const int a = LoadLocal<int>(regs, asBC_SWORDARG0(bc));
    const int b = asBC_INTARG(bc);
    StoreValueReg32(regs, static_cast<asDWORD>(CompareThreeWay(a, b)));
    regs->programPointer = NextBc(bc, 2);
    return kJitBcContinue;
}

int BcCmpIf(asSVMRegisters* regs, const asDWORD* bc) {
    const float a = LoadLocal<float>(regs, asBC_SWORDARG0(bc));
    const float b = asBC_FLOATARG(bc);
    StoreValueReg32(regs, static_cast<asDWORD>(CompareThreeWay(a, b)));
    regs->programPointer = NextBc(bc, 2);
    return kJitBcContinue;
}

int BcCmpIu(asSVMRegisters* regs, const asDWORD* bc) {
    const asDWORD a = LoadLocal<asDWORD>(regs, asBC_SWORDARG0(bc));
    const asDWORD b = asBC_DWORDARG(bc);
    StoreValueReg32(regs, static_cast<asDWORD>(CompareThreeWay(a, b)));
    regs->programPointer = NextBc(bc, 2);
    return kJitBcContinue;
}

int BcCmpPtr(asSVMRegisters* regs, const asDWORD* bc) {
    const asPWORD a = LoadLocal<asPWORD>(regs, asBC_SWORDARG0(bc));
    const asPWORD b = LoadLocal<asPWORD>(regs, asBC_SWORDARG1(bc));
    StoreValueReg32(regs, static_cast<asDWORD>(CompareThreeWay(a, b)));
    regs->programPointer = NextBc(bc, 2);
    return kJitBcContinue;
}

int BcCmpi64(asSVMRegisters* regs, const asDWORD* bc) {
    const asINT64 a = LoadLocal<asINT64>(regs, asBC_SWORDARG0(bc));
    const asINT64 b = LoadLocal<asINT64>(regs, asBC_SWORDARG1(bc));
    StoreValueReg32(regs, static_cast<asDWORD>(CompareThreeWay(a, b)));
    regs->programPointer = NextBc(bc, 2);
    return kJitBcContinue;
}

int BcCmpu64(asSVMRegisters* regs, const asDWORD* bc) {
    const asQWORD a = LoadLocal<asQWORD>(regs, asBC_SWORDARG0(bc));
    const asQWORD b = LoadLocal<asQWORD>(regs, asBC_SWORDARG1(bc));
    StoreValueReg32(regs, static_cast<asDWORD>(CompareThreeWay(a, b)));
    regs->programPointer = NextBc(bc, 2);
    return kJitBcContinue;
}

int BcClrHi(asSVMRegisters* regs, const asDWORD* bc) {
#if AS_SIZEOF_BOOL == 1
    const asBYTE low = LoadUnaligned<asBYTE>(&regs->valueRegister);
    StoreValueReg32(regs, static_cast<asDWORD>(low));
#endif
    regs->programPointer = NextBc(bc, 1);
    return kJitBcContinue;
}

} // namespace asjit::bc::helpers
