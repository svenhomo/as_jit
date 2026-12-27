# asjit

A modern C++20, multi-architecture (**x64**, **x86**, **ARM64**) tiered hotspot JIT engine for AngelScript powered by AsmJit.

## Features

- **Architectures & Platforms**: x64 (Windows / Linux glibc / Linux-Bionic), x86 (Windows / Linux i386), ARM64 (Windows ARM64 / Linux glibc / Linux-Bionic `arm64-v8a`).
- **Upstream Native**: Targets unmodified latest AngelScript (`asIJITCompilerV2`) and latest AsmJit (`x86::Compiler` / `a64::Compiler`).
- **3-Tier Hotspot JIT + OSR**:
  - **Tier 0**: Zero-codegen shared cold counter trampoline via `asBC_JitEntry`.
  - **Tier 1**: Fast linear baseline JIT with heat counters and inline cache (IC) target profiling.
  - **Tier 2**: Optimizing JIT with alias-safe typed integer/FP local register caching, PGO devirtualization (`asBC_CALLINTF`, `asBC_CallPtr`, `asBC_CALLBND`) & module-wide inlining, compare-branch fusion, value-register forwarding, zero-overhead fast scalar system calls, SSE2/AVX2/NEON SIMD vectorization, and mid-loop OSR promotion (`for` & `while` loops).
- **Clean C++20 API**: RAII `asjit::JitEngine` with designated-initializer `JitConfig`, structured `JitStats`, and an optional typed C ABI (`<asjit/c_api.h>`).

## CMake Options

| Option | Default | Description |
|---|---|---|
| `ASJIT_BUILD_SHARED` | `OFF` | Build `asjit` as a shared library (DLL/`.so`) or static library |
| `ASJIT_ENABLE_AVX2` | `OFF` | Enable AVX2 256-bit SIMD codegen on x86/x64 |
| `ASJIT_FORCE_32BIT` | `OFF` | Pass `-m32` on Linux GCC/Clang to build x86 target |
| `ASJIT_BUILD_TESTS` | `ON` | Build CTest unit & AngelScript consistency suite |
| `ASJIT_BUILD_BENCHMARKS` | `ON` | Build the `asjit_bench` CLI benchmark tool |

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

# Linux-Bionic / Android NDK (x86_64 & arm64-v8a / ARMv8)
# (Add -DASJIT_BUILD_SHARED=ON -DANDROID_STL=c++_shared when building libasjit.so)
cmake -S . -B build-bionic-x64 -G Ninja \
  -DCMAKE_TOOLCHAIN_FILE="$ANDROID_NDK_HOME/build/cmake/android.toolchain.cmake" \
  -DANDROID_ABI=x86_64 -DANDROID_PLATFORM=android-24 -DCMAKE_BUILD_TYPE=Release
cmake --build build-bionic-x64

cmake -S . -B build-bionic-arm64 -G Ninja \
  -DCMAKE_TOOLCHAIN_FILE="$ANDROID_NDK_HOME/build/cmake/android.toolchain.cmake" \
  -DANDROID_ABI=arm64-v8a -DANDROID_PLATFORM=android-24 -DCMAKE_BUILD_TYPE=Release
cmake --build build-bionic-arm64
```

## Benchmarker (`asjit_bench`)

```bash
# Run all suites (micro + workload + hotspot) comparing Interpreter, Baseline, Tiered, and EagerOpt
./asjit_bench --suite all --rounds 3 --scripts-dir tests/benchmarks/scripts

# Filter specific microbenchmarks
./asjit_bench --suite micro --filter simd --scripts-dir tests/benchmarks/scripts

# Hotspot / OSR / PGO scenarios only
./asjit_bench --suite hotspot --scripts-dir tests/benchmarks/scripts
```

## Verified 8-Platform CI Benchmark Summary (`Tiered` vs Interpreter)

All 8 platforms build with **0 warnings** and pass **6/6 native CTest suites** on GitHub Actions (488 cross-mode AngelScript consistency checks across 36 scripts, step suspend/resume, abort, interleaved coroutines, C++ host exceptions, dynamic `CALLBND` rebind, bytecode save/load, engine property matrix, and **199 / 199 = 100.0%** active AngelScript bytecode opcode coverage).

Measured on native CI hardware (`asjit_bench --suite all --rounds 3`, no QEMU):

| Platform | Micro (13)<br>Geomean / Total | Workload (6)<br>Geomean / Total | `osr_single_call` | `pgo_monomorphic_intf`<br>(Tiered vs Eager) | `cold_200` CodeGen |
|---|---|---|---|---|---|
| **Linux x64** (`ubuntu-latest`, GCC) | **7.43x** / 7.91x | **3.26x** / 3.28x | **6.89x** | **9.02x** vs 1.33x | `0.00 KB` |
| **Linux x86** (`ubuntu-latest`, GCC `-m32`) | **6.54x** / 5.74x | **2.72x** / 2.74x | **6.68x** | **10.91x** vs 1.31x | `0.00 KB` |
| **Linux ARM64** (`ubuntu-24.04-arm`, GCC) | **4.08x** / 3.86x | **2.29x** / 2.19x | **8.18x** | **7.67x** vs 1.63x | `0.00 KB` |
| **Linux-Bionic x86_64** (Android NDK, KVM) | **13.18x** / 15.70x | **2.83x** / 3.01x | **7.36x** | **5.67x** vs 2.82x | `0.00 KB` |
| **Linux-Bionic arm64-v8a** (Android NDK, native ARM64) | **4.84x** / 4.70x | **2.19x** / 2.03x | **8.98x** | **7.53x** vs 1.50x | `0.00 KB` |
| **Windows x64** (`windows-latest`, MSVC) | **6.47x** / 6.26x | **2.72x** / 2.49x | **9.65x** | **9.89x** vs 1.40x | `0.00 KB` |
| **Windows x86** (`windows-latest`, MSVC) | **8.38x** / 7.57x | **4.03x** / 3.76x | **15.27x** | **15.64x** vs 1.83x | `0.00 KB` |
| **Windows ARM64** (`windows-11-arm`, MSVC) | **7.33x** / 7.61x | **2.42x** / 2.14x | **15.04x** | **7.52x** vs 1.37x | `0.00 KB` |

## Configuration & Embedding Guide

When embedding `asjit` into another `.so`/`.dll` (either statically or dynamically), always configure JIT behavior **per `asIScriptEngine` instance at runtime** via `asjit::JitConfig` (C++ API) or `asjit_config` (C ABI). Avoid compile-time switches or process-global flags so multiple engines or host `.so` modules in the same process remain isolated.

### Compilation Modes (Enabling / Disabling Hotspot Optimization)

| Mode (C++ / C) | Hotspot Optimization | Behavior & Recommended Use Case |
|---|---|---|
| `CompileMode::Tiered` / `ASJIT_MODE_TIERED` *(default)* | **Enabled** (Tier 0 -> Tier 1 -> Tier 2 + OSR + PGO) | Cold functions stay at Tier 0 (0 KB codegen); hot functions and loops promote on demand with PGO devirtualization. **Recommended default** for general workloads, cold-start heavy scripts, and OOP/callback-heavy code. |
| `CompileMode::EagerOpt` / `ASJIT_MODE_EAGER_OPT` | **Disabled** (Full Tier 2 at `Build()`) | Compiles 100% of functions directly to Tier 2 during module build with no Tier 1 profiling (no runtime PGO devirtualization). Best when scripts are compiled once, run long, and rarely use dynamic interface/funcptr dispatch. |
| `CompileMode::BaselineOnly` / `ASJIT_MODE_BASELINE_ONLY` | **Disabled** (Full Tier 1 at `Build()`) | Compiles 100% of functions directly to fast baseline JIT with minimal compile latency and no Tier 2 optimization/OSR/PGO. |
| *(Do not call `Create` / `asjit_create_engine`)* | **JIT Off** (Interpreter only) | Pure AngelScript interpreter fallback with zero overhead. |

### Full Configuration Options (`JitConfig` / `asjit_config`)

| C++ Field (`asjit::JitConfig`) | C Field (`asjit_config`) | Default | Description |
|---|---|---|---|
| `mode` | `mode` | `Tiered` | Compilation strategy (`Tiered`, `EagerOpt`, `BaselineOnly`). |
| `tier1Threshold` | `tier1_threshold` | `16` | Heat score required to promote Tier 0 -> Tier 1 (used in `Tiered`). |
| `tier2Threshold` | `tier2_threshold` | `512` | Heat score required to promote Tier 1 -> Tier 2 (used in `Tiered`). |
| `callWeight` | `call_weight` | `4` | Heat added per function entry (`jitArg == 1`). |
| `backedgeWeight` | `backedge_weight` | `1` | Heat added per loop backedge (`jitArg > 1`). |
| `enableOsr` | `enable_osr` | `true` / `1` | Enable mid-loop On-Stack Replacement promotion inside long-running loops. |
| `enablePgoDevirt` | `enable_pgo_devirt` | `true` / `1` | Enable PGO monomorphic devirtualization (`CALLINTF`, `CallPtr`) in Tier 2. |
| `enableInlining` | `enable_inlining` | `true` / `1` | Enable small script function, simple constructor, and simple factory inlining in Tier 2. |
| `enableSimd` | `enable_simd` | `true` / `1` | Enable packed SSE2/AVX2/NEON SIMD vectorization in Tier 2. |
| `enableAvx2` | `enable_avx2` | `false` / `0` | Require and emit AVX2 256-bit instructions on x86/x64 (requires `-DASJIT_ENABLE_AVX2=ON` and CPU support). |
| — | `struct_size` | `sizeof(asjit_config)` | C ABI struct size guard; initialized automatically by `asjit_default_config()`. |

### C++20 API Usage (Recommended When Statically Linked Into the Same `.so`)

```cpp
#include <angelscript.h>
#include <asjit.hpp>
#include <string>

asIScriptEngine* engine = asCreateScriptEngine();

const bool enableHotspot = true; // e.g., read from host .so config / env var
asjit::JitConfig cfg{};
cfg.mode            = enableHotspot ? asjit::CompileMode::Tiered
                                    : asjit::CompileMode::EagerOpt;
cfg.tier1Threshold  = 16;
cfg.tier2Threshold  = 512;
cfg.enableOsr       = enableHotspot;
cfg.enablePgoDevirt = enableHotspot;

std::string err;
auto jit = asjit::JitEngine::Create(*engine, cfg, &err);
// Build and execute AngelScript modules normally...

// Always destroy JitEngine before releasing asIScriptEngine.
jit.reset();
engine->ShutDownAndRelease();
```

### C ABI Usage (Recommended Across Shared `.so` / `.dll` Boundaries)

When `asjit` is loaded as a separate `.so`/`.dll` or consumed by a host `.so` built with a different compiler/STL, prefer `<asjit/c_api.h>` to keep the ABI strictly C-compatible:

```c
#include <asjit/c_api.h>

asjit_config cfg;
asjit_default_config(&cfg); // fills struct_size and default Tiered settings

// Switch hotspot optimization at runtime per engine instance:
cfg.mode              = use_hotspot ? ASJIT_MODE_TIERED : ASJIT_MODE_EAGER_OPT;
cfg.enable_osr        = use_hotspot ? 1 : 0;
cfg.enable_pgo_devirt = use_hotspot ? 1 : 0;

asjit_engine* jit = asjit_create_engine(as_engine, &cfg);
// Build and execute AngelScript modules...

// Optional runtime telemetry:
asjit_stats stats;
if (jit && asjit_get_stats(jit, &stats)) {
    // inspect stats.tier1_compiles, stats.tier2_compiles, stats.code_bytes_allocated, etc.
}

// Always destroy asjit_engine before releasing asIScriptEngine.
asjit_destroy_engine(jit);
```

### Notes for Embedding Into Another `.so`

1. **Runtime Override Pattern**: Have your host `.so` read its own config file or a host-namespaced environment variable (e.g., `MYPLUGIN_JIT_MODE=tiered|eager|baseline|off`) and map it to `JitConfig` / `asjit_config` before creating the engine—skip calling `Create` / `asjit_create_engine` for `"off"`.
2. **Symbol Visibility**: When statically linking `libasjit.a` into a host `.so` on Linux, link the host `.so` with `-Wl,--exclude-libs,ALL` (or a version script) so internal `asjit` / `asmjit` symbols do not leak into the process global symbol table.
3. **Single AngelScript Instance**: Ensure `asjit` and the host `.so` agree on the exact same AngelScript version, compile flags, and linkage (avoid linking two separate copies of AngelScript into the same process boundary).
4. **Destruction Order**: Always destroy `asjit::JitEngine` (`jit.reset()` or `asjit_destroy_engine(jit)`) **before** calling `engine->ShutDownAndRelease()` / `engine->Release()`.
5. **Pre-compiled Bytecode (`SaveByteCode` / `LoadByteCode`)**: If loading saved bytecode into a JIT-enabled engine, enable `engine->SetEngineProperty(asEP_INCLUDE_JIT_INSTRUCTIONS, 1)` on the engine that saves the bytecode so `asBC_JitEntry` instructions are preserved.

## License

`asjit` is licensed under the **GNU General Public License v3.0 or later** (`SPDX-License-Identifier: GPL-3.0-or-later`). See [LICENSE](LICENSE) for the full license text.

### Third-Party Dependencies

Upstream libraries included as Git submodules under `thirdparty/` retain their own original upstream licenses:

- **AngelScript** (`thirdparty/angelscript`): `Zlib` License — see `thirdparty/angelscript/LICENSE.md`
- **AsmJit** (`thirdparty/asmjit`): `Zlib` License — see `thirdparty/asmjit/LICENSE.md`
