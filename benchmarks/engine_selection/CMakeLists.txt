cmake_minimum_required(VERSION 3.20)

project(omp_index_storage_selection LANGUAGES CXX)
find_package(Python3 REQUIRED COMPONENTS Interpreter)
if(NOT CMAKE_SIZEOF_VOID_P EQUAL 4)
    message(FATAL_ERROR "Use -A Win32 with MSVC or -DCMAKE_CXX_FLAGS=-m32 with GCC/Clang.")
endif()

get_filename_component(repo "${CMAKE_CURRENT_SOURCE_DIR}/../.." ABSOLUTE)
set(OMP_INDEX_ENGINE_REFERENCE_ROOT "${repo}" CACHE PATH "Reference tree containing the scalar FlatTable source")
get_filename_component(repo "${OMP_INDEX_ENGINE_REFERENCE_ROOT}" ABSOLUTE)
set(header "${repo}/src/core/flat_table.hpp")
set(generated "${CMAKE_CURRENT_BINARY_DIR}/generated")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${header}" prepare.py)
execute_process(
    COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/prepare.py" "${header}" "${generated}"
    COMMAND_ERROR_IS_FATAL ANY
)

set(OMP_INDEX_ENGINE_SOURCE_COMMIT "" CACHE STRING "Exact Git SHA represented by this source snapshot")
file(SHA256 "${header}" scalar_sha)
file(GENERATE OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/build-info-$<CONFIG>.txt" CONTENT
    "source_commit=${OMP_INDEX_ENGINE_SOURCE_COMMIT}\nscalar_sha256=${scalar_sha}\ncompiler=${CMAKE_CXX_COMPILER_ID} ${CMAKE_CXX_COMPILER_VERSION}\ncompiler_path=${CMAKE_CXX_COMPILER}\nflags=${CMAKE_CXX_FLAGS} $<$<CONFIG:Release>:${CMAKE_CXX_FLAGS_RELEASE}>\nipo=${CMAKE_INTERPROCEDURAL_OPTIMIZATION}\nconfiguration=$<CONFIG>\n")

foreach(probe IN ITEMS scalar75 scalar62 scalar50 scalar_distance4 robin8 robin4)
    foreach(synthetic IN ITEMS FALSE TRUE)
        set(target "selection_${probe}")
        if(synthetic)
            string(APPEND target "_synthetic")
        endif()
        add_executable("${target}" probe_benchmark.cpp)
        set_target_properties("${target}" PROPERTIES
            RUNTIME_OUTPUT_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/bin/$<CONFIG>"
            CXX_STANDARD 20
            CXX_STANDARD_REQUIRED ON
            CXX_EXTENSIONS OFF
        )
        target_include_directories("${target}" PRIVATE "${generated}/${probe}" "${repo}/src")
        if(synthetic)
            target_compile_definitions("${target}" PRIVATE OMP_INDEX_PROBE_SYNTHETIC)
        endif()
        if(MSVC)
            target_compile_options("${target}" PRIVATE /W4 /permissive- /Zc:__cplusplus)
        else()
            target_compile_options("${target}" PRIVATE -Wall -Wextra -Wpedantic -Wconversion -Wshadow)
        endif()
    endforeach()
endforeach()
