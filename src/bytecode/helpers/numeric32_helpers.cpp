#include "bytecode/helpers/all_helpers.h"
#include "bytecode/helpers/helper_context.h"

#include <as_texts.h>

#include <limits>

namespace asjit::bc::helpers {

int BcNot(asSVMRegisters* regs, const asDWORD* bc) {
    const int off = asBC_SWORDARG0(bc);
#if AS_SIZEOF_BOOL == 1
    const asBYTE val = LoadLocal<asBYTE>(regs, off);
    StoreLocal<asDWORD>(regs, off, val == 0 ? static_cast<asDWORD>(VALUE_OF_BOOLEAN_TRUE) : 0u);
#else
    const asDWORD val = LoadLocal<asDWORD>(regs, off);
    StoreLocal<asDWORD>(regs, off, val == 0 ? static_cast<asDWORD>(VALUE_OF_BOOLEAN_TRUE) : 0u);
#endif
    regs->programPointer = NextBc(bc, 1);
    return kJitBcContinue;
}

int BcNegi(asSVMRegisters* regs, const asDWORD* bc) {
    const int off = asBC_SWORDARG0(bc);
    const asDWORD val = LoadLocal<asDWORD>(regs, off);
    StoreLocal<asDWORD>(regs, off, static_cast<asDWORD>(0u - val));
    regs->programPointer = NextBc(bc, 1);
    return kJitBcContinue;
}

int BcInci16(asSVMRegisters* regs, const asDWORD* bc) {
    auto* ptr = reinterpret_cast<void*>(LoadValueRegPtr(regs));
    StoreUnaligned<int16_t>(ptr, static_cast<int16_t>(LoadUnaligned<uint16_t>(ptr) + 1u));
    regs->programPointer = NextBc(bc, 1);
    return kJitBcContinue;
}

int BcInci8(asSVMRegisters* regs, const asDWORD* bc) {
    auto* ptr = reinterpret_cast<void*>(LoadValueRegPtr(regs));
    StoreUnaligned<int8_t>(ptr, static_cast<int8_t>(LoadUnaligned<uint8_t>(ptr) + 1u));
    regs->programPointer = NextBc(bc, 1);
    return kJitBcContinue;
}

int BcDeci16(asSVMRegisters* regs, const asDWORD* bc) {
    auto* ptr = reinterpret_cast<void*>(LoadValueRegPtr(regs));
    StoreUnaligned<int16_t>(ptr, static_cast<int16_t>(LoadUnaligned<uint16_t>(ptr) - 1u));
    regs->programPointer = NextBc(bc, 1);
    return kJitBcContinue;
}

int BcDeci8(asSVMRegisters* regs, const asDWORD* bc) {
    auto* ptr = reinterpret_cast<void*>(LoadValueRegPtr(regs));
    StoreUnaligned<int8_t>(ptr, static_cast<int8_t>(LoadUnaligned<uint8_t>(ptr) - 1u));
    regs->programPointer = NextBc(bc, 1);
    return kJitBcContinue;
}

int BcInci(asSVMRegisters* regs, const asDWORD* bc) {
    auto* ptr = reinterpret_cast<void*>(LoadValueRegPtr(regs));
    StoreUnaligned<asDWORD>(ptr, LoadUnaligned<asDWORD>(ptr) + 1u);
    regs->programPointer = NextBc(bc, 1);
    return kJitBcContinue;
}

int BcDeci(asSVMRegisters* regs, const asDWORD* bc) {
    auto* ptr = reinterpret_cast<void*>(LoadValueRegPtr(regs));
    StoreUnaligned<asDWORD>(ptr, LoadUnaligned<asDWORD>(ptr) - 1u);
    regs->programPointer = NextBc(bc, 1);
    return kJitBcContinue;
}

int BcIncVi(asSVMRegisters* regs, const asDWORD* bc) {
    const int off = asBC_SWORDARG0(bc);
    StoreLocal<asDWORD>(regs, off, LoadLocal<asDWORD>(regs, off) + 1u);
    regs->programPointer = NextBc(bc, 1);
    return kJitBcContinue;
}

int BcDecVi(asSVMRegisters* regs, const asDWORD* bc) {
    const int off = asBC_SWORDARG0(bc);
    StoreLocal<asDWORD>(regs, off, LoadLocal<asDWORD>(regs, off) - 1u);
    regs->programPointer = NextBc(bc, 1);
    return kJitBcContinue;
}

int BcBnot(asSVMRegisters* regs, const asDWORD* bc) {
    const int off = asBC_SWORDARG0(bc);
    StoreLocal<asDWORD>(regs, off, ~LoadLocal<asDWORD>(regs, off));
    regs->programPointer = NextBc(bc, 1);
    return kJitBcContinue;
}

int BcBand(asSVMRegisters* regs, const asDWORD* bc) {
    const asDWORD a = LoadLocal<asDWORD>(regs, asBC_SWORDARG1(bc));
    const asDWORD b = LoadLocal<asDWORD>(regs, asBC_SWORDARG2(bc));
    StoreLocal<asDWORD>(regs, asBC_SWORDARG0(bc), a & b);
    regs->programPointer = NextBc(bc, 2);
    return kJitBcContinue;
}

int BcBor(asSVMRegisters* regs, const asDWORD* bc) {
    const asDWORD a = LoadLocal<asDWORD>(regs, asBC_SWORDARG1(bc));
    const asDWORD b = LoadLocal<asDWORD>(regs, asBC_SWORDARG2(bc));
    StoreLocal<asDWORD>(regs, asBC_SWORDARG0(bc), a | b);
    regs->programPointer = NextBc(bc, 2);
    return kJitBcContinue;
}

int BcBxor(asSVMRegisters* regs, const asDWORD* bc) {
    const asDWORD a = LoadLocal<asDWORD>(regs, asBC_SWORDARG1(bc));
    const asDWORD b = LoadLocal<asDWORD>(regs, asBC_SWORDARG2(bc));
    StoreLocal<asDWORD>(regs, asBC_SWORDARG0(bc), a ^ b);
    regs->programPointer = NextBc(bc, 2);
    return kJitBcContinue;
}

int BcBsll(asSVMRegisters* regs, const asDWORD* bc) {
    const asDWORD a = LoadLocal<asDWORD>(regs, asBC_SWORDARG1(bc));
    const asDWORD s = LoadLocal<asDWORD>(regs, asBC_SWORDARG2(bc)) & 31u;
    StoreLocal<asDWORD>(regs, asBC_SWORDARG0(bc), a << s);
    regs->programPointer = NextBc(bc, 2);
    return kJitBcContinue;
}

int BcBsrl(asSVMRegisters* regs, const asDWORD* bc) {
    const asDWORD a = LoadLocal<asDWORD>(regs, asBC_SWORDARG1(bc));
    const asDWORD s = LoadLocal<asDWORD>(regs, asBC_SWORDARG2(bc)) & 31u;
    StoreLocal<asDWORD>(regs, asBC_SWORDARG0(bc), a >> s);
    regs->programPointer = NextBc(bc, 2);
    return kJitBcContinue;
}

int BcBsra(asSVMRegisters* regs, const asDWORD* bc) {
    const int a = LoadLocal<int>(regs, asBC_SWORDARG1(bc));
    const asDWORD s = LoadLocal<asDWORD>(regs, asBC_SWORDARG2(bc)) & 31u;
    StoreLocal<int>(regs, asBC_SWORDARG0(bc), a >> s);
    regs->programPointer = NextBc(bc, 2);
    return kJitBcContinue;
}

int BcSbtoi(asSVMRegisters* regs, const asDWORD* bc) {
    const int off = asBC_SWORDARG0(bc);
    StoreLocal<int>(regs, off, static_cast<int>(LoadLocal<int8_t>(regs, off)));
    regs->programPointer = NextBc(bc, 1);
    return kJitBcContinue;
}

int BcSwtoi(asSVMRegisters* regs, const asDWORD* bc) {
    const int off = asBC_SWORDARG0(bc);
    StoreLocal<int>(regs, off, static_cast<int>(LoadLocal<int16_t>(regs, off)));
    regs->programPointer = NextBc(bc, 1);
    return kJitBcContinue;
}

int BcUbtoi(asSVMRegisters* regs, const asDWORD* bc) {
    const int off = asBC_SWORDARG0(bc);
    StoreLocal<asDWORD>(regs, off, static_cast<asDWORD>(LoadLocal<uint8_t>(regs, off)));
    regs->programPointer = NextBc(bc, 1);
    return kJitBcContinue;
}

int BcUwtoi(asSVMRegisters* regs, const asDWORD* bc) {
    const int off = asBC_SWORDARG0(bc);
    StoreLocal<asDWORD>(regs, off, static_cast<asDWORD>(LoadLocal<uint16_t>(regs, off)));
    regs->programPointer = NextBc(bc, 1);
    return kJitBcContinue;
}

int BcItob(asSVMRegisters* regs, const asDWORD* bc) {
    const int off = asBC_SWORDARG0(bc);
    StoreLocal<asDWORD>(regs, off, static_cast<asDWORD>(static_cast<uint8_t>(LoadLocal<asDWORD>(regs, off))));
    regs->programPointer = NextBc(bc, 1);
    return kJitBcContinue;
}

int BcItow(asSVMRegisters* regs, const asDWORD* bc) {
    const int off = asBC_SWORDARG0(bc);
    StoreLocal<asDWORD>(regs, off, static_cast<asDWORD>(static_cast<uint16_t>(LoadLocal<asDWORD>(regs, off))));
    regs->programPointer = NextBc(bc, 1);
    return kJitBcContinue;
}

int BcAddi(asSVMRegisters* regs, const asDWORD* bc) {
    const asDWORD a = LoadLocal<asDWORD>(regs, asBC_SWORDARG1(bc));
    const asDWORD b = LoadLocal<asDWORD>(regs, asBC_SWORDARG2(bc));
    StoreLocal<asDWORD>(regs, asBC_SWORDARG0(bc), a + b);
    regs->programPointer = NextBc(bc, 2);
    return kJitBcContinue;
}

int BcSubi(asSVMRegisters* regs, const asDWORD* bc) {
    const asDWORD a = LoadLocal<asDWORD>(regs, asBC_SWORDARG1(bc));
    const asDWORD b = LoadLocal<asDWORD>(regs, asBC_SWORDARG2(bc));
    StoreLocal<asDWORD>(regs, asBC_SWORDARG0(bc), a - b);
    regs->programPointer = NextBc(bc, 2);
    return kJitBcContinue;
}

int BcMuli(asSVMRegisters* regs, const asDWORD* bc) {
    const asDWORD a = LoadLocal<asDWORD>(regs, asBC_SWORDARG1(bc));
    const asDWORD b = LoadLocal<asDWORD>(regs, asBC_SWORDARG2(bc));
    StoreLocal<asDWORD>(regs, asBC_SWORDARG0(bc), a * b);
    regs->programPointer = NextBc(bc, 2);
    return kJitBcContinue;
}

int BcDivi(asSVMRegisters* regs, const asDWORD* bc) {
    const int32_t a = LoadLocal<int32_t>(regs, asBC_SWORDARG1(bc));
    const int32_t b = LoadLocal<int32_t>(regs, asBC_SWORDARG2(bc));
    if (b == 0) [[unlikely]] {
        regs->programPointer = const_cast<asDWORD*>(bc);
        Ctx(regs)->SetInternalException(TXT_DIVIDE_BY_ZERO);
        return kJitBcExit;
    }
    if (b == -1 && a == std::numeric_limits<int32_t>::min()) [[unlikely]] {
        regs->programPointer = const_cast<asDWORD*>(bc);
        Ctx(regs)->SetInternalException(TXT_DIVIDE_OVERFLOW);
        return kJitBcExit;
    }
    StoreLocal<int32_t>(regs, asBC_SWORDARG0(bc), a / b);
    regs->programPointer = NextBc(bc, 2);
    return kJitBcContinue;
}

int BcModi(asSVMRegisters* regs, const asDWORD* bc) {
    const int32_t a = LoadLocal<int32_t>(regs, asBC_SWORDARG1(bc));
    const int32_t b = LoadLocal<int32_t>(regs, asBC_SWORDARG2(bc));
    if (b == 0) [[unlikely]] {
        regs->programPointer = const_cast<asDWORD*>(bc);
        Ctx(regs)->SetInternalException(TXT_DIVIDE_BY_ZERO);
        return kJitBcExit;
    }
    if (b == -1 && a == std::numeric_limits<int32_t>::min()) [[unlikely]] {
        regs->programPointer = const_cast<asDWORD*>(bc);
        Ctx(regs)->SetInternalException(TXT_DIVIDE_OVERFLOW);
        return kJitBcExit;
    }
    StoreLocal<int32_t>(regs, asBC_SWORDARG0(bc), a % b);
    regs->programPointer = NextBc(bc, 2);
    return kJitBcContinue;
}

int BcDivu(asSVMRegisters* regs, const asDWORD* bc) {
    const uint32_t a = LoadLocal<uint32_t>(regs, asBC_SWORDARG1(bc));
    const uint32_t b = LoadLocal<uint32_t>(regs, asBC_SWORDARG2(bc));
    if (b == 0) [[unlikely]] {
        regs->programPointer = const_cast<asDWORD*>(bc);
        Ctx(regs)->SetInternalException(TXT_DIVIDE_BY_ZERO);
        return kJitBcExit;
    }
    StoreLocal<uint32_t>(regs, asBC_SWORDARG0(bc), a / b);
    regs->programPointer = NextBc(bc, 2);
    return kJitBcContinue;
}

int BcModu(asSVMRegisters* regs, const asDWORD* bc) {
    const uint32_t a = LoadLocal<uint32_t>(regs, asBC_SWORDARG1(bc));
    const uint32_t b = LoadLocal<uint32_t>(regs, asBC_SWORDARG2(bc));
    if (b == 0) [[unlikely]] {
        regs->programPointer = const_cast<asDWORD*>(bc);
        Ctx(regs)->SetInternalException(TXT_DIVIDE_BY_ZERO);
        return kJitBcExit;
    }
    StoreLocal<uint32_t>(regs, asBC_SWORDARG0(bc), a % b);
    regs->programPointer = NextBc(bc, 2);
    return kJitBcContinue;
}

int BcAddIi(asSVMRegisters* regs, const asDWORD* bc) {
    const asDWORD a = LoadLocal<asDWORD>(regs, asBC_SWORDARG1(bc));
    const asDWORD imm = static_cast<asDWORD>(asBC_INTARG(bc + 1));
    StoreLocal<asDWORD>(regs, asBC_SWORDARG0(bc), a + imm);
    regs->programPointer = NextBc(bc, 3);
    return kJitBcContinue;
}

int BcSubIi(asSVMRegisters* regs, const asDWORD* bc) {
    const asDWORD a = LoadLocal<asDWORD>(regs, asBC_SWORDARG1(bc));
    const asDWORD imm = static_cast<asDWORD>(asBC_INTARG(bc + 1));
    StoreLocal<asDWORD>(regs, asBC_SWORDARG0(bc), a - imm);
    regs->programPointer = NextBc(bc, 3);
    return kJitBcContinue;
}

int BcMulIi(asSVMRegisters* regs, const asDWORD* bc) {
    const asDWORD a = LoadLocal<asDWORD>(regs, asBC_SWORDARG1(bc));
    const asDWORD imm = static_cast<asDWORD>(asBC_INTARG(bc + 1));
    StoreLocal<asDWORD>(regs, asBC_SWORDARG0(bc), a * imm);
    regs->programPointer = NextBc(bc, 3);
    return kJitBcContinue;
}

} // namespace asjit::bc::helpers
