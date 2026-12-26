set(AS_ADDON_DIR "${CMAKE_SOURCE_DIR}/thirdparty/angelscript/sdk/add_on")

add_library(asjit_test_common STATIC
    common/test_host.cpp
    common/script_runner.cpp
    "${AS_ADDON_DIR}/scriptany/scriptany.cpp"
    "${AS_ADDON_DIR}/scriptarray/scriptarray.cpp"
    "${AS_ADDON_DIR}/scriptbuilder/scriptbuilder.cpp"
    "${AS_ADDON_DIR}/scriptdictionary/scriptdictionary.cpp"
    "${AS_ADDON_DIR}/scriptgrid/scriptgrid.cpp"
    "${AS_ADDON_DIR}/scripthandle/scripthandle.cpp"
    "${AS_ADDON_DIR}/scriptmath/scriptmath.cpp"
    "${AS_ADDON_DIR}/scriptstdstring/scriptstdstring.cpp"
    "${AS_ADDON_DIR}/weakref/weakref.cpp"
)

target_include_directories(asjit_test_common PUBLIC
    "${CMAKE_CURRENT_SOURCE_DIR}/common"
    "${CMAKE_SOURCE_DIR}/thirdparty/angelscript/sdk/angelscript/include"
    "${CMAKE_SOURCE_DIR}/thirdparty/angelscript/sdk/angelscript/source"
    "${AS_ADDON_DIR}/scriptany"
    "${AS_ADDON_DIR}/scriptarray"
    "${AS_ADDON_DIR}/scriptbuilder"
    "${AS_ADDON_DIR}/scriptdictionary"
    "${AS_ADDON_DIR}/scriptgrid"
    "${AS_ADDON_DIR}/scripthandle"
    "${AS_ADDON_DIR}/scriptmath"
    "${AS_ADDON_DIR}/scriptstdstring"
    "${AS_ADDON_DIR}/weakref"
)
target_link_libraries(asjit_test_common PUBLIC angelscript)
if(MSVC)
    target_compile_definitions(asjit_test_common PUBLIC _CRT_SECURE_NO_WARNINGS NOMINMAX)
endif()

function(asjit_copy_shared_dll target_name)
    if(WIN32 AND ASJIT_BUILD_SHARED)
        add_custom_command(TARGET ${target_name} POST_BUILD
            COMMAND ${CMAKE_COMMAND} -E copy_if_different
                $<TARGET_FILE:asjit>
                $<TARGET_FILE_DIR:${target_name}>
        )
    endif()
endfunction()

if(ASJIT_BUILD_TESTS)
    # 1. Smoke test
    add_executable(asjit_smoke_test unit/smoke_test.cpp)
    target_link_libraries(asjit_smoke_test PRIVATE asjit::asjit angelscript)
    target_include_directories(asjit_smoke_test PRIVATE
        "${CMAKE_SOURCE_DIR}/thirdparty/angelscript/sdk/angelscript/include"
    )
    asjit_copy_shared_dll(asjit_smoke_test)
    add_test(NAME smoke_test COMMAND asjit_smoke_test)

    # 2. CPU support test
    add_executable(asjit_cpu_support_test unit/cpu_support_test.cpp)
    target_link_libraries(asjit_cpu_support_test PRIVATE asjit::asjit angelscript)
    target_include_directories(asjit_cpu_support_test PRIVATE
        "${CMAKE_SOURCE_DIR}/thirdparty/angelscript/sdk/angelscript/include"
    )
    asjit_copy_shared_dll(asjit_cpu_support_test)
    add_test(NAME cpu_support_test COMMAND asjit_cpu_support_test)

    # 3. Hotspot & OSR unit test
    add_executable(asjit_hotspot_osr_test unit/hotspot_osr_test.cpp)
    target_link_libraries(asjit_hotspot_osr_test PRIVATE asjit::asjit asjit_test_common)
    asjit_copy_shared_dll(asjit_hotspot_osr_test)
    add_test(NAME hotspot_osr_test COMMAND asjit_hotspot_osr_test)

    # 4. Multithread concurrent tiered JIT test
    add_executable(asjit_multithread_test unit/multithread_test.cpp)
    target_link_libraries(asjit_multithread_test PRIVATE asjit::asjit asjit_test_common)
    asjit_copy_shared_dll(asjit_multithread_test)
    add_test(NAME multithread_test COMMAND asjit_multithread_test)

    # 5. C API ABI test
    add_executable(asjit_c_api_test unit/c_api_test.cpp)
    target_link_libraries(asjit_c_api_test PRIVATE asjit::asjit angelscript)
    target_include_directories(asjit_c_api_test PRIVATE
        "${CMAKE_SOURCE_DIR}/thirdparty/angelscript/sdk/angelscript/include"
    )
    asjit_copy_shared_dll(asjit_c_api_test)
    add_test(NAME c_api_test COMMAND asjit_c_api_test)

    # 6. Full consistency test suite across all 5 script domains (Interp vs Tiered/Eager/Baseline)
    add_executable(asjit_consistency_test consistency/consistency_runner.cpp)
    target_link_libraries(asjit_consistency_test PRIVATE asjit::asjit asjit_test_common)
    asjit_copy_shared_dll(asjit_consistency_test)
    add_test(NAME consistency_test
        COMMAND asjit_consistency_test "${CMAKE_CURRENT_SOURCE_DIR}/scripts"
    )
endif()

if(ASJIT_BUILD_BENCHMARKS)
    add_executable(asjit_bench
        benchmarks/bench_main.cpp
        benchmarks/bench_runner.cpp
        benchmarks/suite_micro.cpp
        benchmarks/suite_workload.cpp
        benchmarks/suite_hotspot.cpp
    )
    target_link_libraries(asjit_bench PRIVATE asjit::asjit asjit_test_common)
    target_include_directories(asjit_bench PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/benchmarks")
    asjit_copy_shared_dll(asjit_bench)
endif()
