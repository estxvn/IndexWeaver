#include "core/flat_table.hpp"

#include <algorithm>
#include <array>
#include <bit>
#include <charconv>
#include <chrono>
#include <cstdint>
#include <iostream>
#include <memory_resource>
#include <numeric>
#include <random>
#include <stdexcept>
#include <string_view>
#include <type_traits>
#include <vector>

#if !defined(_M_IX86) && !defined(__i386__)
#error "Storage selection experiments target x86"
#endif

namespace {

using Cell = std::int32_t;
using Ordinal = std::uint32_t;
using Clock = std::chrono::steady_clock;
using WideValue = std::array<std::uint32_t, 3>;

static_assert(sizeof(void*) == 4, "Storage selection experiments target x86");

class TrackingMemory final : public std::pmr::memory_resource {
public:
    std::size_t live = 0;
    std::size_t peak = 0;
    std::size_t allocations = 0;
    bool reject = false;

private:
    void* do_allocate(std::size_t bytes, std::size_t alignment) override {
        if (reject) {
            throw std::bad_alloc{};
        }
        auto* memory = std::pmr::new_delete_resource()->allocate(bytes, alignment);
        live += bytes;
        peak = std::max(peak, live);
        ++allocations;
        return memory;
    }

    void do_deallocate(void* memory, std::size_t bytes, std::size_t alignment) noexcept override {
        live -= bytes;
        std::pmr::new_delete_resource()->deallocate(memory, bytes, alignment);
    }

    bool do_is_equal(const std::pmr::memory_resource& other) const noexcept override {
        return this == &other;
    }
};

void require(bool condition) {
    if (!condition) {
        throw std::runtime_error("Probe trace returned an unexpected value or state");
    }
}

Ordinal number(std::string_view input) {
    Ordinal value = 0;
    const auto [end, error] = std::from_chars(input.data(), input.data() + input.size(), value);
    if (error != std::errc{} || end != input.data() + input.size()) {
        throw std::invalid_argument("Expected an unsigned integer");
    }
    return value;
}

Ordinal mix(Ordinal bits) noexcept {
    bits = (bits ^ (bits >> 16U)) * UINT32_C(0x7feb352d);
    bits = (bits ^ (bits >> 15U)) * UINT32_C(0x846ca68b);
    return bits ^ (bits >> 16U);
}

enum class Pattern { dense, sparse, stride };

Cell keyFor(Ordinal ordinal, Pattern pattern) noexcept {
    if (pattern == Pattern::sparse) {
        ordinal = mix(ordinal);
    } else if (pattern == Pattern::stride) {
        ordinal *= UINT32_C(131071);
    }
    return std::bit_cast<Cell>(ordinal);
}

template<class Value>
Value valueFor(Ordinal ordinal) noexcept {
    if constexpr (std::is_same_v<Value, Cell>) {
        return static_cast<Cell>(ordinal);
    } else {
        return {ordinal, mix(ordinal), ordinal ^ UINT32_C(0xb75a7841)};
    }
}

std::vector<Ordinal> traceOrder(Ordinal rows, Ordinal seed) {
    std::vector<Ordinal> order(rows);
    std::iota(order.begin(), order.end(), 0U);
    std::mt19937 random(seed);
    for (auto position = rows; position > 1; --position) {
        const auto selected = static_cast<Ordinal>(random() % position);
        std::swap(order[position - 1], order[selected]);
    }
    return order;
}

template<class Value>
void verifyFailure() {
    TrackingMemory memory;
    {
        omp_index::detail::FlatTable<Value> table(&memory, 2026);
        constexpr Ordinal rows = 448;
        table.reserve(rows);
        for (const auto ordinal : traceOrder(rows, 2048)) {
            table.put(keyFor(ordinal, Pattern::sparse), valueFor<Value>(ordinal));
        }
        const auto originalSlots = table.slots();
        const auto originalBytes = memory.live;
        memory.reject = true;
        bool failed = false;
        try {
            table.reserve(rows * 8U);
        } catch (const std::bad_alloc&) {
            failed = true;
        }
        require(failed && table.size() == rows && table.slots() == originalSlots && memory.live == originalBytes);

        for (auto ordinal = 0U; ordinal < rows; ordinal += 2U) {
            table.erase(keyFor(ordinal, Pattern::sparse));
        }
        for (auto ordinal = 0U; ordinal < rows; ++ordinal) {
            Value value = valueFor<Value>(rows * 2U);
            const bool expected = (ordinal % 2U) != 0;
            require(table.get(keyFor(ordinal, Pattern::sparse), value) == expected);
            require(value == valueFor<Value>(expected ? ordinal : rows * 2U));
        }
        for (auto ordinal = 0U; ordinal < rows; ordinal += 2U) {
            table.put(keyFor(ordinal + rows, Pattern::sparse), valueFor<Value>(ordinal + rows));
        }
        for (auto ordinal = 0U; ordinal < rows; ++ordinal) {
            Value value{};
            const auto target = (ordinal % 2U) != 0 ? ordinal : ordinal + rows;
            require(table.get(keyFor(target, Pattern::sparse), value) && value == valueFor<Value>(target));
        }
        require(table.size() == rows && table.slots() == originalSlots && memory.live == originalBytes);
    }
    require(memory.live == 0);
}

template<class Value>
void measureTrace(Ordinal rows, Ordinal seed, Pattern pattern, std::string_view capacityPolicy,
                  Ordinal fixedSlots, std::string_view eraseModel) {
    const auto order = traceOrder(rows, seed);
    TrackingMemory memory;
    {
        omp_index::detail::FlatTable<Value> table(&memory, seed);
        const auto measure = [&](std::string_view phase, Ordinal operations, const auto& work) {
            constexpr Ordinal blockSize = 128;
            std::vector<double> samples;
            samples.reserve((operations + blockSize - 1U) / blockSize);
            std::uint64_t checksum = 0;
            const auto start = Clock::now();
            for (auto startRow = 0U; startRow < operations; startRow += blockSize) {
                const auto count = std::min(blockSize, operations - startRow);
                const auto blockStart = Clock::now();
                checksum += work(startRow, startRow + count);
                const auto elapsed = std::chrono::duration_cast<std::chrono::nanoseconds>(Clock::now() - blockStart);
                samples.push_back(static_cast<double>(elapsed.count()) / count);
            }
            const auto elapsed = std::chrono::duration_cast<std::chrono::nanoseconds>(Clock::now() - start);
            std::sort(samples.begin(), samples.end());
            const auto percentile = [&](std::size_t percent) {
                return samples[(samples.size() * percent + 99U) / 100U - 1U];
            };
            std::cout << phase << ',' << operations << ',' << elapsed.count() << ',' << checksum << ','
                      << samples.size() << ',' << percentile(50) << ',' << percentile(95) << ',' << percentile(99)
                      << ',' << table.size() << ',' << table.slots() << ',' << memory.live << ','
                      << memory.peak << ',' << memory.allocations << '\n';
            return checksum;
        };

        if (capacityPolicy != "grow") {
            measure("reserve", 1, [&](Ordinal, Ordinal) {
                if (capacityPolicy == "fixed") {
                    omp_index::detail::FlatTable<Value> reserved(&memory, seed);
                    table.rebuild(fixedSlots, reserved);
                    table.swapStorage(reserved);
                } else {
                    table.reserve(rows);
                }
                return std::uint64_t{0};
            });
        }
        measure("insert", rows, [&](Ordinal begin, Ordinal end) {
            for (auto row = begin; row < end; ++row) {
                if (capacityPolicy == "grow") {
                    table.reserve(table.size() + 1U);
                }
                const auto ordinal = order[row];
                table.put(keyFor(ordinal, pattern), valueFor<Value>(ordinal));
            }
            return static_cast<std::uint64_t>(end - begin);
        });
        require(table.size() == rows);
        const auto hitChecksum = measure("hit", rows, [&](Ordinal begin, Ordinal end) {
            std::uint64_t checksum = 0;
            for (auto row = begin; row < end; ++row) {
                const auto ordinal = order[rows - row - 1U];
                Value value{};
                require(table.get(keyFor(ordinal, pattern), value) && value == valueFor<Value>(ordinal));
                checksum += ordinal;
            }
            return checksum;
        });
        require(hitChecksum == std::uint64_t{rows} * (rows - 1U) / 2U);
        const auto misses = measure("miss", rows, [&](Ordinal begin, Ordinal end) {
            std::uint64_t checksum = 0;
            for (auto row = begin; row < end; ++row) {
                Value value = valueFor<Value>(rows * 4U);
                require(!table.get(keyFor(order[row] + rows, pattern), value));
                require(value == valueFor<Value>(rows * 4U));
                checksum += 1U;
            }
            return checksum;
        });
        require(misses == rows);

        measure("update", rows, [&](Ordinal begin, Ordinal end) {
            for (auto row = begin; row < end; ++row) {
                const auto ordinal = order[row];
                auto* value = table.valueOf(keyFor(ordinal, pattern));
                require(value != nullptr);
                *value = valueFor<Value>(ordinal + rows);
            }
            return static_cast<std::uint64_t>(end - begin);
        });
        const auto churnRows = std::min(rows, 250000U);
        const auto churnChecksum = measure("churn", churnRows, [&](Ordinal begin, Ordinal end) {
            std::uint64_t checksum = 0;
            for (auto row = begin; row < end; ++row) {
                const auto ordinal = order[row];
                table.erase(keyFor(ordinal, pattern));
                table.put(keyFor(ordinal + 2U * rows, pattern), valueFor<Value>(ordinal + 2U * rows));
                checksum += ordinal;
            }
            return checksum;
        });
        const auto expectedChurn = std::accumulate(order.begin(), order.begin() + churnRows, std::uint64_t{0});
        require(churnChecksum == expectedChurn && table.size() == rows);
        for (auto row = 0U; row < rows; ++row) {
            const auto ordinal = order[row];
            const auto key = keyFor(row < churnRows ? ordinal + 2U * rows : ordinal, pattern);
            const auto expected = valueFor<Value>(ordinal + (row < churnRows ? 2U : 1U) * rows);
            Value value{};
            require(table.get(key, value) && value == expected);
        }
        const auto erase = [&]<bool VerifyValue, bool ReusePosition>() {
            measure("erase", rows, [&](Ordinal begin, Ordinal end) {
                for (auto row = begin; row < end; ++row) {
                    const auto backwards = rows - row - 1U;
                    const auto ordinal = order[backwards];
                    const auto key = keyFor(backwards < churnRows ? ordinal + 2U * rows : ordinal, pattern);
                    if constexpr (VerifyValue) {
                        Value value{};
                        if constexpr (ReusePosition) {
                            require(table.take(key, value));
                        } else {
                            require(table.get(key, value));
                            table.erase(key);
                        }
                        require(value == valueFor<Value>(ordinal + (backwards < churnRows ? 2U : 1U) * rows));
                    } else {
                        table.erase(key);
                    }
                }
                return static_cast<std::uint64_t>(end - begin);
            });
        };
        if (eraseModel == "resolved") {
            erase.template operator()<true, true>();
        } else if (eraseModel == "lookup-then-erase") {
            erase.template operator()<true, false>();
        } else {
            erase.template operator()<false, false>();
        }
        require(table.size() == 0);
    }
    require(memory.live == 0);
}

}

int main(int argc, char** argv) {
    try {
        if (argc == 2 && std::string_view(argv[1]) == "--check") {
            verifyFailure<Cell>();
            verifyFailure<WideValue>();
            std::cout << "OK\n";
            return 0;
        }
        if (argc != 8) {
            throw std::invalid_argument("usage: PROGRAM ROWS SEED dense|sparse|stride reserve|grow|fixed "
                "SLOTS word|wide raw|lookup-then-erase|resolved");
        }
        const auto rows = number(argv[1]);
        const auto seed = number(argv[2]);
        const std::string_view distribution = argv[3];
        const std::string_view capacityPolicy = argv[4];
        const auto fixedSlots = number(argv[5]);
        const std::string_view width = argv[6];
        const std::string_view eraseModel = argv[7];
        if (rows == 0 || rows > 1000000U ||
            (distribution != "dense" && distribution != "sparse" && distribution != "stride") ||
            (capacityPolicy != "reserve" && capacityPolicy != "grow" && capacityPolicy != "fixed") ||
            (capacityPolicy == "fixed" && (!std::has_single_bit(fixedSlots) || fixedSlots < 8U ||
                fixedSlots > 2097152U || rows > fixedSlots / 2U)) ||
            (capacityPolicy != "fixed" && fixedSlots != 0) ||
            (width != "word" && width != "wide") ||
            (eraseModel != "raw" && eraseModel != "lookup-then-erase" && eraseModel != "resolved")) {
            throw std::invalid_argument("Invalid scenario");
        }
#ifdef OMP_INDEX_PROBE_SYNTHETIC
        if (rows > 512U || fixedSlots > 1024U) {
            throw std::invalid_argument("Synthetic cluster cases must be bounded");
        }
#endif
        const auto pattern = distribution == "dense" ? Pattern::dense :
            (distribution == "sparse" ? Pattern::sparse : Pattern::stride);
        std::cout << "phase,operations,elapsed_ns,checksum,blocks,p50_block_ns,p95_block_ns,"
                     "p99_block_ns,live_rows,slots,requested_live_bytes,requested_peak_bytes,allocation_calls\n";
        if (width == "word") {
            measureTrace<Cell>(rows, seed, pattern, capacityPolicy, fixedSlots, eraseModel);
        } else {
            measureTrace<WideValue>(rows, seed, pattern, capacityPolicy, fixedSlots, eraseModel);
        }
        return 0;
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
