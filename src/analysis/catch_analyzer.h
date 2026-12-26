#pragma once

#include "analysis/function_analysis.h"

class asCScriptFunction;

namespace asjit::analysis {

[[nodiscard]] bool AnalyzeCatches(asCScriptFunction* fn,
                                  const bc::DecodedFunction& decoded,
                                  CfgInfo& cfg,
                                  CatchMap& out);

} // namespace asjit::analysis
