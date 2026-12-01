#include "pawn/amx_memory.hpp"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <limits>

namespace {

constexpr std::size_t cellCount = 64;
constexpr std::size_t cellBytes = sizeof(cell);

void require(bool condition)
{
    if (!condition) {
        std::abort();
    }
}

cell byteOffset(std::size_t offset)
{
    return static_cast<cell>(offset * cellBytes);
}

std::span<cell> model(std::array<cell, cellCount>& storage, cell address, std::size_t count,
    std::size_t heapEnd, std::size_t stackStart, std::size_t stackEnd)
{
    if (address < 0 || address % static_cast<cell>(cellBytes) != 0 || count == 0 || count > cellCount) {
        return {};
    }
    const auto start = static_cast<std::size_t>(address) / cellBytes;
    if (start + count > storage.size()) {
        return {};
    }
    for (std::size_t current = start; current < start + count; ++current) {
        if (current >= heapEnd && (current < stackStart || current >= stackEnd)) {
            return {};
        }
    }
    const bool crossesRegion = start < heapEnd && start + count > heapEnd;
    return crossesRegion ? std::span<cell>{} : std::span(storage).subspan(start, count);
}

}

extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t* input, std::size_t size)
{
    if (size < 9) {
        return 0;
    }
    std::array<cell, cellCount> storage{};
    std::array<std::size_t, 3> bounds{input[0] % (cellCount + 1),
        input[1] % (cellCount + 1), input[2] % (cellCount + 1)};
    std::ranges::sort(bounds);

    AMX amx{};
    amx.data = reinterpret_cast<unsigned char*>(storage.data());
    amx.hea = byteOffset(bounds[0]);
    amx.stk = byteOffset(bounds[1]);
    amx.stp = byteOffset(bounds[2]);
    if (input[3] & 1u) {
        ++amx.stk;
    }
    const omp_index::pawn::Memory memory(amx);
    const auto address = static_cast<cell>(input[4]) - 20;
    auto count = static_cast<std::size_t>(input[5]);
    if (input[3] & 2u) {
        count = std::numeric_limits<std::size_t>::max();
    }
    const auto result = memory.cells(address, count);
    const auto expected = (input[3] & 1u) ? std::span<cell>{}
        : model(storage, address, count, bounds[0], bounds[1], bounds[2]);
    require(result.size() == expected.size() && result.data() == expected.data());

    const auto argc = static_cast<std::size_t>(input[6] % 30);
    const auto pointer = static_cast<std::size_t>(input[7] % storage.size());
    storage[pointer] = (input[8] & 1u) ? byteOffset(argc) : -1;
    const auto frame = memory.frame(storage.data() + pointer, argc);
    const bool accepted = !(input[3] & 1u) && (input[8] & 1u) != 0 && pointer == bounds[1]
        && argc < bounds[2] - bounds[1];
    require(accepted ? frame.size() == argc + 1 : frame.empty());
    return 0;
}
