cmake_minimum_required(VERSION 3.24)
project(asjit VERSION 0.1.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

option(ASJIT_BUILD_SHARED     "Build asjit as a shared library" OFF)
option(ASJIT_BUILD_TESTS      "Build unit and consistency tests" ON)
option(ASJIT_BUILD_BENCHMARKS "Build benchmark runner (asjit_bench)" ON)
option(ASJIT_ENABLE_AVX2      "Require and enable AVX2 code generation on x86/x64" OFF)
option(ASJIT_FORCE_32BIT      "Force 32-bit x86 (-m32) build on 64-bit Unix hosts" OFF)
set(ASJIT_EXTERNAL_ANGELSCRIPT_DIR "" CACHE PATH
    "Path to an external AngelScript sdk/angelscript directory when the host compiles AngelScript itself")

if(ASJIT_FORCE_32BIT AND UNIX AND NOT APPLE)
    add_compile_options(-m32)
    add_link_options(-m32)
    set(CMAKE_SIZEOF_VOID_P 4)
endif()

# Detect target architecture cleanly across MSVC / GCC / Clang
set(ASJIT_TARGET_ARCH "")
if(MSVC)
    if(CMAKE_GENERATOR_PLATFORM)
        string(TOLOWER "${CMAKE_GENERATOR_PLATFORM}" _msvc_plat)
    elseif(CMAKE_VS_PLATFORM_NAME_DEFAULT)
        string(TOLOWER "${CMAKE_VS_PLATFORM_NAME_DEFAULT}" _msvc_plat)
    else()
        string(TOLOWER "${CMAKE_CXX_COMPILER_ARCHITECTURE_ID}" _msvc_plat)
    endif()
    if(_msvc_plat MATCHES "^(arm64|aarch64)$")
        set(ASJIT_TARGET_ARCH "arm64")
    elseif(CMAKE_SIZEOF_VOID_P EQUAL 8)
        set(ASJIT_TARGET_ARCH "x64")
    elseif(CMAKE_SIZEOF_VOID_P EQUAL 4)
        set(ASJIT_TARGET_ARCH "x86")
    endif()
else()
    string(TOLOWER "${CMAKE_SYSTEM_PROCESSOR}" _proc)
    if(ANDROID AND ANDROID_ABI)
        string(TOLOWER "${ANDROID_ABI}" _android_abi)
        if(_android_abi STREQUAL "arm64-v8a")
            set(ASJIT_TARGET_ARCH "arm64")
        elseif(_android_abi STREQUAL "x86_64")
            set(ASJIT_TARGET_ARCH "x64")
        elseif(_android_abi STREQUAL "x86")
            set(ASJIT_TARGET_ARCH "x86")
        endif()
    endif()
    if(NOT ASJIT_TARGET_ARCH)
        if(_proc MATCHES "^(aarch64|arm64)")
            set(ASJIT_TARGET_ARCH "arm64")
        elseif(_proc MATCHES "^(x86_64|amd64|i[3-6]86|x86)")
            if(CMAKE_SIZEOF_VOID_P EQUAL 8 AND NOT ASJIT_FORCE_32BIT)
                set(ASJIT_TARGET_ARCH "x64")
            else()
                set(ASJIT_TARGET_ARCH "x86")
            endif()
        endif()
    endif()
endif()

if(NOT ASJIT_TARGET_ARCH)
    message(FATAL_ERROR "Unsupported target architecture: processor='${CMAKE_SYSTEM_PROCESSOR}', sizeof(void*)=${CMAKE_SIZEOF_VOID_P}")
endif()

message(STATUS "[asjit] Target architecture: ${ASJIT_TARGET_ARCH} (shared=${ASJIT_BUILD_SHARED}, avx2=${ASJIT_ENABLE_AVX2})")

if(ASJIT_ENABLE_AVX2 AND ASJIT_TARGET_ARCH STREQUAL "arm64")
    message(FATAL_ERROR "ASJIT_ENABLE_AVX2 is only supported on x86/x64 targets")
endif()

# On Windows, Ninja shortens paths with spaces (e.g. "Program Files") to 8.3 names
# like CLANG_~1.EXE, stripping "++" from argv[0] so Clang falls back to C driver mode
# and omits libc++ when linking. Force C++ driver mode explicitly for C++ links.
if(ANDROID AND CMAKE_CXX_COMPILER_ID STREQUAL "Clang")
    add_link_options($<$<LINK_LANGUAGE:CXX>:--driver-mode=g++>)
endif()

set(CMAKE_POSITION_INDEPENDENT_CODE ON)

# ---- Third-party: AngelScript ----
if(ASJIT_EXTERNAL_ANGELSCRIPT_DIR)
    set(ASJIT_AS_INCLUDE_DIR "${ASJIT_EXTERNAL_ANGELSCRIPT_DIR}/include")
    set(ASJIT_AS_SOURCE_DIR  "${ASJIT_EXTERNAL_ANGELSCRIPT_DIR}/source")
    if(NOT EXISTS "${ASJIT_AS_INCLUDE_DIR}/angelscript.h" OR NOT EXISTS "${ASJIT_AS_SOURCE_DIR}/as_context.h")
        message(FATAL_ERROR
            "ASJIT_EXTERNAL_ANGELSCRIPT_DIR ('${ASJIT_EXTERNAL_ANGELSCRIPT_DIR}') must contain "
            "include/angelscript.h and source/as_context.h")
    endif()
else()
    set(AS_DISABLE_INSTALL ON CACHE BOOL "" FORCE)
    set(BUILD_SHARED_LIBS OFF CACHE BOOL "" FORCE)
    add_subdirectory(thirdparty/angelscript/sdk/angelscript/projects/cmake EXCLUDE_FROM_ALL)

    # Strip ANGELSCRIPT_EXPORT so AngelScript stays cleanly statically linked inside asjit
    get_target_property(_as_defs angelscript COMPILE_DEFINITIONS)
    if(_as_defs)
        list(REMOVE_ITEM _as_defs ANGELSCRIPT_EXPORT -DANGELSCRIPT_EXPORT)
        set_target_properties(angelscript PROPERTIES COMPILE_DEFINITIONS "${_as_defs}")
    endif()

    # Work around upstream AngelScript as_callfunc_x64_gcc.cpp CFI bug under Clang + -O*:
    # X64_CallFunction emits `.cfi_def_cfa_register r15` when __OPTIMIZE__ is defined,
    # which corrupts CFA when -fno-omit-frame-pointer is active (e.g. Android NDK x86_64)
    # and breaks C++ exception unwinding across host calls. Mirror GCC's optimize(0) here.
    if(CMAKE_CXX_COMPILER_ID MATCHES "Clang" AND ASJIT_TARGET_ARCH STREQUAL "x64" AND UNIX)
        set_source_files_properties(
            "${CMAKE_CURRENT_SOURCE_DIR}/thirdparty/angelscript/sdk/angelscript/source/as_callfunc_x64_gcc.cpp"
            TARGET_DIRECTORY angelscript
            PROPERTIES COMPILE_OPTIONS "-O0"
        )
    endif()

    set(ASJIT_AS_INCLUDE_DIR "${CMAKE_CURRENT_SOURCE_DIR}/thirdparty/angelscript/sdk/angelscript/include")
    set(ASJIT_AS_SOURCE_DIR  "${CMAKE_CURRENT_SOURCE_DIR}/thirdparty/angelscript/sdk/angelscript/source")
endif()

# ---- Third-party: AsmJit (latest upstream submodule) ----
set(ASMJIT_STATIC TRUE CACHE BOOL "" FORCE)
set(ASMJIT_NO_NATVIS TRUE CACHE BOOL "" FORCE)
set(ASMJIT_NO_INSTALL TRUE CACHE BOOL "" FORCE)
set(ASMJIT_NO_FOREIGN TRUE CACHE BOOL "" FORCE)
set(ASMJIT_NO_UJIT TRUE CACHE BOOL "" FORCE)
add_subdirectory(thirdparty/asmjit EXCLUDE_FROM_ALL)

# ---- Core asjit library ----
if(ASJIT_BUILD_SHARED)
    add_library(asjit SHARED)
    target_compile_definitions(asjit PUBLIC ASJIT_SHARED PRIVATE ASJIT_EXPORTS)
    set_target_properties(asjit PROPERTIES
        CXX_VISIBILITY_PRESET hidden
        VISIBILITY_INLINES_HIDDEN YES
    )
    if(UNIX AND NOT APPLE)
        target_link_options(asjit PRIVATE "LINKER:--exclude-libs,ALL")
    endif()
else()
    add_library(asjit STATIC)
endif()
add_library(asjit::asjit ALIAS asjit)

set(ASJIT_CORE_SOURCES
    src/api/cpu_support.cpp
    src/api/jit_engine.cpp
    src/api/c_api.cpp
    src/compiler/code_cache.cpp
    src/compiler/compile_pipeline.cpp
    src/compiler/jit_compiler_v2.cpp
    src/hotspot/function_registry.cpp
    src/hotspot/hotspot_policy.cpp
    src/hotspot/osr_dispatcher.cpp
    src/bytecode/bc_decoder.cpp
    src/bytecode/bc_helpers.cpp
    src/bytecode/helpers/stack_helpers.cpp
    src/bytecode/helpers/memory_helpers.cpp
    src/bytecode/helpers/comparison_helpers.cpp
    src/bytecode/helpers/numeric32_helpers.cpp
    src/bytecode/helpers/numeric64_helpers.cpp
    src/bytecode/helpers/float_helpers.cpp
    src/bytecode/helpers/power_helpers.cpp
    src/bytecode/helpers/object_helpers.cpp
    src/bytecode/helpers/runtime_helpers.cpp
    src/analysis/cfg_analyzer.cpp
    src/analysis/catch_analyzer.cpp
    src/analysis/local_slot_analyzer.cpp
    src/analysis/peephole_analyzer.cpp
    src/analysis/inline_planner.cpp
)

if(ASJIT_TARGET_ARCH STREQUAL "arm64")
    set(ASJIT_BACKEND_SOURCES
        src/codegen/arm64/a64_addr_helper.cpp
        src/codegen/arm64/a64_local_cache.cpp
        src/codegen/arm64/a64_control_flow.cpp
        src/codegen/arm64/a64_stack_mem.cpp
        src/codegen/arm64/a64_numeric.cpp
        src/codegen/arm64/a64_simd.cpp
        src/codegen/arm64/a64_objects.cpp
        src/codegen/arm64/a64_inline_body.cpp
        src/codegen/arm64/a64_calls.cpp
        src/codegen/arm64/a64_backend.cpp
    )
    target_compile_definitions(asjit PRIVATE ASJIT_ARCH_ARM64=1)
else()
    set(ASJIT_BACKEND_SOURCES
        src/codegen/x86/x86_local_cache.cpp
        src/codegen/x86/x86_control_flow.cpp
        src/codegen/x86/x86_stack_mem.cpp
        src/codegen/x86/x86_numeric.cpp
        src/codegen/x86/x86_simd.cpp
        src/codegen/x86/x86_objects.cpp
        src/codegen/x86/x86_inline_body.cpp
        src/codegen/x86/x86_calls.cpp
        src/codegen/x86/x86_backend.cpp
    )
    if(ASJIT_TARGET_ARCH STREQUAL "x64")
        target_compile_definitions(asjit PRIVATE ASJIT_ARCH_X64=1)
    else()
        target_compile_definitions(asjit PRIVATE ASJIT_ARCH_X86=1)
    endif()
endif()

target_sources(asjit PRIVATE ${ASJIT_CORE_SOURCES} ${ASJIT_BACKEND_SOURCES})

target_include_directories(asjit
    PUBLIC
        $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
        $<INSTALL_INTERFACE:include>
    PRIVATE
        ${CMAKE_CURRENT_SOURCE_DIR}/src
        ${ASJIT_AS_INCLUDE_DIR}
        ${ASJIT_AS_SOURCE_DIR}
)

target_compile_definitions(asjit PRIVATE
    ASMJIT_STATIC
    ASJIT_BUILD_AVX2=$<BOOL:${ASJIT_ENABLE_AVX2}>
)

if(MSVC)
    target_compile_options(asjit PRIVATE /W4 /permissive- /Zc:__cplusplus)
    target_compile_definitions(asjit PRIVATE _CRT_SECURE_NO_WARNINGS NOMINMAX)
elseif(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
    target_compile_options(asjit PRIVATE -Wall -Wextra -Wno-unused-parameter -fno-math-errno)
endif()

find_package(Threads REQUIRED)
if(ASJIT_EXTERNAL_ANGELSCRIPT_DIR)
    target_link_libraries(asjit PRIVATE asmjit::asmjit Threads::Threads)
else()
    target_link_libraries(asjit PRIVATE angelscript asmjit::asmjit Threads::Threads)
endif()
if(UNIX AND NOT APPLE)
    target_link_libraries(asjit PRIVATE ${CMAKE_DL_LIBS})
endif()

if(ASJIT_BUILD_TESTS OR ASJIT_BUILD_BENCHMARKS)
    enable_testing()
    add_subdirectory(tests)
endif()

include(GNUInstallDirs)
install(TARGETS asjit
    RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR}
    LIBRARY DESTINATION ${CMAKE_INSTALL_LIBDIR}
    ARCHIVE DESTINATION ${CMAKE_INSTALL_LIBDIR}
)
install(DIRECTORY include/ DESTINATION ${CMAKE_INSTALL_INCLUDEDIR})
