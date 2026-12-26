#include "hotspot/function_registry.h"

#include <mutex>

namespace asjit::hotspot {

FunctionEntry* FunctionRegistry::Register(asCScriptFunction* fn, uint32_t entryCount) {
    std::unique_lock lock(mutex_);
    auto& slot = entries_[fn];
    if (!slot) {
        slot = std::make_unique<FunctionEntry>();
        slot->function = fn;
    }
    slot->entryCount = entryCount;
    return slot.get();
}

FunctionEntry* FunctionRegistry::Find(asCScriptFunction* fn) const noexcept {
    std::shared_lock lock(mutex_);
    const auto it = entries_.find(fn);
    return it != entries_.end() ? it->second.get() : nullptr;
}

std::unique_ptr<FunctionEntry> FunctionRegistry::Unregister(asCScriptFunction* fn) {
    std::unique_lock lock(mutex_);
    const auto it = entries_.find(fn);
    if (it == entries_.end()) {
        return nullptr;
    }
    auto owned = std::move(it->second);
    entries_.erase(it);
    return owned;
}

std::vector<std::unique_ptr<FunctionEntry>> FunctionRegistry::ClearAll() {
    std::unique_lock lock(mutex_);
    std::vector<std::unique_ptr<FunctionEntry>> all;
    all.reserve(entries_.size());
    for (auto& [fn, entry] : entries_) {
        all.push_back(std::move(entry));
    }
    entries_.clear();
    return all;
}

} // namespace asjit::hotspot
