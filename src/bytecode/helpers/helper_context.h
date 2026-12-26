#pragma once

#include "bytecode/bc_helpers.h"

#include <as_context.h>

#include <bit>
#include <cstdint>
#include <cstring>
#include <type_traits>

namespace asjit::bc::helpers {

[[nodiscard]] inline asCContext* Ctx(asSVMRegisters* regs) noexcept {
    return static_cast<asCContext*>(regs->ctx);
}

[[nodiscard]] inline asDWORD* NextBc(const asDWORD* bc, int dwords) noexcept {
    return const_cast<asDWORD*>(bc + dwords);
}

template <typename T>
    requires std::is_trivially_copyable_v<T>
[[nodiscard]] inline T LoadUnaligned(const void* ptr) noexcept {
    T value{};
    std::memcpy(&value, ptr, sizeof(T));
    return value;
}

template <typename T>
    requires std::is_trivially_copyable_v<T>
inline void StoreUnaligned(void* ptr, const T& value) noexcept {
    std::memcpy(ptr, &value, sizeof(T));
}

template <typename T>
    requires std::is_trivially_copyable_v<T>
[[nodiscard]] inline T LoadLocal(const asSVMRegisters* regs, int dwordOffset) noexcept {
    return LoadUnaligned<T>(regs->stackFramePointer - dwordOffset);
}

template <typename T>
    requires std::is_trivially_copyable_v<T>
inline void StoreLocal(asSVMRegisters* regs, int dwordOffset, const T& value) noexcept {
    StoreUnaligned<T>(regs->stackFramePointer - dwordOffset, value);
}

[[nodiscard]] inline asPWORD LoadValueRegPtr(const asSVMRegisters* regs) noexcept {
    return LoadUnaligned<asPWORD>(&regs->valueRegister);
}

inline void StoreValueRegPtr(asSVMRegisters* regs, asPWORD value) noexcept {
    StoreUnaligned<asPWORD>(&regs->valueRegister, value);
}

[[nodiscard]] inline asDWORD LoadValueReg32(const asSVMRegisters* regs) noexcept {
    return LoadUnaligned<asDWORD>(&regs->valueRegister);
}

inline void StoreValueReg32(asSVMRegisters* regs, asDWORD value) noexcept {
    StoreUnaligned<asDWORD>(&regs->valueRegister, value);
}

inline void StoreValueRegBool(asSVMRegisters* regs, bool flag) noexcept {
#if AS_SIZEOF_BOOL == 1
    regs->valueRegister = flag ? static_cast<asQWORD>(VALUE_OF_BOOLEAN_TRUE) : 0ULL;
#else
    StoreUnaligned<int>(&regs->valueRegister, flag ? VALUE_OF_BOOLEAN_TRUE : 0);
#endif
}

inline void PushPtr(asSVMRegisters* regs, asPWORD value) noexcept {
    regs->stackPointer -= AS_PTR_SIZE;
    StoreUnaligned<asPWORD>(regs->stackPointer, value);
}

[[nodiscard]] inline asPWORD PopPtr(asSVMRegisters* regs) noexcept {
    const asPWORD value = LoadUnaligned<asPWORD>(regs->stackPointer);
    regs->stackPointer += AS_PTR_SIZE;
    return value;
}

inline void Push32(asSVMRegisters* regs, asDWORD value) noexcept {
    --regs->stackPointer;
    *regs->stackPointer = value;
}

inline void Push64(asSVMRegisters* regs, asQWORD value) noexcept {
    regs->stackPointer -= 2;
    StoreUnaligned<asQWORD>(regs->stackPointer, value);
}

} // namespace asjit::bc::helpers
