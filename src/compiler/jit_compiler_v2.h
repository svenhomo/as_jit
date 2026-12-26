#pragma once

#include "compiler/code_cache.h"
#include "compiler/compile_pipeline.h"
#include "hotspot/function_registry.h"
#include "hotspot/hotspot_policy.h"

#include <angelscript.h>
#include <asjit/config.hpp>

class asCScriptFunction;

namespace asjit::compiler {

class JitCompilerV2 final : public asIJITCompilerV2 {
public:
    explicit JitCompilerV2(JitConfig config);
    ~JitCompilerV2() override;

    JitCompilerV2(const JitCompilerV2&) = delete;
    JitCompilerV2& operator=(const JitCompilerV2&) = delete;

    // asIJITCompilerV2 overrides
    void NewFunction(asIScriptFunction* scriptFunc) override;
    void CleanFunction(asIScriptFunction* scriptFunc, asJITFunction jitFunc) override;

    // Promotes `entry` to at least `targetTier` (thread-safe). Returns active function pointer.
    [[nodiscard]] asJITFunction PromoteFunction(hotspot::FunctionEntry* entry,
                                                hotspot::CompileTier targetTier);

    // Detaches all live script functions from JIT code before destruction.
    void DetachAllFunctions();

    [[nodiscard]] hotspot::FunctionRegistry& Registry() noexcept { return registry_; }
    [[nodiscard]] hotspot::HotspotPolicy&    Policy() noexcept { return policy_; }
    [[nodiscard]] const JitConfig&           Config() const noexcept { return policy_.Config(); }
    [[nodiscard]] JitStats                   Stats() const noexcept;

private:
    hotspot::HotspotPolicy    policy_;
    CodeCache                 codeCache_;
    hotspot::FunctionRegistry registry_;
    CompilePipeline           pipeline_;
};

} // namespace asjit::compiler
