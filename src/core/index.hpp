#pragma once

#include "core/flat_table.hpp"

#include <cstddef>
#include <cstdint>
#include <memory_resource>
#include <span>

namespace omp_index {

struct IndexStats {
    std::size_t forwardSlots;
    std::size_t reverseSlots;
    std::size_t requestedBytes;
};

class Index final {
public:
    Index(Mode mode, std::pmr::memory_resource* memory, std::uint32_t seed = 0) noexcept;

    Mode mode() const noexcept { return mode_; }
    std::size_t count() const noexcept { return forward_.size(); }
    IndexStats stats() const noexcept;

    Status get(std::int32_t id, std::int32_t& index) const noexcept;
    Status getId(std::int32_t index, std::int32_t& id) const noexcept;
    Status set(std::int32_t id, std::int32_t index, WriteMode mode, std::size_t countLimit) noexcept;
    Status compareExchange(std::int32_t id, std::int32_t expected, std::int32_t replacement) noexcept;
    Status remove(std::int32_t id) noexcept;
    Status removeIndex(std::int32_t index) noexcept;
    Status removeIf(std::int32_t id, std::int32_t expected) noexcept;
    Status clear() noexcept;
    Status reserve(std::size_t pairs) noexcept;
    Status shrink() noexcept;
    Status swap(Index& other) noexcept;

    Status setMany(std::span<const std::int32_t> ids, std::span<const std::int32_t> indexes,
                   WriteMode mode, std::int32_t& failedRow, std::size_t countLimit) noexcept;
    Status removeMany(std::span<const std::int32_t> ids, std::int32_t& failedRow) noexcept;

private:
    using Table = detail::FlatTable<std::int32_t>;

    void erasePair(std::int32_t id, std::int32_t index) noexcept;
    void replace(std::int32_t id, std::int32_t& current, std::int32_t replacement) noexcept;

    Mode mode_;
    std::pmr::memory_resource* memory_;
    Table forward_;
    Table reverse_;
};

}
