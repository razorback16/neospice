cmake_minimum_required(VERSION 3.20)
project(neospice LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

# Round every floating-point operation as written: no fused multiply-add
# contraction. GCC defaults to -ffp-contract=fast, so on an FMA-capable
# default target (e.g. Ubuntu 26.04's x86-64-v3 GCC) results would depend on
# the build machine. The ngspice 47 reference is built with the same flag;
# see docs/ngspice47-reference.md.
if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
    add_compile_options(-ffp-contract=off)
endif()

if(NOT EMSCRIPTEN)
# OpenBLAS via pkg-config
find_package(PkgConfig REQUIRED)
if(APPLE)
    # Homebrew installs openblas as keg-only; add its pkg-config path
    execute_process(
        COMMAND brew --prefix openblas
        OUTPUT_VARIABLE _OPENBLAS_PREFIX
        OUTPUT_STRIP_TRAILING_WHITESPACE
        ERROR_QUIET
    )
    if(_OPENBLAS_PREFIX)
        set(ENV{PKG_CONFIG_PATH} "${_OPENBLAS_PREFIX}/lib/pkgconfig:$ENV{PKG_CONFIG_PATH}")
    endif()

endif()
pkg_check_modules(OPENBLAS REQUIRED IMPORTED_TARGET openblas)

endif()

# ngspice is only needed for comparison tests and benchmarks, not for the
# library, CLI, or Python bindings. Only resolve it when building tests.
if(EMSCRIPTEN)
    set(_NATIVE_DEFAULT OFF)
else()
    set(_NATIVE_DEFAULT ON)
endif()
option(NEOSPICE_BUILD_TESTS "Build tests" ${_NATIVE_DEFAULT})
if(EMSCRIPTEN AND NEOSPICE_BUILD_TESTS)
    message(FATAL_ERROR "Native ngspice comparison tests cannot run in a WASM build; use the browser smoke tests.")
endif()
if(NEOSPICE_BUILD_TESTS)
    # Prefer locally-built libngspice from scripts/build-libngspice-mac.sh
    set(_LOCAL_NGSPICE "${PROJECT_SOURCE_DIR}/third_party/libngspice")
    if(EXISTS "${_LOCAL_NGSPICE}/include/ngspice/sharedspice.h")
        file(STRINGS "${_LOCAL_NGSPICE}/lib/pkgconfig/ngspice.pc"
            _LOCAL_NGSPICE_VERSION REGEX "^Version:")
        if(NOT _LOCAL_NGSPICE_VERSION MATCHES "^Version:[ \t]*47[ \t]*$")
            message(FATAL_ERROR "Comparison tests require ngspice 47. Rebuild third_party/libngspice with scripts/build-libngspice-mac.sh.")
        endif()
        set(NGSPICE_FOUND TRUE)
        set(NGSPICE_INCLUDE_DIRS "${_LOCAL_NGSPICE}/include" CACHE PATH "ngspice include dirs")
        set(NGSPICE_LIBRARY_DIRS "${_LOCAL_NGSPICE}/lib" CACHE PATH "ngspice library dirs")
        set(NGSPICE_LIBRARIES "ngspice" CACHE STRING "ngspice libraries")
        list(APPEND CMAKE_BUILD_RPATH "${_LOCAL_NGSPICE}/lib")
    else()
        pkg_check_modules(NGSPICE REQUIRED ngspice=47)
    endif()
endif()

if(NOT EMSCRIPTEN)
# SLEEF
find_path(SLEEF_INCLUDE_DIR sleef.h REQUIRED)
find_library(SLEEF_LIBRARY NAMES sleef REQUIRED)

find_package(Threads REQUIRED)

# Optional OpenMP
find_package(OpenMP)

endif()

add_subdirectory(src)

if(NEOSPICE_BUILD_TESTS)
    enable_testing()
    add_subdirectory(tests)
endif()

option(NEOSPICE_BUILD_CLI "Build neospice CLI executable" ${_NATIVE_DEFAULT})
if(NEOSPICE_BUILD_CLI)
    add_executable(neospice cli/main.cpp)
    target_link_libraries(neospice PRIVATE neospice_lib)
    # test_analysis_raw_compare runs the CLI.
    if(TARGET neospice_tests)
        add_dependencies(neospice_tests neospice)
    endif()
endif()

# Python bindings (opt-in)
option(NEOSPICE_BUILD_PYTHON "Build Python bindings" OFF)
if(NEOSPICE_BUILD_PYTHON)
    set_target_properties(neospice_lib PROPERTIES POSITION_INDEPENDENT_CODE ON)
    foreach(_dev IN LISTS NEOSPICE_DEVICE_NAMES)
        set_target_properties(${_dev}_obj PROPERTIES POSITION_INDEPENDENT_CODE ON)
    endforeach()

    find_package(Python COMPONENTS Interpreter Development.Module REQUIRED)
    find_package(nanobind CONFIG REQUIRED)
    add_subdirectory(python)
endif()

option(NEOSPICE_BUILD_SWEEP_STRESS "Build standalone parallel sweep race-test harness" OFF)
if(NEOSPICE_BUILD_SWEEP_STRESS)
    add_executable(neospice_sweep_stress tests/stress/parallel_sweep.cpp)
    target_link_libraries(neospice_sweep_stress PRIVATE neospice_lib)
    add_executable(neospice_study_repro tests/stress/study_reproducibility.cpp)
    target_link_libraries(neospice_study_repro PRIVATE neospice_lib)
endif()

# libFuzzer targets (opt-in, Clang only). Instrument the library too, e.g.
# -DCMAKE_CXX_FLAGS="-fsanitize=fuzzer-no-link,address,undefined". See docs/fuzzing.md.
option(NEOSPICE_BUILD_FUZZERS "Build libFuzzer parser/simulator targets" OFF)
if(NEOSPICE_BUILD_FUZZERS)
    if(NOT CMAKE_CXX_COMPILER_ID MATCHES "Clang")
        message(FATAL_ERROR "NEOSPICE_BUILD_FUZZERS requires Clang (libFuzzer).")
    endif()
    foreach(_fuzzer fuzz_parse fuzz_op)
        add_executable(${_fuzzer} tests/fuzz/${_fuzzer}.cpp)
        target_link_libraries(${_fuzzer} PRIVATE neospice_lib)
        target_link_options(${_fuzzer} PRIVATE -fsanitize=fuzzer)
    endforeach()
endif()

option(NEOSPICE_BUILD_WASM "Build the WebAssembly JavaScript module" ${EMSCRIPTEN})
if(NEOSPICE_BUILD_WASM)
    if(NOT EMSCRIPTEN)
        message(FATAL_ERROR "Configure the WASM target with emcmake cmake.")
    endif()
    add_subdirectory(wasm)
endif()
