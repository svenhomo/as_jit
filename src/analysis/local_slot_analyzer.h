#pragma once

#include "analysis/function_analysis.h"

class asCScriptFunction;

namespace asjit::analysis {

void AnalyzeLocalSlots(asCScriptFunction* fn,
                       const bc::DecodedFunction& decoded,
                       const CfgInfo& cfg,
                       const PeepholePlan& peephole,
                       const ArchBudget& budget,
                       LocalSlotPlan& out);

} // namespace asjit::analysis
