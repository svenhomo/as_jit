#pragma once

#include "analysis/function_analysis.h"

namespace asjit::analysis {

[[nodiscard]] bool AnalyzePeepholes(const bc::DecodedFunction& decoded,
                                    const CfgInfo& cfg,
                                    const ArchBudget& budget,
                                    bool inlineFieldMemory,
                                    PeepholePlan& out);

} // namespace asjit::analysis
