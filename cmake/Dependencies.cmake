include(FetchContent)

set(OMP_INDEX_SDK_REVISION 08cc69a32d96c0eb8fe063d26c78259e54ca853f)
set(OMP_INDEX_PAWN_REVISION 29f1a8c7fd2e01929807cd8c50353fbc93bbd651)
set(OMP_INDEX_GLM_REVISION bf71a834948186f4097caa076cd2663c69a10e1e)
set(OMP_INDEX_ROBIN_HOOD_REVISION 9145f963d80d6a02f0f96a47758050a89184a3ed)
set(OMP_INDEX_SPAN_LITE_REVISION cbb9c3c5162a0d7018c7b3e053153a04d4fbbbb9)
set(OMP_INDEX_STRING_VIEW_LITE_REVISION 3d2a4a7ebcc5dbdd55bd00026075c574a13c861b)
set(OMP_INDEX_UNORDERED_DENSE_REVISION 7c58a8b7a48e790fe72f6508eb3b46317cbba9d5)

function(omp_index_dependency name repository revision)
    FetchContent_Declare(${name}
        GIT_REPOSITORY "https://github.com/${repository}.git"
        GIT_TAG "${revision}"
        GIT_SUBMODULES ""
        SOURCE_SUBDIR _omp_index_source_only
        ${ARGN})
endfunction()

function(omp_index_sdk_dependency name path repository revision)
    set(source "${omp_sdk_SOURCE_DIR}/${path}")
    string(TOUPPER "${name}" key)
    if(FETCHCONTENT_SOURCE_DIR_OMP_SDK)
        if(NOT EXISTS "${source}/CMakeLists.txt")
            message(FATAL_ERROR "FETCHCONTENT_SOURCE_DIR_OMP_SDK must supply the pinned SDK dependency at ${path}.")
        endif()
        set(FETCHCONTENT_SOURCE_DIR_${key} "${source}" PARENT_SCOPE)
    elseif(FETCHCONTENT_SOURCE_DIR_${key})
        message(FATAL_ERROR "Supply ${name} inside a complete SDK override to preserve its SDK-relative path.")
    endif()
    omp_index_dependency(${name} "${repository}" "${revision}" SOURCE_DIR "${source}")
endfunction()

if(OMP_INDEX_BUILD_COMPONENT OR OMP_INDEX_BUILD_PAWN_TESTS)
    omp_index_dependency(pawn openmultiplayer/compiler "${OMP_INDEX_PAWN_REVISION}")
    FetchContent_MakeAvailable(pawn)
    # Resolve the compiler override without linking the VM or building pawncc.
    file(WRITE "${CMAKE_CURRENT_BINARY_DIR}/pawn-source.txt" "${pawn_SOURCE_DIR}\n")
endif()

if(OMP_INDEX_BUILD_COMPONENT)
    omp_index_dependency(omp_sdk openmultiplayer/open.mp-sdk "${OMP_INDEX_SDK_REVISION}")
    FetchContent_MakeAvailable(omp_sdk)
    omp_index_sdk_dependency(glm lib/glm g-truc/glm "${OMP_INDEX_GLM_REVISION}")
    omp_index_sdk_dependency(robin_hood_hashing lib/robin-hood-hashing martinus/robin-hood-hashing "${OMP_INDEX_ROBIN_HOOD_REVISION}")
    omp_index_sdk_dependency(span_lite lib/span-lite martinmoene/span-lite "${OMP_INDEX_SPAN_LITE_REVISION}")
    omp_index_sdk_dependency(string_view_lite lib/string-view-lite martinmoene/string-view-lite "${OMP_INDEX_STRING_VIEW_LITE_REVISION}")
    FetchContent_MakeAvailable(glm robin_hood_hashing span_lite string_view_lite)
elseif(OMP_INDEX_BUILD_BENCHMARKS)
    omp_index_dependency(robin_hood_hashing martinus/robin-hood-hashing "${OMP_INDEX_ROBIN_HOOD_REVISION}")
    FetchContent_MakeAvailable(robin_hood_hashing)
endif()

if(OMP_INDEX_BUILD_BENCHMARKS)
    omp_index_dependency(unordered_dense martinus/unordered_dense "${OMP_INDEX_UNORDERED_DENSE_REVISION}")
    FetchContent_MakeAvailable(unordered_dense)
endif()

set(OMP_INDEX_SOURCE_OVERRIDES false)
foreach(name IN ITEMS PAWN OMP_SDK GLM ROBIN_HOOD_HASHING SPAN_LITE STRING_VIEW_LITE)
    if(FETCHCONTENT_SOURCE_DIR_${name})
        set(OMP_INDEX_SOURCE_OVERRIDES true)
    endif()
endforeach()
