#pragma once

#include "hotspot/profile_data.h"

#include <memory>
#include <shared_mutex>
#include <unordered_map>
#include <vector>

class asCScriptFunction;

namespace asjit::hotspot {

class FunctionRegistry {
public:
    FunctionRegistry() = default;
    ~FunctionRegistry() = default;

    FunctionRegistry(const FunctionRegistry&) = delete;
    FunctionRegistry& operator=(const FunctionRegistry&) = delete;

    [[nodiscard]] FunctionEntry* Register(asCScriptFunction* fn, uint32_t entryCount);
    [[nodiscard]] FunctionEntry* Find(asCScriptFunction* fn) const noexcept;
    [[nodiscard]] std::unique_ptr<FunctionEntry> Unregister(asCScriptFunction* fn);
    [[nodiscard]] std::vector<std::unique_ptr<FunctionEntry>> ClearAll();

private:
    mutable std::shared_mutex mutex_;
    std::unordered_map<asCScriptFunction*, std::unique_ptr<FunctionEntry>> entries_;
};

} // namespace asjit::hotspot
