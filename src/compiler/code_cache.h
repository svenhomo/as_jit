#pragma once

#include <angelscript.h>
#include <asmjit/core.h>

#include <atomic>
#include <cstddef>
#include <mutex>
#include <unordered_map>
#include <vector>

namespace asjit::compiler {

class CodeCache {
public:
    CodeCache() = default;
    ~CodeCache();

    CodeCache(const CodeCache&) = delete;
    CodeCache& operator=(const CodeCache&) = delete;

    [[nodiscard]] asmjit::JitRuntime& Runtime() noexcept { return runtime_; }
    [[nodiscard]] const asmjit::JitRuntime& Runtime() const noexcept { return runtime_; }

    // Records allocated code size for an added JIT function pointer.
    void TrackAllocation(void* fnPtr, size_t bytes);

    // Releases a single JIT function pointer immediately (only when guaranteed unreachable).
    void ReleaseNow(void* fnPtr);

    // Releases a batch of retired code pointers (called on true function destruction or shutdown).
    void ReleaseBatch(std::vector<void*>& retired);

    [[nodiscard]] uint64_t TotalCodeBytes() const noexcept {
        return totalCodeBytes_.load(std::memory_order_relaxed);
    }

    std::mutex& RuntimeMutex() noexcept { return mutex_; }

private:
    asmjit::JitRuntime                  runtime_;
    mutable std::mutex                  mutex_;
    std::unordered_map<void*, size_t>   allocSizes_;
    std::atomic<uint64_t>               totalCodeBytes_{0};
};

} // namespace asjit::compiler
