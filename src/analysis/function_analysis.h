#pragma once

#include "bytecode/bc_decoder.h"

#include <cstdint>
#include <vector>

class asCObjectType;
class asCScriptFunction;
struct asSTryCatchInfo;

namespace asjit::analysis {

struct ArchBudget {
    uint32_t maxGpCached   = 8;
    uint32_t maxFpCached   = 0;
    uint32_t maxSimdFloatW = 4; // 4 (SSE2/NEON) or 8 (AVX2)
    uint32_t maxSimdDoubleW = 2; // 2 (SSE2/NEON) or 4 (AVX2)
    bool     is64Bit       = true;
    bool     enableSimd    = true;
    bool     enableAvx2    = false;
};

struct CfgInfo {
    std::vector<uint8_t>  needsLabel;
    std::vector<uint8_t>  isLoopHeader;
    std::vector<uint8_t>  isOsrPoint;
    std::vector<uint8_t>  isBackedge;
    std::vector<uint16_t> loopDepth;
    std::vector<uint32_t> callSiteInstrIndices; // CALLINTF & CallPtr sites for IC profiling
};

struct CatchMap {
    std::vector<int32_t>                 catchTarget;      // instruction index, or -1
    std::vector<const asSTryCatchInfo*>  catchInfo;
    std::vector<uint8_t>                 catchNeedsCleanup;
};

enum class SlotKind : uint8_t {
    None    = 0,
    Int32   = 1,
    Int64   = 2,
    Pointer = 3,
    Float32 = 4,
    Float64 = 5,
    Conflict = 6,
};

struct CachedLocalSlot {
    int32_t  offset = 0; // positive dword offset from fp (fp - offset*4)
    SlotKind kind   = SlotKind::None;
    uint32_t score  = 0;
};

struct LocalSlotPlan {
    bool enabled = false;
    std::vector<CachedLocalSlot> gpSlots; // sorted by offset
    std::vector<CachedLocalSlot> fpSlots; // sorted by offset

    [[nodiscard]] int32_t FindGpSlot(int32_t offset) const noexcept;
    [[nodiscard]] int32_t FindFpSlot(int32_t offset) const noexcept;
    [[nodiscard]] bool    IsOffsetCached(int32_t offset) const noexcept;
};

struct CmpBranchFusion {
    uint8_t branchDelta = 0; // 0 = not fused, 1 = cmp+jcc, 2 = cmp+tz/tnz+jcc
    bool    invert      = false;
    int8_t  fallValue   = 2; // 2 = dead on fallthrough; -1/0/1 = constant to write on fallthrough
};

struct SimdWindow {
    uint8_t    span        = 0; // total instructions consumed (0 = none)
    uint8_t    lanes       = 0; // 2, 4, or 8
    uint8_t    stride      = 1; // 1 or 2 (when interleaved with JitEntry)
    bool       isImmediate = false;
    bool       isDouble    = false;
    bool       descending  = true; // true if lane k is at firstOffset - k*elemDwords
    asEBCInstr op          = asBC_ADDf;
};

struct PeepholePlan {
    std::vector<CmpBranchFusion> cmpFusions;
    std::vector<uint8_t>         skipByCmpFusion;
    std::vector<uint8_t>         vrForwardSpan;
    std::vector<uint8_t>         vrForwardConsume;
    std::vector<uint8_t>         vrForwardDead;
    std::vector<uint8_t>         refCopySpan;
    std::vector<uint8_t>         refCopySkip;
    std::vector<SimdWindow>      simdWindows;
    bool                         hasSimdWindows = false;
};

struct SimpleFactoryInfo {
    asCObjectType*     objectType  = nullptr;
    asCScriptFunction* constructor = nullptr;
};

struct InlineBody {
    asCScriptFunction*             target       = nullptr;
    std::vector<const asDWORD*>    instructions;
    std::vector<int32_t>           indexOfOffset;
    std::vector<SimpleFactoryInfo> factories;
    std::vector<InlineBody>        nestedCalls;
    int32_t                        returnDwords = -1;
};

enum class CallSitePlanKind : uint8_t {
    Default = 0,
    SimpleFactory,
    SimpleAllocCtor,
    DirectInline,
    VirtualDevirtInline,
    VirtualDevirtDirect,
    IndirectDevirtInline,
    IndirectDevirtDirect,
    IndirectDevirtFastSys,
};

struct CallSitePlan {
    CallSitePlanKind   kind        = CallSitePlanKind::Default;
    asCScriptFunction* target      = nullptr;
    int32_t            virtualSlot = -1;
    SimpleFactoryInfo  factory;
    InlineBody         body;
};

struct InlinePlan {
    std::vector<CallSitePlan> sites; // parallel to decoded.instructions
};

struct FunctionAnalysis {
    asCScriptFunction*  function = nullptr;
    bc::DecodedFunction decoded;
    CfgInfo             cfg;
    CatchMap            catches;
    LocalSlotPlan       locals;
    PeepholePlan        peephole;
    InlinePlan          inlines;
    bool                inlineFieldMemory = true;
};

} // namespace asjit::analysis
