#pragma once

#include <angelscript.h>

#include <cstdint>
#include <optional>
#include <span>
#include <vector>

namespace asjit::bc {

struct Instruction {
    asEBCInstr op   = asBC_PopPtr;
    uint32_t   off  = 0;
    uint32_t   size = 0;
    uint32_t   jitEntryId = 0; // 1-based for asBC_JitEntry, 0 otherwise
};

struct DecodedFunction {
    std::span<const asDWORD> bytecode;
    std::vector<Instruction> instructions;
    std::vector<int32_t>     indexOfOffset;
    std::vector<uint32_t>    jitEntryInstrIndices; // index into instructions[] for each JitEntry (0-based -> entryId = i + 1)

    [[nodiscard]] const asDWORD* IpOf(size_t instrIndex) const noexcept {
        return bytecode.data() + instructions[instrIndex].off;
    }

    [[nodiscard]] int32_t BranchTargetIndex(size_t instrIndex) const noexcept;
};

[[nodiscard]] std::optional<DecodedFunction> DecodeFunction(std::span<const asDWORD> bytecode);

// Assigns sequential 1-based asPWORD entry IDs to all asBC_JitEntry instructions in bytecode.
// Returns the total number of JitEntry points found.
uint32_t AssignJitEntryIds(std::span<asDWORD> bytecode) noexcept;

} // namespace asjit::bc
