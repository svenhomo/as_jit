set(AS_SDK_DIR "${CMAKE_SOURCE_DIR}/thirdparty/angelscript/sdk")

function(asjit_copy_runtime_dll target_name)
    if(WIN32 AND ASJIT_BUILD_SHARED)
        add_custom_command(TARGET ${target_name} POST_BUILD
            COMMAND ${CMAKE_COMMAND} -E copy_if_different
                    $<TARGET_FILE:asjit>
                    $<TARGET_FILE_DIR:${target_name}>)
    endif()
endfunction()

if(ASJIT_BUILD_TESTS)
    add_executable(asjit_smoke_test
        unit/smoke_test.cpp
    )
    target_include_directories(asjit_smoke_test PRIVATE
        ${AS_SDK_DIR}/angelscript/include
    )
    target_link_libraries(asjit_smoke_test PRIVATE asjit::asjit angelscript)
    if(UNIX AND NOT APPLE)
        target_link_libraries(asjit_smoke_test PRIVATE pthread dl)
    endif()
    asjit_copy_runtime_dll(asjit_smoke_test)
    add_test(NAME smoke_test COMMAND asjit_smoke_test)
endif()
