#pragma once

#include "core/flat_table.hpp"

#include <cstddef>
#include <cstdint>
#include <memory_resource>
#include <span>

namespace omp_index {

struct GroupStats {
    std::size_t memberSlots;
    std::size_t groupSlots;
    std::size_t groupCount;
    std::size_t requestedBytes;
};

class GroupIndex final {
public:
    explicit GroupIndex(std::pmr::memory_resource* memory, std::uint32_t seed = 0) noexcept;
    ~GroupIndex();

    GroupIndex(const GroupIndex&) = delete;
    GroupIndex& operator=(const GroupIndex&) = delete;

    std::size_t count() const noexcept { return members_.size(); }
    GroupStats stats() const noexcept;

    Status set(std::int32_t member, std::int32_t key, WriteMode mode,
               std::size_t countLimit) noexcept;
    Status getKey(std::int32_t member, std::int32_t& key) const noexcept;
    Status remove(std::int32_t member) noexcept;
    Status read(std::int32_t key, std::size_t offset, std::span<std::int32_t> output,
                std::size_t& written, std::size_t& total) const noexcept;
    Status clear() noexcept;
    Status shrink() noexcept;
    Status swap(GroupIndex& other) noexcept;

private:
    using Cell = std::int32_t;
    static constexpr std::uint32_t inlineCapacity = 2;
    static constexpr std::uint32_t heapFlag = std::uint32_t{1} << 31;
    static constexpr std::uint32_t maxSize = heapFlag - 1;

    struct Position {
        Cell key;
        std::uint32_t offset;
    };

    struct Bucket {
        union {
            Cell inlineMembers[inlineCapacity];
            Cell* block;
        } storage;
        std::uint32_t sizeAndHeapFlag;

        bool isHeap() const noexcept { return (sizeAndHeapFlag & heapFlag) != 0; }
        std::uint32_t size() const noexcept { return sizeAndHeapFlag & maxSize; }
        void setSize(std::uint32_t size) noexcept {
            sizeAndHeapFlag = (sizeAndHeapFlag & heapFlag) | size;
        }
        std::uint32_t capacity() const noexcept {
            return isHeap() ? static_cast<std::uint32_t>(storage.block[0]) : inlineCapacity;
        }
        Cell* data() noexcept { return isHeap() ? storage.block + 1 : storage.inlineMembers; }
        const Cell* data() const noexcept { return isHeap() ? storage.block + 1 : storage.inlineMembers; }
    };

    using MemberTable = detail::FlatTable<Position>;
    using GroupTable = detail::FlatTable<Bucket>;

    Bucket copyBucket(const Bucket& source, std::uint32_t capacity);
    void releaseBucket(const Bucket& bucket) noexcept;
    void releaseSupersededBuckets(GroupTable& old, const GroupTable& retained) noexcept;
    void prepareAppend(Cell key, bool retireSource);
    std::uint32_t append(Cell member, Cell key) noexcept;
    void detach(Position position) noexcept;

    std::pmr::memory_resource* memory_;
    MemberTable members_;
    GroupTable groups_;
    std::size_t bucketBytes_ = 0;
};

}
