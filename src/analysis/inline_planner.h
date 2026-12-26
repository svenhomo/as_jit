#pragma once

#include "analysis/function_analysis.h"
#include "hotspot/profile_data.h"

#include <asjit/config.hpp>

class asCScriptEngine;
class asCScriptFunction;

namespace asjit::analysis {

void PlanInlinesAndDevirt(asCScriptEngine* engine,
                          asCScriptFunction* fn,
                          const bc::DecodedFunction& decoded,
                          const hotspot::ProfileSnapshot* profile,
                          const JitConfig& config,
                          InlinePlan& out);

} // namespace asjit::analysis
