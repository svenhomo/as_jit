#pragma once

#include "analysis/function_analysis.h"

namespace asjit::analysis {

[[nodiscard]] bool AnalyzeCfg(const bc::DecodedFunction& decoded, CfgInfo& out);

} // namespace asjit::analysis
