cmake_minimum_required(VERSION 3.16)
project(vfy_verifier LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

find_path(Z3_INCLUDE_DIR z3++.h)
find_library(Z3_LIBRARY NAMES z3)
if(NOT Z3_INCLUDE_DIR OR NOT Z3_LIBRARY)
    message(FATAL_ERROR "Install Z3 development files (libz3-dev), or set Z3_INCLUDE_DIR and Z3_LIBRARY.")
endif()

add_library(vfy_core
    src/common/token.cpp
    src/lexer/Lexer.cpp
    src/integration/token_bridge.cpp
    src/parser/parser.cpp
    src/semantic/semantic_analyzer.cpp
    src/wp/wp_calculator.cpp
    src/verification/vc_generator.cpp
    src/sat/dpll.cpp
    src/z3/arithmetic_proof.cpp
    src/z3/boolean_cross_check.cpp
    src/z3/z3_translator.cpp
    src/z3/z3_adapter.cpp
    src/z3/result_processor.cpp
    src/verifier/verifier.cpp
)
target_include_directories(vfy_core PUBLIC include PRIVATE src src/lexer "${Z3_INCLUDE_DIR}")
target_link_libraries(vfy_core PRIVATE "${Z3_LIBRARY}")

if(EMSCRIPTEN)
    target_compile_options(vfy_core PRIVATE -fexceptions)
    add_executable(vfy_web web/bridge.cpp)
    target_compile_options(vfy_web PRIVATE -fexceptions)
    target_link_libraries(vfy_web PRIVATE vfy_core)
    target_link_options(vfy_web PRIVATE
        -fexceptions --bind --no-entry
        -sMODULARIZE=1 -sEXPORT_ES6=1 -sENVIRONMENT=web,worker,node
        -sALLOW_MEMORY_GROWTH=1 -sMAXIMUM_MEMORY=536870912
        -sSTACK_SIZE=8388608)
    set_target_properties(vfy_web PROPERTIES OUTPUT_NAME vfy SUFFIX ".mjs")
else()
    add_executable(vfy src/verifier/main.cpp)
    target_link_libraries(vfy PRIVATE vfy_core)
endif()

include(CTest)
if(BUILD_TESTING AND NOT EMSCRIPTEN)
    foreach(module lexer parser semantic wp vc_generator z3_result boolean_cross_check)
        add_executable(test_${module} tests/test_${module}.cpp)
        target_include_directories(test_${module} PRIVATE src/lexer)
        target_link_libraries(test_${module} PRIVATE vfy_core)
        # The original semantic tests use assert, including in Release builds.
        if(MSVC)
            target_compile_options(test_${module} PRIVATE /UNDEBUG)
        else()
            target_compile_options(test_${module} PRIVATE -UNDEBUG)
        endif()
        add_test(NAME ${module} COMMAND test_${module})
    endforeach()
    target_include_directories(test_boolean_cross_check PRIVATE src)

    file(MAKE_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/arithmetic-examples")
    add_test(NAME arithmetic_examples
        COMMAND "${CMAKE_COMMAND}" "-DVFY=$<TARGET_FILE:vfy>"
                "-DSAMPLES=${CMAKE_CURRENT_SOURCE_DIR}/samples"
                -P "${CMAKE_CURRENT_SOURCE_DIR}/tests/check_arithmetic_examples.cmake")
    set_tests_properties(arithmetic_examples PROPERTIES
        WORKING_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/arithmetic-examples")
endif()
