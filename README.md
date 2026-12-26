# asjit

A modern C++20, multi-architecture (**x64**, **x86**, **ARM64**) tiered hotspot JIT engine for AngelScript powered by AsmJit.

## Features

- **Architectures**: x64 (Win64 / SysV AMD64), x86 (Win32 / Linux i386), ARM64 (AArch64 AAPCS64).
- **Upstream Native**: Targets unmodified latest AngelScript (`asIJITCompilerV2`) and latest AsmJit (`x86::Compiler` / `a64::Compiler`).
- **3-Tier Hotspot JIT + OSR**:
  - **Tier 0**: Zero-codegen shared cold counter trampoline via `asBC_JitEntry`.
  - **Tier 1**: Fast linear baseline JIT with heat counters and inline cache (IC) target profiling.
  - **Tier 2**: Optimizing JIT with alias-safe typed integer/FP local register caching, PGO devirtualization (`asBC_CALLINTF`, `asBC_CallPtr`, `asBC_CALLBND`) & module-wide inlining, compare-branch fusion, value-register forwarding, zero-overhead fast scalar system calls, SSE2/AVX2/NEON SIMD vectorization, and mid-loop OSR promotion (`for` & `while` loops).
- **Clean C++20 API**: RAII `asjit::JitEngine` with designated-initializer `JitConfig`, structured `JitStats`, and an optional typed C ABI (`<asjit/c_api.h>`).

## CMake Options

| Option | Default | Description |
|---|---|---|
| `ASJIT_BUILD_SHARED` | `ON` | Build `asjit` as a shared library (DLL/`.so`) or static library |
| `ASJIT_ENABLE_AVX2` | `OFF` | Enable AVX2 256-bit SIMD codegen on x86/x64 |
| `ASJIT_FORCE_32BIT` | `OFF` | Pass `-m32` on Linux GCC/Clang to build x86 target |
| `ASJIT_BUILD_TESTS` | `ON` | Build CTest unit & AngelScript consistency suite |
| `ASJIT_BUILD_BENCHMARK` | `ON` | Build the `asjit_bench` CLI benchmark tool |

## Build & Test

```bash
# Windows x64 (add -DASJIT_ENABLE_AVX2=ON for AVX2)
cmake -S . -B build-win64 -A x64
cmake --build build-win64 --config Release
ctest --test-dir build-win64 -C Release --output-on-failure

# Windows x86
cmake -S . -B build-win32 -A Win32
cmake --build build-win32 --config Release
ctest --test-dir build-win32 -C Release --output-on-failure

# Linux x64 / ARM64
cmake -S . -B build-linux -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build-linux
ctest --test-dir build-linux --output-on-failure

# Linux x86 (multilib)
cmake -S . -B build-linux32 -G Ninja -DCMAKE_BUILD_TYPE=Release -DASJIT_FORCE_32BIT=ON
cmake --build build-linux32
ctest --test-dir build-linux32 --output-on-failure
```

## Benchmarker (`asjit_bench`)

```bash
# Run all suites (micro + workload + hotspot) comparing Interpreter, Tiered, EagerOpt, Baseline
./asjit_bench --suite all --mode all --warmup 1 --repeat 5

# Filter benchmarks and export JSON/CSV
./asjit_bench --suite micro --filter simd --json simd.json --csv simd.csv

# Hotspot / OSR / PGO scenarios only
./asjit_bench --suite hotspot --mode interp,tiered,eager,baseline
```

## Verified 5-Platform Benchmark Summary (Tiered JIT vs Interpreter)

All 5 platforms pass **6/6 CTest suites** (unit tests + 229 cross-mode AngelScript consistency checks across 30 standalone scripts, step-by-step suspend/resume, module imports, and external shared classes).

| Platform | Micro Geomean | Workload Geomean | `osr_single_call_1e7` | `pgo_monomorphic_intf` (Tiered vs Eager) | `cold_200` CodeGen |
|---|---|---|---|---|---|
| **Windows x64** (MSVC 19.51, SSE2) | **4.93x** | **2.19x** | **5.40x** | **5.84x** vs 1.67x | `0.00 KB` |
| **Windows x64 AVX2** (MSVC 19.51) | **5.72x** (SIMD) | — | — | — | — |
| **Windows x86** (MSVC 19.51, Win32) | **4.59x** | **1.87x** | **5.37x** | **2.99x** vs 1.11x | `0.00 KB` |
| **Linux x64** (GCC 14.2, WSL2) | **4.73x** | **1.87x** | **3.59x** | **3.61x** vs 1.00x | `0.00 KB` |
| **Linux x86** (GCC 14.2 `-m32`, WSL2) | **3.43x** | **1.71x** | **3.33x** | **3.72x** vs 1.45x | `0.00 KB` |
| **Linux ARM64** (GCC 14.2, Cortex-A53 NEON) | **5.36x** | **2.10x** | **5.21x** | **3.97x** vs 1.37x | `0.00 KB` |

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
