#!/usr/bin/env bash
set -euo pipefail

if [[ $# -lt 1 ]]; then
    echo "Usage: bash scripts/measure_coverage.sh OUTPUT_DIR [CMake configure arguments]" >&2
    exit 2
fi

source_dir=$(cd "${OMP_INDEX_COVERAGE_SOURCE_DIR:-$(dirname "$0")/..}" && pwd)
mkdir -p "$1"
out=$(cd "$1" && pwd)
shift
if [[ -e "$out/evidence" || -e "$out/build/CMakeCache.txt" ]]; then
    echo "Use a fresh coverage output directory: $out" >&2
    exit 2
fi

build=$out/build
evidence=$out/evidence
mkdir -p "$evidence/profiles"
exec > >(tee "$evidence/run.log") 2>&1

export CC=${CC:-clang}
export CXX=${CXX:-clang++}
cov=${LLVM_COV:-llvm-cov}
profdata=${LLVM_PROFDATA:-llvm-profdata}
flags='-fprofile-instr-generate -fcoverage-mapping'
export LLVM_PROFILE_FILE="$evidence/profiles/%m-%p.profraw"

logged() {
    local result=0
    {
        printf '+ '
        printf '%q ' "$@"
        printf '\n'
    } >&2
    "$@" || result=$?
    printf 'exit %d\n' "$result" >&2
    return "$result"
}

logged git -C "$source_dir" rev-parse HEAD 'HEAD^{tree}'
logged "$CXX" --version
logged "$cov" --version
logged "$profdata" --version
logged cmake --version
logged ctest --version
logged cmake -S "$source_dir" -B "$build" -DCMAKE_BUILD_TYPE=Release \
    -DOMP_INDEX_BUILD_COMPONENT=OFF -DOMP_INDEX_BUILD_PAWN_TESTS=ON \
    "-DCMAKE_C_FLAGS=$flags" "-DCMAKE_CXX_FLAGS=$flags" "$@"
logged cmake --build "$build" --parallel "${CMAKE_BUILD_PARALLEL_LEVEL:-2}"

filters=()
if [[ -n "${OMP_INDEX_COVERAGE_CTEST_EXCLUDE_LABEL:-}" ]]; then
    filters+=(--label-exclude "$OMP_INDEX_COVERAGE_CTEST_EXCLUDE_LABEL")
fi
logged ctest --test-dir "$build" -C Release "${filters[@]}" --show-only=json-v1 \
    > "$evidence/discovery.json"
logged ctest --test-dir "$build" -C Release "${filters[@]}" --output-on-failure \
    --no-tests=error --output-junit "$evidence/tests.xml"
cp "$build/Testing/Temporary/LastTest.log" "$evidence/last-test.log"

logged "$profdata" merge -sparse "$evidence/profiles/" -o "$evidence/merged.profdata"
objects=("$build/omp_index_tests" -object "$build/omp_index_groups_tests"
    -object "$build/omp_index_registry_tests" -object "$build/omp_index_stress"
    -object "$build/omp_index_pawn_tests")
mapfile -t sources < <(find "$source_dir/src/core" "$source_dir/src/pawn" -type f \
    \( -name '*.cpp' -o -name '*.hpp' \) | LC_ALL=C sort)
printf '%s\n' "${sources[@]}" > "$evidence/source-allowlist.txt"
common=("${objects[@]}" "-instr-profile=$evidence/merged.profdata" "${sources[@]}")
logged "$cov" report "${common[@]}" -show-region-summary -show-branch-summary \
    > "$evidence/summary.txt"
logged "$cov" report "${common[@]}" -dump > /dev/null 2> "$evidence/llvm-diagnostics.log"
logged "$cov" export "${common[@]}" > "$evidence/coverage.json"
logged "$cov" show "${common[@]}" -show-branches=count -show-expansions \
    -show-line-counts-or-regions -format=html "-output-dir=$evidence/html"
