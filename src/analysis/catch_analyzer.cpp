#include "analysis/catch_analyzer.h"

#include <as_scriptfunction.h>

namespace asjit::analysis {

bool AnalyzeCatches(asCScriptFunction* fn,
                    const bc::DecodedFunction& decoded,
                    CfgInfo& cfg,
                    CatchMap& out) {
    const size_t n = decoded.instructions.size();
    out.catchTarget.assign(n, -1);
    out.catchInfo.assign(n, nullptr);
    out.catchNeedsCleanup.assign(n, 1);

    if (!fn || !fn->scriptData) {
        return true;
    }

    const auto& tryCatches = fn->scriptData->tryCatchInfo;
    const auto& objVars = fn->scriptData->objVariableInfo;
    if (tryCatches.GetLength() == 0) {
        return true;
    }

    for (size_t i = 0; i < n; ++i) {
        int32_t target = -1;
        const asSTryCatchInfo* infoPtr = nullptr;
        const uint32_t off = decoded.instructions[i].off;
        for (asUINT t = 0; t < tryCatches.GetLength(); ++t) {
            const asSTryCatchInfo& tc = tryCatches[t];
            if (off >= tc.tryPos && off < tc.catchPos) {
                if (tc.catchPos >= decoded.bytecode.size()) {
                    return false;
                }
                target = decoded.indexOfOffset[tc.catchPos];
                infoPtr = &tc;
            }
        }
        if (target >= 0 && infoPtr != nullptr) {
            out.catchTarget[i] = target;
            out.catchInfo[i] = infoPtr;
            bool needsCleanup = false;
            for (asUINT o = 0; o < objVars.GetLength(); ++o) {
                const asSObjectVariableInfo& ov = objVars[o];
                if (ov.programPos >= infoPtr->tryPos && ov.programPos < infoPtr->catchPos &&
                    (ov.option == asOBJ_INIT || ov.option == asOBJ_VARDECL)) {
                    needsCleanup = true;
                    break;
                }
            }
            out.catchNeedsCleanup[i] = needsCleanup ? 1 : 0;
            cfg.needsLabel[static_cast<size_t>(target)] = 1;
        }
    }
    return true;
}

} // namespace asjit::analysis
