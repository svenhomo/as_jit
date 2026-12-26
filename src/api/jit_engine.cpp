#include <asjit/jit_engine.hpp>

#include "api/cpu_support.h"
#include "compiler/jit_compiler_v2.h"

#include <angelscript.h>

namespace asjit {

struct JitEngine::Impl {
    asIScriptEngine*                         engine = nullptr;
    std::unique_ptr<compiler::JitCompilerV2> compiler;

    Impl(asIScriptEngine& eng, JitConfig config)
        : engine(&eng),
          compiler(std::make_unique<compiler::JitCompilerV2>(config)) {
        engine->AddRef();
    }

    ~Impl() {
        if (compiler) {
            compiler->DetachAllFunctions();
        }
        if (engine) {
            // Reset interface version to 1 after detaching all jitFunction pointers:
            // upstream AngelScript invokes jitCompiler->CleanFunction unconditionally when
            // jitInterfaceVersion == 2 even if jitFunction == nullptr.
            engine->SetEngineProperty(asEP_JIT_INTERFACE_VERSION, 1);
            engine->SetJITCompiler(nullptr);
            compiler.reset();
            engine->Release();
            engine = nullptr;
        }
    }

    bool Bind() {
        if (engine->SetEngineProperty(asEP_INCLUDE_JIT_INSTRUCTIONS, 1) < 0) {
            return false;
        }
        if (engine->SetEngineProperty(asEP_JIT_INTERFACE_VERSION, 2) < 0) {
            return false;
        }
        return engine->SetJITCompiler(compiler.get()) >= 0;
    }
};

JitEngine::JitEngine(Impl* impl) noexcept
    : impl_(impl) {}

JitEngine::~JitEngine() {
    delete impl_;
}

JitEngine::JitEngine(JitEngine&& other) noexcept
    : impl_(other.impl_) {
    other.impl_ = nullptr;
}

JitEngine& JitEngine::operator=(JitEngine&& other) noexcept {
    if (this != &other) {
        delete impl_;
        impl_ = other.impl_;
        other.impl_ = nullptr;
    }
    return *this;
}

std::unique_ptr<JitEngine> JitEngine::Create(asIScriptEngine& engine,
                                             JitConfig config,
                                             std::string* outError) {
#if defined(ASJIT_BUILD_AVX2) && ASJIT_BUILD_AVX2
    config.enableAvx2 = true;
#endif
    const CpuSupport cpu = CheckCpuSupport(config.enableAvx2);
    if (!cpu.supported) {
        if (outError) *outError = std::string(cpu.error);
        return nullptr;
    }

    try {
        auto impl = std::make_unique<Impl>(engine, config);
        if (!impl->Bind()) {
            if (outError) *outError = "Failed to bind asIJITCompilerV2 to AngelScript engine";
            return nullptr;
        }
        return std::unique_ptr<JitEngine>(new JitEngine(impl.release()));
    } catch (...) {
        if (outError) *outError = "Unexpected exception while initializing asjit::JitEngine";
        return nullptr;
    }
}

const JitConfig& JitEngine::Config() const noexcept {
    return impl_->compiler->Config();
}

JitStats JitEngine::Stats() const noexcept {
    return impl_->compiler->Stats();
}

} // namespace asjit
