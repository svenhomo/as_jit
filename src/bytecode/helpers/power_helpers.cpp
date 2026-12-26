#include "bytecode/helpers/all_helpers.h"
#include "bytecode/helpers/helper_context.h"

#include <as_texts.h>

#include <cmath>

namespace asjit::bc::helpers {

int BcPowi(asSVMRegisters* regs, const asDWORD* bc) {
    bool overflow = false;
    const int32_t res = as_powi(
        LoadLocal<int32_t>(regs, asBC_SWORDARG1(bc)),
        LoadLocal<int32_t>(regs, asBC_SWORDARG2(bc)),
        overflow);
    StoreLocal<int32_t>(regs, asBC_SWORDARG0(bc), res);
    if (overflow) [[unlikely]] {
        regs->programPointer = const_cast<asDWORD*>(bc);
        Ctx(regs)->SetInternalException(TXT_POW_OVERFLOW);
        return kJitBcExit;
    }
    regs->programPointer = NextBc(bc, 2);
    return kJitBcContinue;
}

int BcPowu(asSVMRegisters* regs, const asDWORD* bc) {
    bool overflow = false;
    const asDWORD res = as_powu(
        LoadLocal<asDWORD>(regs, asBC_SWORDARG1(bc)),
        LoadLocal<asDWORD>(regs, asBC_SWORDARG2(bc)),
        overflow);
    StoreLocal<asDWORD>(regs, asBC_SWORDARG0(bc), res);
    if (overflow) [[unlikely]] {
        regs->programPointer = const_cast<asDWORD*>(bc);
        Ctx(regs)->SetInternalException(TXT_POW_OVERFLOW);
        return kJitBcExit;
    }
    regs->programPointer = NextBc(bc, 2);
    return kJitBcContinue;
}

int BcPowf(asSVMRegisters* regs, const asDWORD* bc) {
    const float res = std::pow(
        LoadLocal<float>(regs, asBC_SWORDARG1(bc)),
        LoadLocal<float>(regs, asBC_SWORDARG2(bc)));
    StoreLocal<float>(regs, asBC_SWORDARG0(bc), res);
    if (res == static_cast<float>(HUGE_VAL)) [[unlikely]] {
        regs->programPointer = const_cast<asDWORD*>(bc);
        Ctx(regs)->SetInternalException(TXT_POW_OVERFLOW);
        return kJitBcExit;
    }
    regs->programPointer = NextBc(bc, 2);
    return kJitBcContinue;
}

int BcPowd(asSVMRegisters* regs, const asDWORD* bc) {
    const double res = std::pow(
        LoadLocal<double>(regs, asBC_SWORDARG1(bc)),
        LoadLocal<double>(regs, asBC_SWORDARG2(bc)));
    StoreLocal<double>(regs, asBC_SWORDARG0(bc), res);
    if (res == HUGE_VAL) [[unlikely]] {
        regs->programPointer = const_cast<asDWORD*>(bc);
        Ctx(regs)->SetInternalException(TXT_POW_OVERFLOW);
        return kJitBcExit;
    }
    regs->programPointer = NextBc(bc, 2);
    return kJitBcContinue;
}

int BcPowdi(asSVMRegisters* regs, const asDWORD* bc) {
    const double res = std::pow(
        LoadLocal<double>(regs, asBC_SWORDARG1(bc)),
        LoadLocal<int32_t>(regs, asBC_SWORDARG2(bc)));
    StoreLocal<double>(regs, asBC_SWORDARG0(bc), res);
    if (res == HUGE_VAL) [[unlikely]] {
        regs->programPointer = const_cast<asDWORD*>(bc);
        Ctx(regs)->SetInternalException(TXT_POW_OVERFLOW);
        return kJitBcExit;
    }
    regs->programPointer = NextBc(bc, 2);
    return kJitBcContinue;
}

int BcPowi64(asSVMRegisters* regs, const asDWORD* bc) {
    bool overflow = false;
    const asINT64 res = as_powi64(
        LoadLocal<asINT64>(regs, asBC_SWORDARG1(bc)),
        LoadLocal<asINT64>(regs, asBC_SWORDARG2(bc)),
        overflow);
    StoreLocal<asINT64>(regs, asBC_SWORDARG0(bc), res);
    if (overflow) [[unlikely]] {
        regs->programPointer = const_cast<asDWORD*>(bc);
        Ctx(regs)->SetInternalException(TXT_POW_OVERFLOW);
        return kJitBcExit;
    }
    regs->programPointer = NextBc(bc, 2);
    return kJitBcContinue;
}

int BcPowu64(asSVMRegisters* regs, const asDWORD* bc) {
    bool overflow = false;
    const asQWORD res = as_powu64(
        LoadLocal<asQWORD>(regs, asBC_SWORDARG1(bc)),
        LoadLocal<asQWORD>(regs, asBC_SWORDARG2(bc)),
        overflow);
    StoreLocal<asQWORD>(regs, asBC_SWORDARG0(bc), res);
    if (overflow) [[unlikely]] {
        regs->programPointer = const_cast<asDWORD*>(bc);
        Ctx(regs)->SetInternalException(TXT_POW_OVERFLOW);
        return kJitBcExit;
    }
    regs->programPointer = NextBc(bc, 2);
    return kJitBcContinue;
}

} // namespace asjit::bc::helpers
