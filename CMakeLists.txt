cmake_minimum_required(VERSION 3.25)
project(omp-index VERSION 2.0.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)
set(CMAKE_POLICY_VERSION_MINIMUM 3.5)

option(OMP_INDEX_BUILD_COMPONENT "Build the Windows/Linux x86 open.mp component" ON)
option(OMP_INDEX_BUILD_TESTS "Build and run standalone core tests" ON)
option(OMP_INDEX_BUILD_PAWN_TESTS "Build Pawn boundary tests using the pinned AMX headers" ${OMP_INDEX_BUILD_COMPONENT})
option(OMP_INDEX_BUILD_BENCHMARKS "Build the storage comparison benchmark" OFF)
option(OMP_INDEX_BUILD_FUZZERS "Build Clang libFuzzer targets" OFF)
option(OMP_INDEX_SANITIZERS "Enable Linux AddressSanitizer and UndefinedBehaviorSanitizer" OFF)

if(OMP_INDEX_BUILD_COMPONENT)
    include(CheckCXXSourceCompiles)
    check_cxx_source_compiles("#if !defined(__i386__) && !defined(_M_IX86)\n#error x86 required\n#endif\nint main() {}" OMP_INDEX_TARGET_IS_X86)
    if(NOT OMP_INDEX_TARGET_IS_X86 OR NOT (WIN32 OR CMAKE_SYSTEM_NAME STREQUAL "Linux"))
        message(FATAL_ERROR "The component targets Windows and Linux x86. Use -A Win32 or Linux -m32, or set OMP_INDEX_BUILD_COMPONENT=OFF for the standalone engine.")
    endif()
endif()
if(OMP_INDEX_BUILD_FUZZERS AND (NOT OMP_INDEX_SANITIZERS OR NOT CMAKE_CXX_COMPILER_ID MATCHES "Clang"))
    message(FATAL_ERROR "Fuzzers require Clang and OMP_INDEX_SANITIZERS=ON.")
endif()
if(OMP_INDEX_SANITIZERS AND (NOT CMAKE_SYSTEM_NAME STREQUAL "Linux" OR NOT CMAKE_CXX_COMPILER_ID MATCHES "Clang|GNU"))
    message(FATAL_ERROR "This sanitizer configuration requires Linux GCC or Clang.")
endif()

if(MSVC)
    set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
endif()

function(omp_index_target target)
    if(MSVC)
        target_compile_options(${target} PRIVATE /W4 /permissive- /Zc:__cplusplus)
        target_compile_definitions(${target} PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
    else()
        target_compile_options(${target} PRIVATE -Wall -Wextra -Wpedantic -Wconversion -Wshadow)
    endif()
    if(OMP_INDEX_SANITIZERS)
        target_compile_options(${target} PRIVATE -fsanitize=address,undefined -fno-omit-frame-pointer)
        target_link_options(${target} PRIVATE -fsanitize=address,undefined)
    endif()
endfunction()

include(cmake/Dependencies.cmake)
set(OMP_INDEX_SOURCE_COMMIT "" CACHE STRING "Bind candidate metadata to a clean Git revision")
if(OMP_INDEX_SOURCE_COMMIT)
    string(LENGTH "${OMP_INDEX_SOURCE_COMMIT}" source_commit_length)
    if(NOT source_commit_length EQUAL 40 OR NOT OMP_INDEX_SOURCE_COMMIT MATCHES "^[0-9a-f]+$")
        message(FATAL_ERROR "OMP_INDEX_SOURCE_COMMIT must be a full lowercase Git commit ID")
    endif()
    find_package(Git REQUIRED)
    execute_process(
        COMMAND "${GIT_EXECUTABLE}" rev-parse HEAD
        WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}"
        OUTPUT_VARIABLE checked_out_commit
        OUTPUT_STRIP_TRAILING_WHITESPACE
        COMMAND_ERROR_IS_FATAL ANY)
    execute_process(
        COMMAND "${GIT_EXECUTABLE}" status --porcelain=v1 --untracked-files=normal
        WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}"
        OUTPUT_VARIABLE source_changes
        OUTPUT_STRIP_TRAILING_WHITESPACE
        COMMAND_ERROR_IS_FATAL ANY)
    if(NOT checked_out_commit STREQUAL OMP_INDEX_SOURCE_COMMIT OR source_changes)
        message(FATAL_ERROR "Candidate provenance requires the exact requested commit and a clean checkout")
    endif()
endif()
configure_file(cmake/version.hpp.in generated/omp_index/version.hpp @ONLY)
configure_file(cmake/build-info.json.in build-info.json @ONLY)

set(omp_index_core_sources src/core/index.cpp src/core/groups.cpp src/core/registry.cpp)
add_library(omp_index_core STATIC ${omp_index_core_sources})
add_library(omp_index::core ALIAS omp_index_core)
target_include_directories(omp_index_core PUBLIC src "${CMAKE_CURRENT_BINARY_DIR}/generated")
set_target_properties(omp_index_core PROPERTIES
    POSITION_INDEPENDENT_CODE ON
    CXX_VISIBILITY_PRESET hidden
    VISIBILITY_INLINES_HIDDEN ON)
omp_index_target(omp_index_core)

if(OMP_INDEX_BUILD_COMPONENT OR OMP_INDEX_BUILD_PAWN_TESTS)
    add_library(omp_index_pawn_headers INTERFACE)
    target_include_directories(omp_index_pawn_headers SYSTEM INTERFACE "${pawn_SOURCE_DIR}/source")
    target_compile_definitions(omp_index_pawn_headers INTERFACE PAWN_CELL_SIZE=32 HAVE_STDINT_H=1)
    if(WIN32)
        target_compile_definitions(omp_index_pawn_headers INTERFACE HAVE_ALLOCA_H=0)
    else()
        target_include_directories(omp_index_pawn_headers SYSTEM INTERFACE "${pawn_SOURCE_DIR}/source/linux")
    endif()
endif()

if(OMP_INDEX_BUILD_COMPONENT)
    add_subdirectory("${omp_sdk_SOURCE_DIR}" "${omp_sdk_BINARY_DIR}" EXCLUDE_FROM_ALL SYSTEM)
    add_library(omp-index MODULE src/component.cpp src/pawn/pawn_bridge.cpp)
    target_link_libraries(omp-index PRIVATE omp_index_core omp_index_pawn_headers OMP-SDK)
    set_target_properties(omp-index PROPERTIES
        OUTPUT_NAME "Index"
        PREFIX ""
        CXX_VISIBILITY_PRESET hidden
        VISIBILITY_INLINES_HIDDEN ON
    )
    if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
        target_link_options(omp-index PRIVATE -Wl,--no-undefined)
    endif()
    omp_index_target(omp-index)
    install(TARGETS omp-index LIBRARY DESTINATION components RUNTIME DESTINATION components)
    install(FILES include/omp_index.inc DESTINATION include)
    install(FILES LICENSE README.md "${CMAKE_CURRENT_BINARY_DIR}/build-info.json" DESTINATION .)
    install(DIRECTORY docs/ DESTINATION docs)
    install(DIRECTORY examples/ DESTINATION examples)
    install(FILES "${omp_sdk_SOURCE_DIR}/LICENSE.md" DESTINATION licenses/open.mp-sdk)
    install(FILES "${pawn_SOURCE_DIR}/license.txt" DESTINATION licenses/compiler)
    install(FILES "${glm_SOURCE_DIR}/copying.txt" DESTINATION licenses/glm)
    install(FILES "${robin_hood_hashing_SOURCE_DIR}/LICENSE" DESTINATION licenses/robin-hood-hashing)
    install(FILES "${span_lite_SOURCE_DIR}/LICENSE.txt" DESTINATION licenses/span-lite)
    install(FILES "${string_view_lite_SOURCE_DIR}/LICENSE.txt" DESTINATION licenses/string-view-lite)
endif()

if(OMP_INDEX_BUILD_TESTS OR OMP_INDEX_BUILD_PAWN_TESTS)
    enable_testing()
    function(omp_index_test_binary target)
        add_executable(${target} ${ARGN})
        target_link_libraries(${target} PRIVATE omp_index_core)
        omp_index_target(${target})
    endfunction()
    function(omp_index_test_scenarios target domain)
        foreach(scenario IN LISTS ARGN)
            add_test(NAME ${domain}.${scenario} COMMAND ${target} ${scenario})
            set_tests_properties(${domain}.${scenario} PROPERTIES
                LABELS "${domain};deterministic" TIMEOUT 180)
        endforeach()
    endfunction()
endif()

if(OMP_INDEX_BUILD_TESTS)
    omp_index_test_binary(omp_index_tests tests/test_index.cpp)
    omp_index_test_scenarios(omp_index_tests index direct inverse-swap transactions allocation-failures
        reference-direct reference-bidirectional collision-wraparound scalar-capacity conditional-boundaries)
    omp_index_test_binary(omp_index_groups_tests tests/test_groups.cpp)
    omp_index_test_scenarios(omp_index_groups_tests groups operations-pagination clear-shrink-swap
        allocation-failures slot-reuse-heap-growth shrink-rollback reference-model pagination-boundaries)
    omp_index_test_binary(omp_index_registry_tests tests/test_registry.cpp)
    omp_index_test_scenarios(omp_index_registry_tests registry ownership generation-retirement
        allocation-and-churn quotas-and-swap transient-budget peak-accounting limits-and-owner-budget
        slot-growth-rollback groups-and-budgets)
    set_property(TEST registry.transient-budget registry.peak-accounting registry.limits-and-owner-budget
        registry.slot-growth-rollback registry.allocation-and-churn APPEND PROPERTY LABELS memory)
    set_property(TEST index.reference-direct index.reference-bidirectional groups.reference-model
        APPEND PROPERTY LABELS reference-model)
    set_property(TEST index.allocation-failures groups.allocation-failures groups.shrink-rollback
        registry.allocation-and-churn registry.slot-growth-rollback APPEND PROPERTY LABELS fault-injection)
    omp_index_test_binary(omp_index_stress tests/test_stress.cpp)
    add_test(NAME stress COMMAND omp_index_stress)
    set_tests_properties(stress PROPERTIES LABELS "deterministic;stress" TIMEOUT 180)
    add_test(NAME staged_budget COMMAND omp_index_stress --stage-fixture
        CONFIGURATIONS Release RelWithDebInfo)
    add_test(NAME group_staged_hot COMMAND omp_index_stress --group-stage hot
        CONFIGURATIONS Release RelWithDebInfo)
    add_test(NAME group_staged_singletons COMMAND omp_index_stress --group-stage singletons
        CONFIGURATIONS Release RelWithDebInfo)
    set_tests_properties(staged_budget group_staged_hot group_staged_singletons PROPERTIES
        LABELS "heavy;stress;capacity" TIMEOUT 180)
endif()
if(OMP_INDEX_BUILD_PAWN_TESTS)
    omp_index_test_binary(omp_index_pawn_tests tests/test_pawn.cpp src/pawn/pawn_bridge.cpp)
    omp_index_test_scenarios(omp_index_pawn_tests pawn event_subscription bounds boundary_dispatch
        group_dispatch registration_and_handles batch_contract resource_errors)
    target_link_libraries(omp_index_pawn_tests PRIVATE omp_index_pawn_headers)
endif()
if(OMP_INDEX_BUILD_BENCHMARKS)
    add_executable(omp_index_storage_bench benchmarks/storage.cpp)
    target_link_libraries(omp_index_storage_bench PRIVATE omp_index_core)
    target_include_directories(omp_index_storage_bench SYSTEM PRIVATE
        "${robin_hood_hashing_SOURCE_DIR}/src/include"
        "${unordered_dense_SOURCE_DIR}/include")
    omp_index_target(omp_index_storage_bench)
    add_executable(omp_index_groups_bench benchmarks/groups.cpp)
    target_link_libraries(omp_index_groups_bench PRIVATE omp_index_core)
    omp_index_target(omp_index_groups_bench)
endif()
if(OMP_INDEX_BUILD_FUZZERS)
    # Keep the ordinary core free of libFuzzer coverage dependency.
    add_library(omp_index_fuzz_core STATIC ${omp_index_core_sources})
    target_include_directories(omp_index_fuzz_core PUBLIC src "${CMAKE_CURRENT_BINARY_DIR}/generated")
    target_compile_options(omp_index_fuzz_core PRIVATE -fsanitize=fuzzer-no-link)
    omp_index_target(omp_index_fuzz_core)
    function(omp_index_engine_fuzzer target source)
        add_executable(${target} ${source})
        target_link_libraries(${target} PRIVATE omp_index_fuzz_core)
        target_compile_options(${target} PRIVATE -fsanitize=fuzzer)
        target_link_options(${target} PRIVATE -fsanitize=fuzzer)
        omp_index_target(${target})
    endfunction()
    omp_index_engine_fuzzer(omp_index_fuzz fuzz/index_fuzz.cpp)
    omp_index_engine_fuzzer(omp_index_groups_fuzz fuzz/groups_fuzz.cpp)
    if(OMP_INDEX_BUILD_PAWN_TESTS)
        add_executable(omp_index_amx_fuzz fuzz/amx_memory_fuzz.cpp)
        target_include_directories(omp_index_amx_fuzz PRIVATE src)
        target_link_libraries(omp_index_amx_fuzz PRIVATE omp_index_pawn_headers)
        target_compile_options(omp_index_amx_fuzz PRIVATE -fsanitize=fuzzer)
        target_link_options(omp_index_amx_fuzz PRIVATE -fsanitize=fuzzer)
        omp_index_target(omp_index_amx_fuzz)
    endif()
endif()
