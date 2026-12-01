#pragma once

#include "index.hpp"

#include <cstddef>
#include <cstdint>
#include <memory_resource>
#include <span>

namespace omp_index {

using OwnerId = void*;

struct Handle {
    std::uint32_t slot{};
    std::uint64_t generation{};
};

struct Limits {
    std::size_t slots = 1024;
    std::size_t registriesPerOwner = 128;
    std::size_t pairsPerRegistry = 1048576;
    std::size_t pairsTotal = 2097152;
    std::size_t batchRows = 4096;
    std::size_t requestedBytes = 128 * 1024 * 1024;

    [[nodiscard]] bool valid() const noexcept;
};

struct ManagerStats {
    std::size_t owners{};
    std::size_t liveSlots{};
    std::size_t materializedSlots{};
    std::size_t slotCapacity{};
    std::size_t retiredSlots{};
    std::size_t pairs{};
    std::size_t requestedBytes{};
    std::size_t peakRequestedBytes{};
    std::uint64_t budgetRejections{};
    std::uint64_t allocationFailures{};
};

class Manager final {
public:
    explicit Manager(Limits limits = {},
        std::pmr::memory_resource* upstream = std::pmr::get_default_resource()) noexcept;
    ~Manager();

    Manager(const Manager&) = delete;
    Manager& operator=(const Manager&) = delete;

    [[nodiscard]] Status attach(OwnerId amx) noexcept;
    [[nodiscard]] bool attached(OwnerId amx) const noexcept;
    void detach(OwnerId amx) noexcept;
    void close() noexcept;

    [[nodiscard]] const Limits& limits() const noexcept { return limits_; }
    [[nodiscard]] ManagerStats stats() const noexcept;

    [[nodiscard]] Status create(OwnerId amx, Mode mode, Handle& inOut) noexcept;
    [[nodiscard]] Status destroy(OwnerId amx, Handle handle) noexcept;
    [[nodiscard]] Status resolve(OwnerId amx, Handle handle, const Index*& out) const noexcept;
    [[nodiscard]] Status clear(OwnerId amx, Handle handle) noexcept;
    [[nodiscard]] Status reserve(OwnerId amx, Handle handle, std::size_t capacity) noexcept;
    [[nodiscard]] Status shrink(OwnerId amx, Handle handle) noexcept;
    [[nodiscard]] Status swap(OwnerId amx, Handle left, Handle right) noexcept;

    [[nodiscard]] Status set(OwnerId amx, Handle handle, std::int32_t id,
        std::int32_t index, WriteMode mode) noexcept;
    [[nodiscard]] Status remove(OwnerId amx, Handle handle, std::int32_t id) noexcept;
    [[nodiscard]] Status removeIndex(OwnerId amx, Handle handle, std::int32_t index) noexcept;
    [[nodiscard]] Status removeIf(OwnerId amx, Handle handle, std::int32_t id,
        std::int32_t expected) noexcept;
    [[nodiscard]] Status compareExchange(OwnerId amx, Handle handle, std::int32_t id,
        std::int32_t expected, std::int32_t replacement) noexcept;
    [[nodiscard]] Status setMany(OwnerId amx, Handle handle, std::span<const std::int32_t> ids,
        std::span<const std::int32_t> indices, WriteMode mode, std::int32_t& failedRow) noexcept;
    [[nodiscard]] Status removeMany(OwnerId amx, Handle handle, std::span<const std::int32_t> ids,
        std::int32_t& failedRow) noexcept;

private:
    struct Owner {
        OwnerId amx{};
        Owner* next{};
        std::uint32_t firstSlot{};
        std::size_t liveSlots{};
    };

    struct Slot {
        Owner* owner{};
        Index* index{};
        std::uint64_t generation{1};
        std::uint32_t previous{};
        std::uint32_t next{};
    };

    class Budget final : public std::pmr::memory_resource {
    public:
        Budget(std::size_t limit, std::pmr::memory_resource* upstream) noexcept;

        std::size_t live{};
        std::size_t peak{};
        std::uint64_t rejections{};
        std::uint64_t failures{};

    private:
        void* do_allocate(std::size_t bytes, std::size_t alignment) override;
        void do_deallocate(void* address, std::size_t bytes, std::size_t alignment) override;
        bool do_is_equal(const std::pmr::memory_resource& other) const noexcept override;

        std::size_t limit_;
        std::pmr::memory_resource* upstream_;
    };

    friend class RegistryTestAccess;

    [[nodiscard]] Owner** ownerLink(OwnerId amx) noexcept;
    [[nodiscard]] Slot* find(Handle handle) const noexcept;
    [[nodiscard]] Status findOwned(OwnerId amx, Handle handle, Slot*& out) const noexcept;
    void growSlots();
    void release(std::uint32_t id) noexcept;
    [[nodiscard]] std::size_t countLimit(const Index& index) const noexcept;

    template<class Operation>
    [[nodiscard]] Status mutate(OwnerId amx, Handle handle, Operation operation) noexcept
    {
        Slot* slot;
        const auto resolved = findOwned(amx, handle, slot);
        if (resolved != Status::ok) {
            return resolved;
        }

        const auto before = slot->index->count();
        const auto status = operation(*slot->index);
        pairCount_ = pairCount_ - before + slot->index->count();
        return status;
    }

    Limits limits_;
    Budget budget_;
    std::uint32_t hashSeed_;
    Owner* owners_{};
    Slot* slots_{};
    std::uint32_t freeHead_{};
    std::size_t slotCount_{};
    std::size_t slotCapacity_{};
    std::size_t ownerCount_{};
    std::size_t liveSlots_{};
    std::size_t retiredSlots_{};
    std::size_t pairCount_{};
    bool closed_{};
};

} // namespace omp_index
