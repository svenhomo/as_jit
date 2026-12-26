#include "analysis/cfg_analyzer.h"
#include "bytecode/bc_traits.h"

namespace asjit::analysis {

bool AnalyzeCfg(const bc::DecodedFunction& decoded, CfgInfo& out) {
    const size_t n = decoded.instructions.size();
    out.needsLabel.assign(n, 0);
    out.isLoopHeader.assign(n, 0);
    out.isOsrPoint.assign(n, 0);
    out.isBackedge.assign(n, 0);
    out.loopDepth.assign(n, 0);
    out.callSiteInstrIndices.clear();

    for (size_t i = 0; i < n; ++i) {
        const auto& inst = decoded.instructions[i];
        if (inst.op == asBC_JitEntry) {
            out.needsLabel[i] = 1;
        }
        if (inst.op == asBC_CALLINTF || inst.op == asBC_CallPtr) {
            out.callSiteInstrIndices.push_back(static_cast<uint32_t>(i));
        }
        if (!bc::IsAnyBranch(inst.op)) {
            continue;
        }
        const int32_t target = decoded.BranchTargetIndex(i);
        if (target < 0 || static_cast<size_t>(target) >= n) {
            return false;
        }
        out.needsLabel[static_cast<size_t>(target)] = 1;
        if (static_cast<size_t>(target) <= i) {
            out.isBackedge[i] = 1;
            out.isLoopHeader[static_cast<size_t>(target)] = 1;
            for (size_t k = static_cast<size_t>(target); k <= i; ++k) {
                if (out.loopDepth[k] < 16) {
                    out.loopDepth[k]++;
                }
            }
        }
    }

    // Mark the first JitEntry inside each loop [target, backedge] as an OSR point.
    // This covers both `for` loops (SUSPEND + JitEntry at header) and `while` loops
    // (CMP + Jcc + SUSPEND + JitEntry inside loop entry).
    for (size_t i = 0; i < n; ++i) {
        if (!out.isBackedge[i]) continue;
        const int32_t target = decoded.BranchTargetIndex(i);
        if (target < 0) continue;
        for (size_t k = static_cast<size_t>(target); k <= i; ++k) {
            if (decoded.instructions[k].op == asBC_JitEntry) {
                out.isOsrPoint[k] = 1;
                break;
            }
        }
    }
    return true;
}

} // namespace asjit::analysis
