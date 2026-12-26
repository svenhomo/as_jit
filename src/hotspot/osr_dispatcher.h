#pragma once

#include <angelscript.h>

namespace asjit::hotspot {

struct FunctionEntry;

// Global shared Tier 0 cold trampoline installed by NewFunction().
// Counts invocations / loop backedges with zero per-function machine code,
// and triggers OSR promotion to Tier 1 (or Tier 2 in EagerOpt mode).
void HotspotColdTrampoline(asSVMRegisters* regs, asPWORD jitArg);

// Called from Tier 1 baseline code when inline heatCounter crosses tier2Threshold.
// Compiles Tier 2 optimizing code, installs it safely, and immediately executes
// Tier 2 at `jitArg` (OSR). Returns non-zero so Tier 1 exits cleanly.
int OnTier1HotspotPromote(asSVMRegisters* regs, FunctionEntry* entry, asPWORD jitArg);

} // namespace asjit::hotspot
