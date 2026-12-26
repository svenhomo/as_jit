#pragma once

#include <asjit/config.hpp>
#include <asjit/export.hpp>

#include <memory>
#include <string>

class asIScriptEngine;

namespace asjit {

[[nodiscard]] ASJIT_API CpuSupport CheckCpuSupport(bool requireAvx2 = false) noexcept;

class ASJIT_API JitEngine {
public:
    ~JitEngine();
    JitEngine(JitEngine&&) noexcept;
    JitEngine& operator=(JitEngine&&) noexcept;

    JitEngine(const JitEngine&) = delete;
    JitEngine& operator=(const JitEngine&) = delete;

    [[nodiscard]] static std::unique_ptr<JitEngine> Create(
        asIScriptEngine& engine,
        JitConfig config = {},
        std::string* outError = nullptr);

    [[nodiscard]] const JitConfig& Config() const noexcept;
    [[nodiscard]] JitStats Stats() const noexcept;

private:
    struct Impl;
    explicit JitEngine(std::unique_ptr<Impl> impl) noexcept;

    std::unique_ptr<Impl> impl_;
};

} // namespace asjit
