#include "compiler/code_cache.h"

namespace asjit::compiler {

CodeCache::~CodeCache() {
    std::lock_guard lock(mutex_);
    for (const auto& [ptr, bytes] : allocSizes_) {
        if (ptr) {
            runtime_.release(ptr);
        }
    }
    allocSizes_.clear();
    totalCodeBytes_.store(0, std::memory_order_relaxed);
}

void CodeCache::TrackAllocation(void* fnPtr, size_t bytes) {
    if (!fnPtr) return;
    std::lock_guard lock(mutex_);
    allocSizes_[fnPtr] = bytes;
    totalCodeBytes_.fetch_add(bytes, std::memory_order_relaxed);
}

void CodeCache::ReleaseNow(void* fnPtr) {
    if (!fnPtr) return;
    std::lock_guard lock(mutex_);
    const auto it = allocSizes_.find(fnPtr);
    if (it != allocSizes_.end()) {
        runtime_.release(fnPtr);
        allocSizes_.erase(it);
    }
}

void CodeCache::ReleaseBatch(std::vector<void*>& retired) {
    if (retired.empty()) return;
    std::lock_guard lock(mutex_);
    for (void* ptr : retired) {
        if (!ptr) continue;
        const auto it = allocSizes_.find(ptr);
        if (it != allocSizes_.end()) {
            runtime_.release(ptr);
            allocSizes_.erase(it);
        }
    }
    retired.clear();
}

} // namespace asjit::compiler
