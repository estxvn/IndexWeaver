#pragma once

#include <amx/amx.h>

#include <cstdint>
#include <limits>
#include <span>

namespace omp_index::pawn {

static_assert(sizeof(cell) == 4 && sizeof(ucell) == 4);

// Native parameters and data references are byte offsets into the live AMX
// memory image. Validate full contiguous spans before deriving a cell pointer.
class Memory final {
public:
    explicit Memory(const AMX& amx) noexcept : amx_(amx), data_(amx.data) {
        if (amx_.hea < 0 || amx_.stk < amx_.hea || amx_.stp < amx_.stk ||
            !aligned(amx_.hea) || !aligned(amx_.stk) || !aligned(amx_.stp)) {
            data_ = nullptr;
            return;
        }
        if (!data_ && amx_.base) {
            const auto* header = reinterpret_cast<const AMX_HEADER*>(amx_.base);
            const auto ceiling = std::int64_t{header->stp} - header->dat - cellBytes;
            if (header->dat < 0 || !aligned(header->dat) || amx_.stp > ceiling) {
                return;
            }
            data_ = amx_.base + header->dat;
        }
        if (reinterpret_cast<std::uintptr_t>(data_) % alignof(cell) != 0) {
            data_ = nullptr;
        }
    }

    [[nodiscard]] std::span<cell> cells(cell address, std::size_t count) const noexcept {
        if (!data_ || address < 0 || !aligned(address) || count == 0 ||
            count > static_cast<std::size_t>(std::numeric_limits<cell>::max()) / sizeof(cell)) {
            return {};
        }
        const auto begin = static_cast<std::int64_t>(address);
        const auto end = begin + static_cast<std::int64_t>(count) * cellBytes;
        if (end > amx_.hea && (begin < amx_.stk || end > amx_.stp)) {
            return {};
        }
        return {reinterpret_cast<cell*>(data_ + address), count};
    }

    [[nodiscard]] std::span<const cell> frame(const cell* params, std::size_t argc) const noexcept {
        const auto arguments = cells(amx_.stk, argc + 1);
        if (arguments.empty() || arguments.data() != params ||
            params[0] != static_cast<cell>(argc * sizeof(cell))) {
            return {};
        }
        return arguments;
    }

private:
    static constexpr auto cellBytes = static_cast<cell>(sizeof(cell));

    static bool aligned(cell address) noexcept {
        return address % cellBytes == 0;
    }

    const AMX& amx_;
    unsigned char* data_;
};

// All compared spans originate from the same AMX data segment. Integer
// address differences avoid ordering pointers from different C++ objects.
[[nodiscard]] inline bool overlap(std::span<const cell> a, std::span<const cell> b) noexcept {
    if (a.empty() || b.empty()) {
        return false;
    }
    const auto x = reinterpret_cast<std::uintptr_t>(a.data());
    const auto y = reinterpret_cast<std::uintptr_t>(b.data());
    return x <= y ? y - x < a.size_bytes() : x - y < b.size_bytes();
}

} // namespace omp_index::pawn
