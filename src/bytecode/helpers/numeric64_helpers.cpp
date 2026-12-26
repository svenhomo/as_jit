#include "bytecode/helpers/all_helpers.h"
#include "bytecode/helpers/helper_context.h"

#include <as_texts.h>

#include <limits>

namespace asjit::bc::helpers {

int BcI64toi(asSVMRegisters* regs, const asDWORD* bc) {
    const auto v = LoadLocal<int64_t>(regs, asBC_SWORDARG1(bc));
    StoreLocal<int32_t>(regs, asBC_SWORDARG0(bc), static_cast<int32_t>(v));
    regs->programPointer = NextBc(bc, 2);
    return kJitBcContinue;
}

int BcUtoi64(asSVMRegisters* regs, const asDWORD* bc) {
    const auto v = LoadLocal<uint32_t>(regs, asBC_SWORDARG1(bc));
    StoreLocal<int64_t>(regs, asBC_SWORDARG0(bc), static_cast<int64_t>(v));
    regs->programPointer = NextBc(bc, 2);
    return kJitBcContinue;
}

int BcItoi64(asSVMRegisters* regs, const asDWORD* bc) {
    const auto v = LoadLocal<int32_t>(regs, asBC_SWORDARG1(bc));
    StoreLocal<int64_t>(regs, asBC_SWORDARG0(bc), static_cast<int64_t>(v));
    regs->programPointer = NextBc(bc, 2);
    return kJitBcContinue;
}

int BcNegi64(asSVMRegisters* regs, const asDWORD* bc) {
    const int off = asBC_SWORDARG0(bc);
    const auto v = LoadLocal<uint64_t>(regs, off);
    StoreLocal<uint64_t>(regs, off, 0ULL - v);
    regs->programPointer = NextBc(bc, 1);
    return kJitBcContinue;
}

int BcInci64(asSVMRegisters* regs, const asDWORD* bc) {
    auto* ptr = reinterpret_cast<void*>(LoadValueRegPtr(regs));
    StoreUnaligned<uint64_t>(ptr, LoadUnaligned<uint64_t>(ptr) + 1ULL);
    regs->programPointer = NextBc(bc, 1);
    return kJitBcContinue;
}

int BcDeci64(asSVMRegisters* regs, const asDWORD* bc) {
    auto* ptr = reinterpret_cast<void*>(LoadValueRegPtr(regs));
    StoreUnaligned<uint64_t>(ptr, LoadUnaligned<uint64_t>(ptr) - 1ULL);
    regs->programPointer = NextBc(bc, 1);
    return kJitBcContinue;
}

int BcBnot64(asSVMRegisters* regs, const asDWORD* bc) {
    const int off = asBC_SWORDARG0(bc);
    StoreLocal<uint64_t>(regs, off, ~LoadLocal<uint64_t>(regs, off));
    regs->programPointer = NextBc(bc, 1);
    return kJitBcContinue;
}

int BcAddi64(asSVMRegisters* regs, const asDWORD* bc) {
    const auto a = LoadLocal<uint64_t>(regs, asBC_SWORDARG1(bc));
    const auto b = LoadLocal<uint64_t>(regs, asBC_SWORDARG2(bc));
    StoreLocal<uint64_t>(regs, asBC_SWORDARG0(bc), a + b);
    regs->programPointer = NextBc(bc, 2);
    return kJitBcContinue;
}

int BcSubi64(asSVMRegisters* regs, const asDWORD* bc) {
    const auto a = LoadLocal<uint64_t>(regs, asBC_SWORDARG1(bc));
    const auto b = LoadLocal<uint64_t>(regs, asBC_SWORDARG2(bc));
    StoreLocal<uint64_t>(regs, asBC_SWORDARG0(bc), a - b);
    regs->programPointer = NextBc(bc, 2);
    return kJitBcContinue;
}

int BcMuli64(asSVMRegisters* regs, const asDWORD* bc) {
    const auto a = LoadLocal<uint64_t>(regs, asBC_SWORDARG1(bc));
    const auto b = LoadLocal<uint64_t>(regs, asBC_SWORDARG2(bc));
    StoreLocal<uint64_t>(regs, asBC_SWORDARG0(bc), a * b);
    regs->programPointer = NextBc(bc, 2);
    return kJitBcContinue;
}

int BcDivi64(asSVMRegisters* regs, const asDWORD* bc) {
    const auto a = LoadLocal<int64_t>(regs, asBC_SWORDARG1(bc));
    const auto b = LoadLocal<int64_t>(regs, asBC_SWORDARG2(bc));
    if (b == 0) [[unlikely]] {
        regs->programPointer = const_cast<asDWORD*>(bc);
        Ctx(regs)->SetInternalException(TXT_DIVIDE_BY_ZERO);
        return kJitBcExit;
    }
    if (b == -1 && a == std::numeric_limits<int64_t>::min()) [[unlikely]] {
        regs->programPointer = const_cast<asDWORD*>(bc);
        Ctx(regs)->SetInternalException(TXT_DIVIDE_OVERFLOW);
        return kJitBcExit;
    }
    StoreLocal<int64_t>(regs, asBC_SWORDARG0(bc), a / b);
    regs->programPointer = NextBc(bc, 2);
    return kJitBcContinue;
}

int BcModi64(asSVMRegisters* regs, const asDWORD* bc) {
    const auto a = LoadLocal<int64_t>(regs, asBC_SWORDARG1(bc));
    const auto b = LoadLocal<int64_t>(regs, asBC_SWORDARG2(bc));
    if (b == 0) [[unlikely]] {
        regs->programPointer = const_cast<asDWORD*>(bc);
        Ctx(regs)->SetInternalException(TXT_DIVIDE_BY_ZERO);
        return kJitBcExit;
    }
    if (b == -1 && a == std::numeric_limits<int64_t>::min()) [[unlikely]] {
        regs->programPointer = const_cast<asDWORD*>(bc);
        Ctx(regs)->SetInternalException(TXT_DIVIDE_OVERFLOW);
        return kJitBcExit;
    }
    StoreLocal<int64_t>(regs, asBC_SWORDARG0(bc), a % b);
    regs->programPointer = NextBc(bc, 2);
    return kJitBcContinue;
}

int BcDivu64(asSVMRegisters* regs, const asDWORD* bc) {
    const auto a = LoadLocal<uint64_t>(regs, asBC_SWORDARG1(bc));
    const auto b = LoadLocal<uint64_t>(regs, asBC_SWORDARG2(bc));
    if (b == 0) [[unlikely]] {
        regs->programPointer = const_cast<asDWORD*>(bc);
        Ctx(regs)->SetInternalException(TXT_DIVIDE_BY_ZERO);
        return kJitBcExit;
    }
    StoreLocal<uint64_t>(regs, asBC_SWORDARG0(bc), a / b);
    regs->programPointer = NextBc(bc, 2);
    return kJitBcContinue;
}

int BcModu64(asSVMRegisters* regs, const asDWORD* bc) {
    const auto a = LoadLocal<uint64_t>(regs, asBC_SWORDARG1(bc));
    const auto b = LoadLocal<uint64_t>(regs, asBC_SWORDARG2(bc));
    if (b == 0) [[unlikely]] {
        regs->programPointer = const_cast<asDWORD*>(bc);
        Ctx(regs)->SetInternalException(TXT_DIVIDE_BY_ZERO);
        return kJitBcExit;
    }
    StoreLocal<uint64_t>(regs, asBC_SWORDARG0(bc), a % b);
    regs->programPointer = NextBc(bc, 2);
    return kJitBcContinue;
}

int BcBand64(asSVMRegisters* regs, const asDWORD* bc) {
    const auto a = LoadLocal<uint64_t>(regs, asBC_SWORDARG1(bc));
    const auto b = LoadLocal<uint64_t>(regs, asBC_SWORDARG2(bc));
    StoreLocal<uint64_t>(regs, asBC_SWORDARG0(bc), a & b);
    regs->programPointer = NextBc(bc, 2);
    return kJitBcContinue;
}

int BcBor64(asSVMRegisters* regs, const asDWORD* bc) {
    const auto a = LoadLocal<uint64_t>(regs, asBC_SWORDARG1(bc));
    const auto b = LoadLocal<uint64_t>(regs, asBC_SWORDARG2(bc));
    StoreLocal<uint64_t>(regs, asBC_SWORDARG0(bc), a | b);
    regs->programPointer = NextBc(bc, 2);
    return kJitBcContinue;
}

int BcBxor64(asSVMRegisters* regs, const asDWORD* bc) {
    const auto a = LoadLocal<uint64_t>(regs, asBC_SWORDARG1(bc));
    const auto b = LoadLocal<uint64_t>(regs, asBC_SWORDARG2(bc));
    StoreLocal<uint64_t>(regs, asBC_SWORDARG0(bc), a ^ b);
    regs->programPointer = NextBc(bc, 2);
    return kJitBcContinue;
}

int BcBsll64(asSVMRegisters* regs, const asDWORD* bc) {
    const auto a = LoadLocal<uint64_t>(regs, asBC_SWORDARG1(bc));
    const auto s = LoadLocal<uint32_t>(regs, asBC_SWORDARG2(bc)) & 63u;
    StoreLocal<uint64_t>(regs, asBC_SWORDARG0(bc), a << s);
    regs->programPointer = NextBc(bc, 2);
    return kJitBcContinue;
}

int BcBsrl64(asSVMRegisters* regs, const asDWORD* bc) {
    const auto a = LoadLocal<uint64_t>(regs, asBC_SWORDARG1(bc));
    const auto s = LoadLocal<uint32_t>(regs, asBC_SWORDARG2(bc)) & 63u;
    StoreLocal<uint64_t>(regs, asBC_SWORDARG0(bc), a >> s);
    regs->programPointer = NextBc(bc, 2);
    return kJitBcContinue;
}

int BcBsra64(asSVMRegisters* regs, const asDWORD* bc) {
    const auto a = LoadLocal<int64_t>(regs, asBC_SWORDARG1(bc));
    const auto s = LoadLocal<uint32_t>(regs, asBC_SWORDARG2(bc)) & 63u;
    StoreLocal<int64_t>(regs, asBC_SWORDARG0(bc), a >> s);
    regs->programPointer = NextBc(bc, 2);
    return kJitBcContinue;
}

} // namespace asjit::bc::helpers
