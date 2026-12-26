# asjit

A modern C++20, multi-architecture (x64, x86, ARM64) tiered hotspot JIT engine for AngelScript powered by AsmJit.

## Features

- **Architectures**: x64 (Win64 / SysV AMD64), x86 (Win32 / Linux i386), ARM64 (AArch64 AAPCS64).
- **Upstream Native**: Targets unmodified latest AngelScript (`asIJITCompilerV2`) and latest AsmJit (`x86::Compiler` / `a64::Compiler`).
- **3-Tier Hotspot JIT + OSR**:
  - **Tier 0**: Zero-codegen shared cold counter trampoline via `asBC_JitEntry`.
  - **Tier 1**: Fast linear baseline JIT with heat counters and inline cache (IC) target profiling.
  - **Tier 2**: Optimizing JIT with alias-safe typed local register caching, PGO devirtualization & module-wide inlining, compare-branch fusion, value-register forwarding, SSE2/AVX2/NEON SIMD vectorization, and mid-loop OSR promotion.
- **Clean C++20 API**: RAII `asjit::JitEngine` with designated-initializer `JitConfig`, structured `JitStats`, and an optional typed C ABI (`<asjit/c_api.h>`).

## Build

```bash
# Windows x64
cmake -S . -B build-win64 -A x64
cmake --build build-win64 --config Release
ctest --test-dir build-win64 -C Release --output-on-failure

# Windows x86
cmake -S . -B build-win32 -A Win32
cmake --build build-win32 --config Release
ctest --test-dir build-win32 -C Release --output-on-failure

# Linux x64 / ARM64
cmake -S . -B build-linux -DCMAKE_BUILD_TYPE=Release
cmake --build build-linux -j
ctest --test-dir build-linux --output-on-failure

# Linux x86 (multilib)
cmake -S . -B build-linux32 -DCMAKE_BUILD_TYPE=Release -DASJIT_FORCE_32BIT=ON
cmake --build build-linux32 -j
ctest --test-dir build-linux32 --output-on-failure
```

## Usage

```cpp
#include <angelscript.h>
#include <asjit.hpp>

asIScriptEngine* engine = asCreateScriptEngine();
auto jit = asjit::JitEngine::Create(*engine, asjit::JitConfig{
    .mode = asjit::CompileMode::Tiered,
    .tier1Threshold = 16,
    .tier2Threshold = 512,
});
// Build and run AngelScript modules normally.
jit.reset();
engine->Release();
```
