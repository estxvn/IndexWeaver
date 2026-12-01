#pragma once

#include <cstddef>
#include <cstdint>
#include <exception>
#include <memory_resource>
#include <span>

namespace omp_index {

enum class Status : std::int32_t {
    ok = 0,
    invalid_argument = -1,
    invalid_handle = -2,
    wrong_owner = -3,
    not_found = -4,
    duplicate_id = -5,
    occupied_index = -6,
    mode = -7,
    conflict = -8,
    allocation = -9,
    capacity = -10,
    internal = -11,
};

enum class Mode : std::int32_t { direct = 0, bidirectional = 1 };
enum class WriteMode : std::int32_t { upsert = 0, insert_only = 1, update_only = 2 };

struct CapacityError final : std::exception {
    const char* what() const noexcept override { return "omp-index capacity exceeded"; }
};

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
    class Table {
    public:
        Table(std::pmr::memory_resource* memory, std::uint32_t seed) noexcept;
        ~Table();
        Table(const Table&) = delete;
        Table& operator=(const Table&) = delete;

        std::size_t size() const noexcept { return size_; }
        std::size_t slots() const noexcept { return slots_; }
        std::size_t bytes() const noexcept;
        static std::size_t slotsFor(std::size_t pairs);

        bool get(std::int32_t key, std::int32_t& value) const noexcept;
        std::int32_t* valueOf(std::int32_t key) noexcept;
        void put(std::int32_t key, std::int32_t value) noexcept;
        void erase(std::int32_t key) noexcept;
        void clear() noexcept;
        void rebuild(std::size_t slots, Table& destination) const;
        void reserve(std::size_t pairs);
        void swapStorage(Table& other) noexcept;

    private:
        struct Entry { std::int32_t key, value; };
        static constexpr std::size_t bytesPerSlot = sizeof(Entry) + sizeof(unsigned char);

        std::uint32_t hash(std::int32_t key) const noexcept;
        std::size_t find(std::int32_t key) const noexcept;

        std::pmr::memory_resource* memory_;
        std::uint32_t seed_;
        Entry* entries_ = nullptr;
        unsigned char* occupied_ = nullptr;
        std::size_t slots_ = 0;
        std::size_t size_ = 0;
    };

    void erasePair(std::int32_t id, std::int32_t index) noexcept;
    void replace(std::int32_t id, std::int32_t& current, std::int32_t replacement) noexcept;

    Mode mode_;
    std::pmr::memory_resource* memory_;
    Table forward_;
    Table reverse_;
};

}
