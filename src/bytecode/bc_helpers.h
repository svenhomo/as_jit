#pragma once

#include <angelscript.h>

#include <cstdint>

namespace asjit::bc {

enum JitBcStatus : int32_t {
    kJitBcContinue = 0,
    kJitBcExit     = 1,
    kJitBcCaught   = 2,
};

using BcHelperFn = int (*)(asSVMRegisters* regs, const asDWORD* bc);

[[nodiscard]] BcHelperFn GetBcHelper(asEBCInstr op) noexcept;

} // namespace asjit::bc
