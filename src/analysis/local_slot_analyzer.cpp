#include "analysis/local_slot_analyzer.h"
#include "bytecode/bc_traits.h"

#include <as_objecttype.h>
#include <as_scriptfunction.h>

#include <algorithm>
#include <ranges>
#include <unordered_map>
#include <unordered_set>

namespace asjit::analysis {

int32_t LocalSlotPlan::FindGpSlot(int32_t offset) const noexcept {
    if (!enabled || gpSlots.empty()) return -1;
    const auto it = std::ranges::lower_bound(gpSlots, offset, {}, &CachedLocalSlot::offset);
    if (it == gpSlots.end() || it->offset != offset) return -1;
    return static_cast<int32_t>(it - gpSlots.begin());
}

int32_t LocalSlotPlan::FindFpSlot(int32_t offset) const noexcept {
    if (!enabled || fpSlots.empty()) return -1;
    const auto it = std::ranges::lower_bound(fpSlots, offset, {}, &CachedLocalSlot::offset);
    if (it == fpSlots.end() || it->offset != offset) return -1;
    return static_cast<int32_t>(it - fpSlots.begin());
}

bool LocalSlotPlan::IsOffsetCached(int32_t offset) const noexcept {
    return FindGpSlot(offset) >= 0 || FindFpSlot(offset) >= 0;
}

namespace {

enum class RawKind : uint8_t {
    None     = 0,
    Raw32    = 1, // Untyped 32-bit move (SetV4/CpyVtoV4/PshV4/RDR4/WRTV4) - compatible with Int32 or Float32
    Raw64    = 2, // Untyped 64-bit move (SetV8/CpyVtoV8/PshV8/RDR8/WRTV8) - compatible with Int64 or Float64
    Int32    = 3,
    Int64    = 4,
    Float32  = 5,
    Float64  = 6,
    Conflict = 7,
};

struct SlotAccumulator {
    RawKind  kind  = RawKind::None;
    uint32_t score = 0;
    bool     wide  = false; // occupies offset and offset - 1
};

void MergeKind(SlotAccumulator& acc, RawKind k, bool isWide, uint32_t weight) noexcept {
    if (acc.kind == RawKind::None) {
        acc.kind = k;
        acc.wide = isWide;
    } else if (acc.wide != isWide) {
        acc.kind = RawKind::Conflict;
    } else if (acc.kind == k) {
        // exact match
    } else if (acc.kind == RawKind::Raw32 && (k == RawKind::Int32 || k == RawKind::Float32)) {
        acc.kind = k;
    } else if (k == RawKind::Raw32 && (acc.kind == RawKind::Int32 || acc.kind == RawKind::Float32)) {
        // keep stronger typed kind
    } else if (acc.kind == RawKind::Raw64 && (k == RawKind::Int64 || k == RawKind::Float64)) {
        acc.kind = k;
    } else if (k == RawKind::Raw64 && (acc.kind == RawKind::Int64 || acc.kind == RawKind::Float64)) {
        // keep stronger typed kind
    } else {
        acc.kind = RawKind::Conflict;
    }
    acc.score += weight;
}

SlotKind ResolveKind(RawKind k) noexcept {
    switch (k) {
    case RawKind::Raw32:
    case RawKind::Int32:   return SlotKind::Int32;
    case RawKind::Raw64:
    case RawKind::Int64:   return SlotKind::Int64;
    case RawKind::Float32: return SlotKind::Float32;
    case RawKind::Float64: return SlotKind::Float64;
    default:               return SlotKind::Conflict;
    }
}

} // namespace

void AnalyzeLocalSlots(asCScriptFunction* fn,
                       const bc::DecodedFunction& decoded,
                       const CfgInfo& cfg,
                       const PeepholePlan& peephole,
                       const ArchBudget& budget,
                       LocalSlotPlan& out) {
    out = LocalSlotPlan{};
    if (!fn || !fn->scriptData) return;

    const size_t n = decoded.instructions.size();
    const uint32_t varSpace = fn->scriptData->variableSpace;
    const asUINT paramCount = fn->parameterTypes.GetLength();
    if ((varSpace == 0 && paramCount == 0) || n < 8) return;

    // Count call boundaries & loops to avoid caching in tiny call-heavy straight-line functions
    uint32_t callCount = 0;
    uint32_t maxLoopDepth = 0;
    for (size_t i = 0; i < n; ++i) {
        if (bc::IsCallBoundary(decoded.instructions[i].op)) ++callCount;
        if (cfg.loopDepth[i] > maxLoopDepth) maxLoopDepth = cfg.loopDepth[i];
    }
    if (maxLoopDepth == 0 && (n < 10 || callCount > 3)) {
        return;
    }
    if (n > 512 && maxLoopDepth == 0) {
        return;
    }

    std::unordered_set<int32_t> excluded;
    auto excludeRange = [&](int32_t highOff, int32_t dwords) {
        for (int32_t k = 0; k < dwords; ++k) {
            excluded.insert(highOff - k);
        }
    };

    // Map parameter layout (offsets <= 0): allow non-reference primitive value parameters,
    // exclude `this`, hidden return-on-stack pointer, and all reference/object/funcdef parameters.
    int32_t paramPos = 0;
    if (fn->objectType) {
        excludeRange(0, AS_PTR_SIZE);
        paramPos = -AS_PTR_SIZE;
    }
    const bool isCtorOrDtor = fn->objectType &&
        (fn->name == fn->objectType->name || (fn->name.GetLength() > 0 && fn->name[0] == '~'));
    if (!isCtorOrDtor && fn->DoesReturnOnStack()) {
        excludeRange(paramPos, AS_PTR_SIZE);
        paramPos -= AS_PTR_SIZE;
    }
    for (asUINT p = 0; p < paramCount; ++p) {
        const asCDataType& dt = fn->parameterTypes[p];
        int32_t dwords = dt.GetSizeOnStackDWords();
        if (dwords < 1) dwords = 1;
        const bool isPrimitiveVal = !dt.IsReference() && !dt.IsObject() && !dt.IsFuncdef() &&
                                    (dwords == 1 || dwords == 2);
        if (!isPrimitiveVal) {
            excludeRange(paramPos, dwords);
        }
        paramPos -= dwords;
    }
    const int32_t minParamOff = paramPos + 1;

    // Helper: exclude full variable span if present in AngelScript variable metadata
    auto excludeVariableAt = [&](int32_t offset) {
        bool found = false;
        const auto& vars = fn->scriptData->variables;
        for (asUINT v = 0; v < vars.GetLength(); ++v) {
            const asSScriptVariable* var = vars[v];
            if (!var) continue;
            int32_t dwords = var->type.GetSizeOnStackDWords();
            if (dwords < 1) dwords = 1;
            if (offset <= var->stackOffset && offset > var->stackOffset - dwords) {
                excludeRange(var->stackOffset, dwords);
                found = true;
            }
        }
        if (!found) {
            // Conservatively exclude 2 dwords around unknown address-taken offset
            excludeRange(offset, 2);
        }
    };

    // Exclude slots participating in packed SIMD windows (SIMD loads/stores directly from frame memory)
    for (size_t i = 0; i < n; ++i) {
        const auto& w = peephole.simdWindows[i];
        if (w.span == 0) continue;
        const int32_t elemDwords = w.isDouble ? 2 : 1;
        for (uint8_t lane = 0; lane < w.lanes; ++lane) {
            const size_t cur = i + static_cast<size_t>(lane) * w.stride;
            const asDWORD* ip = decoded.IpOf(cur);
            excludeRange(asBC_SWORDARG0(ip), elemDwords);
            excludeRange(asBC_SWORDARG1(ip), elemDwords);
            if (!w.isImmediate) {
                excludeRange(asBC_SWORDARG2(ip), elemDwords);
            }
        }
    }

    std::unordered_map<int32_t, SlotAccumulator> usage;

    auto record = [&](int32_t off, RawKind kind, bool isWide, uint32_t weight) {
        if (off > 0) {
            if (static_cast<uint32_t>(off) > varSpace) return;
            if (isWide && off <= 1) {
                excluded.insert(off);
                return;
            }
        } else {
            if (off < minParamOff) return;
            if (isWide && off - 1 < minParamOff) {
                excluded.insert(off);
                return;
            }
        }
        MergeKind(usage[off], kind, isWide, weight);
    };

    const bool ptrWide = budget.is64Bit;

    for (size_t i = 0; i < n; ++i) {
        const auto& inst = decoded.instructions[i];
        const asDWORD* ip = decoded.IpOf(i);
        const uint32_t depth = cfg.loopDepth[i];
        const uint32_t weight = 1u << std::min<uint32_t>(depth * 2u, 10u);

        switch (inst.op) {
        // Address-taking & direct-frame-memory ops: exclude target slots
        case asBC_PSF:
        case asBC_LDV:
        case asBC_LoadVObjR:
        case asBC_VAR:
            excludeVariableAt(asBC_SWORDARG0(ip));
            break;
        case asBC_RefCpyV:
        case asBC_AllocMem:
        case asBC_SetListSize:
        case asBC_PshListElmnt:
        case asBC_SetListType:
        case asBC_FREE:
        case asBC_STOREOBJ:
        case asBC_LOADOBJ:
        case asBC_ClrVPtr:
        case asBC_ChkNullV:
        case asBC_LoadRObjR:
        case asBC_PshVPtr:
            excludeRange(asBC_SWORDARG0(ip), ptrWide ? 2 : 1);
            break;
        case asBC_CallPtr:
            excludeRange(asBC_SWORDARG1(ip), ptrWide ? 2 : 1);
            break;

        // Type-agnostic 32-bit moves (shared by int32 and float32 locals)
        case asBC_SetV4:
        case asBC_PshV4:
        case asBC_CpyVtoR4:
        case asBC_CpyRtoV4:
        case asBC_CpyVtoG4:
        case asBC_CpyGtoV4:
        case asBC_LdGRdR4:
        case asBC_RDR4:
        case asBC_WRTV4:
            record(asBC_SWORDARG0(ip), RawKind::Raw32, false, weight);
            break;

        case asBC_CpyVtoV4:
            record(asBC_SWORDARG0(ip), RawKind::Raw32, false, weight);
            record(asBC_SWORDARG1(ip), RawKind::Raw32, false, weight);
            break;

        // 32-bit integer locals
        case asBC_SetV1:
        case asBC_SetV2:
        case asBC_NEGi:
        case asBC_BNOT:
        case asBC_NOT:
        case asBC_IncVi:
        case asBC_DecVi:
        case asBC_sbTOi:
        case asBC_swTOi:
        case asBC_ubTOi:
        case asBC_uwTOi:
        case asBC_iTOb:
        case asBC_iTOw:
        case asBC_CMPIi:
        case asBC_CMPIu:
        case asBC_JMPP:
        case asBC_RDR1:
        case asBC_RDR2:
        case asBC_WRTV1:
        case asBC_WRTV2:
            record(asBC_SWORDARG0(ip), RawKind::Int32, false, weight);
            break;

        case asBC_CMPi:
        case asBC_CMPu:
            record(asBC_SWORDARG0(ip), RawKind::Int32, false, weight);
            record(asBC_SWORDARG1(ip), RawKind::Int32, false, weight);
            break;

        case asBC_ADDIi:
        case asBC_SUBIi:
        case asBC_MULIi:
            record(asBC_SWORDARG0(ip), RawKind::Int32, false, weight);
            record(asBC_SWORDARG1(ip), RawKind::Int32, false, weight);
            break;

        case asBC_ADDi:
        case asBC_SUBi:
        case asBC_MULi:
        case asBC_DIVi:
        case asBC_MODi:
        case asBC_DIVu:
        case asBC_MODu:
        case asBC_BAND:
        case asBC_BOR:
        case asBC_BXOR:
        case asBC_BSLL:
        case asBC_BSRL:
        case asBC_BSRA:
        case asBC_POWi:
        case asBC_POWu:
            record(asBC_SWORDARG0(ip), RawKind::Int32, false, weight);
            record(asBC_SWORDARG1(ip), RawKind::Int32, false, weight);
            record(asBC_SWORDARG2(ip), RawKind::Int32, false, weight);
            break;

        // Pointer compare
        case asBC_CmpPtr:
            excludeRange(asBC_SWORDARG0(ip), ptrWide ? 2 : 1);
            excludeRange(asBC_SWORDARG1(ip), ptrWide ? 2 : 1);
            break;

        // Type-agnostic 64-bit moves (shared by int64 and float64 locals)
        case asBC_SetV8:
        case asBC_PshV8:
        case asBC_CpyVtoR8:
        case asBC_CpyRtoV8:
        case asBC_RDR8:
        case asBC_WRTV8:
            record(asBC_SWORDARG0(ip), RawKind::Raw64, true, weight);
            break;

        case asBC_CpyVtoV8:
            record(asBC_SWORDARG0(ip), RawKind::Raw64, true, weight);
            record(asBC_SWORDARG1(ip), RawKind::Raw64, true, weight);
            break;

        // 64-bit integer locals
        case asBC_NEGi64:
        case asBC_BNOT64:
            record(asBC_SWORDARG0(ip), RawKind::Int64, true, weight);
            break;

        case asBC_CMPi64:
        case asBC_CMPu64:
            record(asBC_SWORDARG0(ip), RawKind::Int64, true, weight);
            record(asBC_SWORDARG1(ip), RawKind::Int64, true, weight);
            break;

        case asBC_ADDi64:
        case asBC_SUBi64:
        case asBC_MULi64:
        case asBC_DIVi64:
        case asBC_MODi64:
        case asBC_DIVu64:
        case asBC_MODu64:
        case asBC_BAND64:
        case asBC_BOR64:
        case asBC_BXOR64:
        case asBC_POWi64:
        case asBC_POWu64:
            record(asBC_SWORDARG0(ip), RawKind::Int64, true, weight);
            record(asBC_SWORDARG1(ip), RawKind::Int64, true, weight);
            record(asBC_SWORDARG2(ip), RawKind::Int64, true, weight);
            break;

        case asBC_BSLL64:
        case asBC_BSRL64:
        case asBC_BSRA64:
            record(asBC_SWORDARG0(ip), RawKind::Int64, true, weight);
            record(asBC_SWORDARG1(ip), RawKind::Int64, true, weight);
            record(asBC_SWORDARG2(ip), RawKind::Int32, false, weight);
            break;

        case asBC_i64TOi:
            record(asBC_SWORDARG0(ip), RawKind::Int32, false, weight);
            record(asBC_SWORDARG1(ip), RawKind::Int64, true, weight);
            break;
        case asBC_uTOi64:
        case asBC_iTOi64:
            record(asBC_SWORDARG0(ip), RawKind::Int64, true, weight);
            record(asBC_SWORDARG1(ip), RawKind::Int32, false, weight);
            break;

        // Float32 locals
        case asBC_NEGf:
        case asBC_CMPIf:
            record(asBC_SWORDARG0(ip), RawKind::Float32, false, weight);
            break;
        case asBC_CMPf:
        case asBC_ADDIf:
        case asBC_SUBIf:
        case asBC_MULIf:
            record(asBC_SWORDARG0(ip), RawKind::Float32, false, weight);
            record(asBC_SWORDARG1(ip), RawKind::Float32, false, weight);
            break;
        case asBC_ADDf:
        case asBC_SUBf:
        case asBC_MULf:
        case asBC_DIVf:
        case asBC_MODf:
        case asBC_POWf:
            record(asBC_SWORDARG0(ip), RawKind::Float32, false, weight);
            record(asBC_SWORDARG1(ip), RawKind::Float32, false, weight);
            record(asBC_SWORDARG2(ip), RawKind::Float32, false, weight);
            break;

        // Float64 locals
        case asBC_NEGd:
            record(asBC_SWORDARG0(ip), RawKind::Float64, true, weight);
            break;
        case asBC_CMPd:
            record(asBC_SWORDARG0(ip), RawKind::Float64, true, weight);
            record(asBC_SWORDARG1(ip), RawKind::Float64, true, weight);
            break;
        case asBC_ADDd:
        case asBC_SUBd:
        case asBC_MULd:
        case asBC_DIVd:
        case asBC_MODd:
        case asBC_POWd:
            record(asBC_SWORDARG0(ip), RawKind::Float64, true, weight);
            record(asBC_SWORDARG1(ip), RawKind::Float64, true, weight);
            record(asBC_SWORDARG2(ip), RawKind::Float64, true, weight);
            break;
        case asBC_POWdi:
            record(asBC_SWORDARG0(ip), RawKind::Float64, true, weight);
            record(asBC_SWORDARG1(ip), RawKind::Float64, true, weight);
            record(asBC_SWORDARG2(ip), RawKind::Int32, false, weight);
            break;

        // Cross-domain in-place conversions: LocalCache supports cross-domain movd/movq/fmov seamlessly
        case asBC_iTOf:
        case asBC_fTOi:
        case asBC_uTOf:
        case asBC_fTOu:
            record(asBC_SWORDARG0(ip), RawKind::Raw32, false, weight);
            break;
        case asBC_dTOi64:
        case asBC_dTOu64:
        case asBC_i64TOd:
        case asBC_u64TOd:
            record(asBC_SWORDARG0(ip), RawKind::Raw64, true, weight);
            break;
        case asBC_dTOi:
        case asBC_dTOu:
            record(asBC_SWORDARG0(ip), RawKind::Int32, false, weight);
            record(asBC_SWORDARG1(ip), RawKind::Float64, true, weight);
            break;
        case asBC_iTOd:
        case asBC_uTOd:
            record(asBC_SWORDARG0(ip), RawKind::Float64, true, weight);
            record(asBC_SWORDARG1(ip), RawKind::Int32, false, weight);
            break;
        case asBC_dTOf:
            record(asBC_SWORDARG0(ip), RawKind::Float32, false, weight);
            record(asBC_SWORDARG1(ip), RawKind::Float64, true, weight);
            break;
        case asBC_fTOd:
            record(asBC_SWORDARG0(ip), RawKind::Float64, true, weight);
            record(asBC_SWORDARG1(ip), RawKind::Float32, false, weight);
            break;
        case asBC_fTOi64:
        case asBC_fTOu64:
            record(asBC_SWORDARG0(ip), RawKind::Int64, true, weight);
            record(asBC_SWORDARG1(ip), RawKind::Float32, false, weight);
            break;
        case asBC_i64TOf:
        case asBC_u64TOf:
            record(asBC_SWORDARG0(ip), RawKind::Float32, false, weight);
            record(asBC_SWORDARG1(ip), RawKind::Int64, true, weight);
            break;

        default:
            break;
        }
    }

    // Detect any half-slot overlap: if a wide slot covers (off, off-1), exclude if either dword
    // is excluded or used by another slot.
    std::unordered_map<int32_t, int32_t> dwordOwner;
    for (const auto& [off, acc] : usage) {
        if (acc.kind == RawKind::Conflict) {
            excludeRange(off, acc.wide ? 2 : 1);
            continue;
        }
        auto claim = [&](int32_t d) {
            auto [it, inserted] = dwordOwner.emplace(d, off);
            if (!inserted && it->second != off) {
                excluded.insert(off);
                excluded.insert(it->second);
            }
        };
        claim(off);
        if (acc.wide) claim(off - 1);
    }

    std::vector<CachedLocalSlot> gpCandidates;
    std::vector<CachedLocalSlot> fpCandidates;

    for (const auto& [off, acc] : usage) {
        if (acc.kind == RawKind::Conflict || acc.kind == RawKind::None) continue;
        if (excluded.contains(off) || (acc.wide && excluded.contains(off - 1))) continue;
        if (acc.score < 2) continue;

        const SlotKind resolved = ResolveKind(acc.kind);
        if (resolved == SlotKind::Int32 || (budget.is64Bit && resolved == SlotKind::Int64)) {
            gpCandidates.push_back(CachedLocalSlot{.offset = off, .kind = resolved, .score = acc.score});
        } else if (budget.maxFpCached > 0 &&
                   (resolved == SlotKind::Float32 || resolved == SlotKind::Float64)) {
            fpCandidates.push_back(CachedLocalSlot{.offset = off, .kind = resolved, .score = acc.score});
        }
    }

    auto selectTop = [](std::vector<CachedLocalSlot>& cands, uint32_t limit) {
        std::ranges::sort(cands, [](const CachedLocalSlot& a, const CachedLocalSlot& b) {
            if (a.score != b.score) return a.score > b.score;
            return a.offset < b.offset;
        });
        if (cands.size() > limit) {
            cands.resize(limit);
        }
        std::ranges::sort(cands, {}, &CachedLocalSlot::offset);
    };

    selectTop(gpCandidates, budget.maxGpCached);
    selectTop(fpCandidates, budget.maxFpCached);

    out.gpSlots = std::move(gpCandidates);
    out.fpSlots = std::move(fpCandidates);
    out.enabled = !out.gpSlots.empty() || !out.fpSlots.empty();
}

} // namespace asjit::analysis
