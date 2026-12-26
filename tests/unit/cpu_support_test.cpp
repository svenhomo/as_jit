#include <asjit.hpp>
#include <angelscript.h>

#include <cstdio>
#include <string>

int main() {
    const auto cpu = asjit::CheckCpuSupport();
    const std::string archStr(asjit::ArchName(cpu.arch));
    std::printf("CPU: arch=%s sse2=%d avx2=%d neon=%d supported=%d\n",
                archStr.c_str(),
                int(cpu.hasSse2), int(cpu.hasAvx2), int(cpu.hasNeon), int(cpu.supported));

    if (!cpu.supported) {
        std::fprintf(stderr, "Expected supported CPU architecture\n");
        return 1;
    }

    asIScriptEngine* engine = asCreateScriptEngine(ANGELSCRIPT_VERSION);
    if (!engine) return 1;

    std::string err;
    auto jit = asjit::JitEngine::Create(*engine, asjit::JitConfig{.mode = asjit::CompileMode::Tiered}, &err);
    if (!jit) {
        std::fprintf(stderr, "JitEngine::Create failed: %s\n", err.c_str());
        engine->Release();
        return 1;
    }

    const auto st = jit->Stats();
    if (st.functionsRegistered != 0 || st.codeBytesAllocated != 0) {
        std::fprintf(stderr, "Expected zero initial stats\n");
        return 1;
    }

    jit.reset();
    engine->Release();
    std::printf("CPU SUPPORT TEST PASSED\n");
    return 0;
}
