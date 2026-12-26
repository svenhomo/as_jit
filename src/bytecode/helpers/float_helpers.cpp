#include "bytecode/helpers/all_helpers.h"
#include "bytecode/helpers/helper_context.h"

#include <as_texts.h>

#include <cmath>

namespace asjit::bc::helpers {

int BcNegf(asSVMRegisters* regs, const asDWORD* bc) {
    const int off = asBC_SWORDARG0(bc);
    StoreLocal<float>(regs, off, -LoadLocal<float>(regs, off));
    regs->programPointer = NextBc(bc, 1);
    return kJitBcContinue;
}

int BcNegd(asSVMRegisters* regs, const asDWORD* bc) {
    const int off = asBC_SWORDARG0(bc);
    StoreLocal<double>(regs, off, -LoadLocal<double>(regs, off));
    regs->programPointer = NextBc(bc, 1);
    return kJitBcContinue;
}

int BcIncf(asSVMRegisters* regs, const asDWORD* bc) {
    auto* ptr = reinterpret_cast<void*>(LoadValueRegPtr(regs));
    StoreUnaligned<float>(ptr, LoadUnaligned<float>(ptr) + 1.0f);
    regs->programPointer = NextBc(bc, 1);
    return kJitBcContinue;
}

int BcDecf(asSVMRegisters* regs, const asDWORD* bc) {
    auto* ptr = reinterpret_cast<void*>(LoadValueRegPtr(regs));
    StoreUnaligned<float>(ptr, LoadUnaligned<float>(ptr) - 1.0f);
    regs->programPointer = NextBc(bc, 1);
    return kJitBcContinue;
}

int BcIncd(asSVMRegisters* regs, const asDWORD* bc) {
    auto* ptr = reinterpret_cast<void*>(LoadValueRegPtr(regs));
    StoreUnaligned<double>(ptr, LoadUnaligned<double>(ptr) + 1.0);
    regs->programPointer = NextBc(bc, 1);
    return kJitBcContinue;
}

int BcDecd(asSVMRegisters* regs, const asDWORD* bc) {
    auto* ptr = reinterpret_cast<void*>(LoadValueRegPtr(regs));
    StoreUnaligned<double>(ptr, LoadUnaligned<double>(ptr) - 1.0);
    regs->programPointer = NextBc(bc, 1);
    return kJitBcContinue;
}

int BcItof(asSVMRegisters* regs, const asDWORD* bc) {
    const int off = asBC_SWORDARG0(bc);
    StoreLocal<float>(regs, off, static_cast<float>(LoadLocal<int32_t>(regs, off)));
    regs->programPointer = NextBc(bc, 1);
    return kJitBcContinue;
}

int BcFtoi(asSVMRegisters* regs, const asDWORD* bc) {
    const int off = asBC_SWORDARG0(bc);
    StoreLocal<int32_t>(regs, off, static_cast<int32_t>(LoadLocal<float>(regs, off)));
    regs->programPointer = NextBc(bc, 1);
    return kJitBcContinue;
}

int BcUtof(asSVMRegisters* regs, const asDWORD* bc) {
    const int off = asBC_SWORDARG0(bc);
    StoreLocal<float>(regs, off, static_cast<float>(LoadLocal<uint32_t>(regs, off)));
    regs->programPointer = NextBc(bc, 1);
    return kJitBcContinue;
}

int BcFtoU(asSVMRegisters* regs, const asDWORD* bc) {
    const int off = asBC_SWORDARG0(bc);
    const float f = LoadLocal<float>(regs, off);
    const uint32_t out = (f < 0.0f) ? static_cast<uint32_t>(static_cast<int32_t>(f)) : static_cast<uint32_t>(f);
    StoreLocal<uint32_t>(regs, off, out);
    regs->programPointer = NextBc(bc, 1);
    return kJitBcContinue;
}

int BcDtoi(asSVMRegisters* regs, const asDWORD* bc) {
    const double d = LoadLocal<double>(regs, asBC_SWORDARG1(bc));
    StoreLocal<int32_t>(regs, asBC_SWORDARG0(bc), static_cast<int32_t>(d));
    regs->programPointer = NextBc(bc, 2);
    return kJitBcContinue;
}

int BcDtoU(asSVMRegisters* regs, const asDWORD* bc) {
    const double d = LoadLocal<double>(regs, asBC_SWORDARG1(bc));
    const uint32_t out = (d < 0.0) ? static_cast<uint32_t>(static_cast<int32_t>(d)) : static_cast<uint32_t>(d);
    StoreLocal<uint32_t>(regs, asBC_SWORDARG0(bc), out);
    regs->programPointer = NextBc(bc, 2);
    return kJitBcContinue;
}

int BcDtof(asSVMRegisters* regs, const asDWORD* bc) {
    const double d = LoadLocal<double>(regs, asBC_SWORDARG1(bc));
    StoreLocal<float>(regs, asBC_SWORDARG0(bc), static_cast<float>(d));
    regs->programPointer = NextBc(bc, 2);
    return kJitBcContinue;
}

int BcItod(asSVMRegisters* regs, const asDWORD* bc) {
    const int32_t v = LoadLocal<int32_t>(regs, asBC_SWORDARG1(bc));
    StoreLocal<double>(regs, asBC_SWORDARG0(bc), static_cast<double>(v));
    regs->programPointer = NextBc(bc, 2);
    return kJitBcContinue;
}

int BcUtod(asSVMRegisters* regs, const asDWORD* bc) {
    const uint32_t v = LoadLocal<uint32_t>(regs, asBC_SWORDARG1(bc));
    StoreLocal<double>(regs, asBC_SWORDARG0(bc), static_cast<double>(v));
    regs->programPointer = NextBc(bc, 2);
    return kJitBcContinue;
}

int BcFtod(asSVMRegisters* regs, const asDWORD* bc) {
    const float v = LoadLocal<float>(regs, asBC_SWORDARG1(bc));
    StoreLocal<double>(regs, asBC_SWORDARG0(bc), static_cast<double>(v));
    regs->programPointer = NextBc(bc, 2);
    return kJitBcContinue;
}

int BcFtoi64(asSVMRegisters* regs, const asDWORD* bc) {
    const float f = LoadLocal<float>(regs, asBC_SWORDARG1(bc));
    StoreLocal<int64_t>(regs, asBC_SWORDARG0(bc), static_cast<int64_t>(f));
    regs->programPointer = NextBc(bc, 2);
    return kJitBcContinue;
}

int BcDtoi64(asSVMRegisters* regs, const asDWORD* bc) {
    const int off = asBC_SWORDARG0(bc);
    const double d = LoadLocal<double>(regs, off);
    StoreLocal<int64_t>(regs, off, static_cast<int64_t>(d));
    regs->programPointer = NextBc(bc, 1);
    return kJitBcContinue;
}

int BcFtoU64(asSVMRegisters* regs, const asDWORD* bc) {
    const float f = LoadLocal<float>(regs, asBC_SWORDARG1(bc));
    const uint64_t out = (f < 0.0f) ? static_cast<uint64_t>(static_cast<int64_t>(f)) : static_cast<uint64_t>(f);
    StoreLocal<uint64_t>(regs, asBC_SWORDARG0(bc), out);
    regs->programPointer = NextBc(bc, 2);
    return kJitBcContinue;
}

int BcDtoU64(asSVMRegisters* regs, const asDWORD* bc) {
    const int off = asBC_SWORDARG0(bc);
    const double d = LoadLocal<double>(regs, off);
    const uint64_t out = (d < 0.0) ? static_cast<uint64_t>(static_cast<int64_t>(d)) : static_cast<uint64_t>(d);
    StoreLocal<uint64_t>(regs, off, out);
    regs->programPointer = NextBc(bc, 1);
    return kJitBcContinue;
}

int BcI64tof(asSVMRegisters* regs, const asDWORD* bc) {
    const int64_t v = LoadLocal<int64_t>(regs, asBC_SWORDARG1(bc));
    StoreLocal<float>(regs, asBC_SWORDARG0(bc), static_cast<float>(v));
    regs->programPointer = NextBc(bc, 2);
    return kJitBcContinue;
}

int BcU64tof(asSVMRegisters* regs, const asDWORD* bc) {
    const uint64_t v = LoadLocal<uint64_t>(regs, asBC_SWORDARG1(bc));
    StoreLocal<float>(regs, asBC_SWORDARG0(bc), static_cast<float>(v));
    regs->programPointer = NextBc(bc, 2);
    return kJitBcContinue;
}

int BcI64tod(asSVMRegisters* regs, const asDWORD* bc) {
    const int off = asBC_SWORDARG0(bc);
    const int64_t v = LoadLocal<int64_t>(regs, off);
    StoreLocal<double>(regs, off, static_cast<double>(v));
    regs->programPointer = NextBc(bc, 1);
    return kJitBcContinue;
}

int BcU64tod(asSVMRegisters* regs, const asDWORD* bc) {
    const int off = asBC_SWORDARG0(bc);
    const uint64_t v = LoadLocal<uint64_t>(regs, off);
    StoreLocal<double>(regs, off, static_cast<double>(v));
    regs->programPointer = NextBc(bc, 1);
    return kJitBcContinue;
}

int BcAddf(asSVMRegisters* regs, const asDWORD* bc) {
    const float a = LoadLocal<float>(regs, asBC_SWORDARG1(bc));
    const float b = LoadLocal<float>(regs, asBC_SWORDARG2(bc));
    StoreLocal<float>(regs, asBC_SWORDARG0(bc), a + b);
    regs->programPointer = NextBc(bc, 2);
    return kJitBcContinue;
}

int BcSubf(asSVMRegisters* regs, const asDWORD* bc) {
    const float a = LoadLocal<float>(regs, asBC_SWORDARG1(bc));
    const float b = LoadLocal<float>(regs, asBC_SWORDARG2(bc));
    StoreLocal<float>(regs, asBC_SWORDARG0(bc), a - b);
    regs->programPointer = NextBc(bc, 2);
    return kJitBcContinue;
}

int BcMulf(asSVMRegisters* regs, const asDWORD* bc) {
    const float a = LoadLocal<float>(regs, asBC_SWORDARG1(bc));
    const float b = LoadLocal<float>(regs, asBC_SWORDARG2(bc));
    StoreLocal<float>(regs, asBC_SWORDARG0(bc), a * b);
    regs->programPointer = NextBc(bc, 2);
    return kJitBcContinue;
}

int BcDivf(asSVMRegisters* regs, const asDWORD* bc) {
    const float a = LoadLocal<float>(regs, asBC_SWORDARG1(bc));
    const float b = LoadLocal<float>(regs, asBC_SWORDARG2(bc));
    if (b == 0.0f) [[unlikely]] {
        regs->programPointer = const_cast<asDWORD*>(bc);
        Ctx(regs)->SetInternalException(TXT_DIVIDE_BY_ZERO);
        return kJitBcExit;
    }
    StoreLocal<float>(regs, asBC_SWORDARG0(bc), a / b);
    regs->programPointer = NextBc(bc, 2);
    return kJitBcContinue;
}

int BcModf(asSVMRegisters* regs, const asDWORD* bc) {
    const float a = LoadLocal<float>(regs, asBC_SWORDARG1(bc));
    const float b = LoadLocal<float>(regs, asBC_SWORDARG2(bc));
    if (b == 0.0f) [[unlikely]] {
        regs->programPointer = const_cast<asDWORD*>(bc);
        Ctx(regs)->SetInternalException(TXT_DIVIDE_BY_ZERO);
        return kJitBcExit;
    }
    StoreLocal<float>(regs, asBC_SWORDARG0(bc), std::fmod(a, b));
    regs->programPointer = NextBc(bc, 2);
    return kJitBcContinue;
}

int BcAddd(asSVMRegisters* regs, const asDWORD* bc) {
    const double a = LoadLocal<double>(regs, asBC_SWORDARG1(bc));
    const double b = LoadLocal<double>(regs, asBC_SWORDARG2(bc));
    StoreLocal<double>(regs, asBC_SWORDARG0(bc), a + b);
    regs->programPointer = NextBc(bc, 2);
    return kJitBcContinue;
}

int BcSubd(asSVMRegisters* regs, const asDWORD* bc) {
    const double a = LoadLocal<double>(regs, asBC_SWORDARG1(bc));
    const double b = LoadLocal<double>(regs, asBC_SWORDARG2(bc));
    StoreLocal<double>(regs, asBC_SWORDARG0(bc), a - b);
    regs->programPointer = NextBc(bc, 2);
    return kJitBcContinue;
}

int BcMuld(asSVMRegisters* regs, const asDWORD* bc) {
    const double a = LoadLocal<double>(regs, asBC_SWORDARG1(bc));
    const double b = LoadLocal<double>(regs, asBC_SWORDARG2(bc));
    StoreLocal<double>(regs, asBC_SWORDARG0(bc), a * b);
    regs->programPointer = NextBc(bc, 2);
    return kJitBcContinue;
}

int BcDivd(asSVMRegisters* regs, const asDWORD* bc) {
    const double a = LoadLocal<double>(regs, asBC_SWORDARG1(bc));
    const double b = LoadLocal<double>(regs, asBC_SWORDARG2(bc));
    if (b == 0.0) [[unlikely]] {
        regs->programPointer = const_cast<asDWORD*>(bc);
        Ctx(regs)->SetInternalException(TXT_DIVIDE_BY_ZERO);
        return kJitBcExit;
    }
    StoreLocal<double>(regs, asBC_SWORDARG0(bc), a / b);
    regs->programPointer = NextBc(bc, 2);
    return kJitBcContinue;
}

int BcModd(asSVMRegisters* regs, const asDWORD* bc) {
    const double a = LoadLocal<double>(regs, asBC_SWORDARG1(bc));
    const double b = LoadLocal<double>(regs, asBC_SWORDARG2(bc));
    if (b == 0.0) [[unlikely]] {
        regs->programPointer = const_cast<asDWORD*>(bc);
        Ctx(regs)->SetInternalException(TXT_DIVIDE_BY_ZERO);
        return kJitBcExit;
    }
    StoreLocal<double>(regs, asBC_SWORDARG0(bc), std::fmod(a, b));
    regs->programPointer = NextBc(bc, 2);
    return kJitBcContinue;
}

int BcAddIf(asSVMRegisters* regs, const asDWORD* bc) {
    const float a = LoadLocal<float>(regs, asBC_SWORDARG1(bc));
    const float imm = asBC_FLOATARG(bc + 1);
    StoreLocal<float>(regs, asBC_SWORDARG0(bc), a + imm);
    regs->programPointer = NextBc(bc, 3);
    return kJitBcContinue;
}

int BcSubIf(asSVMRegisters* regs, const asDWORD* bc) {
    const float a = LoadLocal<float>(regs, asBC_SWORDARG1(bc));
    const float imm = asBC_FLOATARG(bc + 1);
    StoreLocal<float>(regs, asBC_SWORDARG0(bc), a - imm);
    regs->programPointer = NextBc(bc, 3);
    return kJitBcContinue;
}

int BcMulIf(asSVMRegisters* regs, const asDWORD* bc) {
    const float a = LoadLocal<float>(regs, asBC_SWORDARG1(bc));
    const float imm = asBC_FLOATARG(bc + 1);
    StoreLocal<float>(regs, asBC_SWORDARG0(bc), a * imm);
    regs->programPointer = NextBc(bc, 3);
    return kJitBcContinue;
}

} // namespace asjit::bc::helpers
