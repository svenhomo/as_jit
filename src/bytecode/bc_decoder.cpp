#include "bytecode/bc_decoder.h"
#include "bytecode/bc_traits.h"

#include <cstring>

namespace asjit::bc {

int32_t DecodedFunction::BranchTargetIndex(size_t instrIndex) const noexcept {
    const Instruction& inst = instructions[instrIndex];
    const asDWORD* ip = bytecode.data() + inst.off;
    const int64_t targetOff = static_cast<int64_t>(inst.off) + 2 + asBC_INTARG(ip);
    if (targetOff < 0 || targetOff >= static_cast<int64_t>(bytecode.size())) {
        return -1;
    }
    return indexOfOffset[static_cast<size_t>(targetOff)];
}

std::optional<DecodedFunction> DecodeFunction(std::span<const asDWORD> bytecode) {
    if (bytecode.empty()) {
        return std::nullopt;
    }

    DecodedFunction out;
    out.bytecode = bytecode;
    out.instructions.reserve(bytecode.size() / 2 + 4);
    out.indexOfOffset.assign(bytecode.size(), -1);

    uint32_t offset = 0;
    uint32_t nextEntryId = 1;
    while (offset < bytecode.size()) {
        const auto rawOp = static_cast<asEBCInstr>(bytecode[offset] & 0xFFu);
        const int sz = BcSize(rawOp);
        if (sz <= 0 || offset + static_cast<uint32_t>(sz) > bytecode.size()) {
            return std::nullopt;
        }
        const auto idx = static_cast<uint32_t>(out.instructions.size());
        out.indexOfOffset[offset] = static_cast<int32_t>(idx);
        uint32_t entryId = 0;
        if (rawOp == asBC_JitEntry) {
            entryId = nextEntryId++;
            out.jitEntryInstrIndices.push_back(idx);
        }
        out.instructions.push_back(Instruction{
            .op         = rawOp,
            .off        = offset,
            .size       = static_cast<uint32_t>(sz),
            .jitEntryId = entryId,
        });
        offset += static_cast<uint32_t>(sz);
    }

    if (offset != bytecode.size()) {
        return std::nullopt;
    }
    return out;
}

uint32_t AssignJitEntryIds(std::span<asDWORD> bytecode) noexcept {
    uint32_t offset = 0;
    asPWORD entryId = 1;
    while (offset < bytecode.size()) {
        const auto rawOp = static_cast<asEBCInstr>(bytecode[offset] & 0xFFu);
        const int sz = BcSize(rawOp);
        if (sz <= 0 || offset + static_cast<uint32_t>(sz) > bytecode.size()) {
            break;
        }
        if (rawOp == asBC_JitEntry) {
            // Write pointer-sized entry ID cleanly without strict-aliasing issues
            asPWORD id = entryId++;
            std::memcpy(bytecode.data() + offset + 1, &id, sizeof(asPWORD));
        }
        offset += static_cast<uint32_t>(sz);
    }
    return static_cast<uint32_t>(entryId - 1);
}

} // namespace asjit::bc
