#include "registry.hpp"

#include <algorithm>
#include <cassert>
#include <chrono>
#include <limits>
#include <memory>
#include <new>

namespace omp_index {
namespace {

void incrementUnlessSaturated(std::uint64_t& counter) noexcept
{
    if (counter != std::numeric_limits<std::uint64_t>::max()) {
        ++counter;
    }
}

std::uint32_t registrySeed(const void* manager) noexcept
{
    const auto time = std::chrono::steady_clock::now().time_since_epoch().count();
    const auto bits = static_cast<std::uint64_t>(time)
        ^ static_cast<std::uint64_t>(reinterpret_cast<std::uintptr_t>(manager));
    return static_cast<std::uint32_t>(bits ^ (bits >> 32));
}

} // namespace

bool Limits::valid() const noexcept
{
    constexpr auto maxCell = static_cast<std::size_t>(std::numeric_limits<std::int32_t>::max());
    return slots > 0 && slots <= maxCell && registriesPerOwner > 0 && registriesPerOwner <= slots
        && pairsPerRegistry > 0 && pairsPerRegistry <= maxCell && pairsTotal > 0 && pairsTotal <= maxCell
        && batchRows > 0 && batchRows <= maxCell && requestedBytes > 0;
}

Manager::Budget::Budget(std::size_t limit, std::pmr::memory_resource* upstream) noexcept
    : limit_(limit), upstream_(upstream ? upstream : std::pmr::get_default_resource())
{
}

void* Manager::Budget::do_allocate(std::size_t bytes, std::size_t alignment)
{
    if (bytes > limit_ - live) {
        incrementUnlessSaturated(rejections);
        throw CapacityError{};
    }

    void* address;
    try {
        address = upstream_->allocate(bytes, alignment);
    } catch (const std::bad_alloc&) {
        incrementUnlessSaturated(failures);
        throw;
    }
    live += bytes;
    peak = std::max(peak, live);
    return address;
}

void Manager::Budget::do_deallocate(void* address, std::size_t bytes, std::size_t alignment)
{
    assert(bytes <= live);
    upstream_->deallocate(address, bytes, alignment);
    live -= bytes;
}

bool Manager::Budget::do_is_equal(const std::pmr::memory_resource& other) const noexcept
{
    return this == &other;
}

Manager::Manager(Limits limits, std::pmr::memory_resource* upstream) noexcept
    : limits_(limits), budget_(limits.requestedBytes, upstream), hashSeed_(registrySeed(this))
{
}

Manager::~Manager()
{
    close();
}

Manager::Owner** Manager::ownerLink(OwnerId amx) noexcept
{
    auto** link = &owners_;
    while (*link && (*link)->amx != amx) {
        link = &(*link)->next;
    }
    return link;
}

bool Manager::attached(OwnerId amx) const noexcept
{
    for (const auto* owner = owners_; owner; owner = owner->next) {
        if (owner->amx == amx) {
            return true;
        }
    }
    return false;
}

Status Manager::attach(OwnerId amx) noexcept
{
    if (!amx || !limits_.valid()) {
        return Status::invalid_argument;
    }
    if (closed_) {
        return Status::internal;
    }

    detach(amx);
    try {
        auto* memory = static_cast<Owner*>(budget_.allocate(sizeof(Owner), alignof(Owner)));
        owners_ = std::construct_at(memory, Owner{amx, owners_});
        ++ownerCount_;
        return Status::ok;
    } catch (const CapacityError&) {
        return Status::capacity;
    } catch (const std::bad_alloc&) {
        return Status::allocation;
    } catch (...) {
        return Status::internal;
    }
}

void Manager::detach(OwnerId amx) noexcept
{
    auto** link = ownerLink(amx);
    auto* owner = *link;
    if (!owner) {
        return;
    }

    while (owner->firstSlot != 0) {
        release(owner->firstSlot);
    }
    *link = owner->next;
    std::destroy_at(owner);
    budget_.deallocate(owner, sizeof(Owner), alignof(Owner));
    --ownerCount_;
}

void Manager::close() noexcept
{
    closed_ = true;
    while (owners_) {
        detach(owners_->amx);
    }
    if (slots_) {
        std::destroy_n(slots_, slotCapacity_);
        budget_.deallocate(slots_, slotCapacity_ * sizeof(Slot), alignof(Slot));
        slots_ = nullptr;
    }
    slotCapacity_ = 0;
    slotCount_ = 0;
    retiredSlots_ = 0;
    freeHead_ = 0;
}

ManagerStats Manager::stats() const noexcept
{
    return {ownerCount_, liveSlots_, slotCount_, slotCapacity_, retiredSlots_, pairCount_,
        budget_.live, budget_.peak, budget_.rejections, budget_.failures};
}

Manager::Slot* Manager::find(Handle handle) const noexcept
{
    if (handle.slot == 0 || handle.slot > slotCount_ || handle.generation == 0) {
        return nullptr;
    }
    auto& slot = slots_[handle.slot - 1];
    return slot.index && slot.generation == handle.generation ? &slot : nullptr;
}

Status Manager::findOwned(OwnerId amx, Handle handle, Slot*& out) const noexcept
{
    if (!amx || closed_) {
        return Status::internal;
    }
    auto* slot = find(handle);
    if (!slot) {
        return Status::invalid_handle;
    }
    if (slot->owner->amx != amx) {
        return Status::wrong_owner;
    }
    out = slot;
    return Status::ok;
}

Status Manager::resolve(OwnerId amx, Handle handle, const Index*& out) const noexcept
{
    Slot* slot;
    const auto status = findOwned(amx, handle, slot);
    if (status == Status::ok) {
        out = slot->index;
    }
    return status;
}

void Manager::growSlots()
{
    const auto capacity = slotCapacity_ == 0 ? std::min<std::size_t>(limits_.slots, 8)
        : std::min(limits_.slots, slotCapacity_ * 2);
    if (capacity <= slotCapacity_ || capacity > std::numeric_limits<std::size_t>::max() / sizeof(Slot)) {
        throw CapacityError{};
    }

    auto* replacement = static_cast<Slot*>(budget_.allocate(capacity * sizeof(Slot), alignof(Slot)));
    std::uninitialized_value_construct_n(replacement, capacity);
    if (slots_) {
        std::copy_n(slots_, slotCount_, replacement);
        std::destroy_n(slots_, slotCapacity_);
        budget_.deallocate(slots_, slotCapacity_ * sizeof(Slot), alignof(Slot));
    }
    slots_ = replacement;
    slotCapacity_ = capacity;
}

Status Manager::create(OwnerId amx, Mode mode, Handle& inOut) noexcept
{
    if (mode != Mode::direct && mode != Mode::bidirectional) {
        return Status::invalid_argument;
    }
    auto* owner = *ownerLink(amx);
    if (!owner || closed_) {
        return Status::internal;
    }
    if (const auto* existing = find(inOut)) {
        return existing->owner == owner ? Status::conflict : Status::wrong_owner;
    }
    if (owner->liveSlots >= limits_.registriesPerOwner || (freeHead_ == 0 && slotCount_ == limits_.slots)) {
        return Status::capacity;
    }

    Index* index = nullptr;
    try {
        index = static_cast<Index*>(budget_.allocate(sizeof(Index), alignof(Index)));
        if (freeHead_ == 0 && slotCount_ == slotCapacity_) {
            growSlots();
        }
    } catch (const CapacityError&) {
        if (index) {
            budget_.deallocate(index, sizeof(Index), alignof(Index));
        }
        return Status::capacity;
    } catch (const std::bad_alloc&) {
        if (index) {
            budget_.deallocate(index, sizeof(Index), alignof(Index));
        }
        return Status::allocation;
    } catch (...) {
        if (index) {
            budget_.deallocate(index, sizeof(Index), alignof(Index));
        }
        return Status::internal;
    }

    std::uint32_t id;
    if (freeHead_ == 0) {
        id = static_cast<std::uint32_t>(++slotCount_);
    } else {
        id = freeHead_;
        freeHead_ = slots_[id - 1].next;
    }

    auto& slot = slots_[id - 1];
    slot.owner = owner;
    slot.index = std::construct_at(index, mode, &budget_, hashSeed_ ^ id);
    slot.previous = 0;
    slot.next = owner->firstSlot;
    if (owner->firstSlot != 0) {
        slots_[owner->firstSlot - 1].previous = id;
    }
    owner->firstSlot = id;
    ++owner->liveSlots;
    ++liveSlots_;
    inOut = {id, slot.generation};
    return Status::ok;
}

void Manager::release(std::uint32_t id) noexcept
{
    auto& slot = slots_[id - 1];
    auto* owner = slot.owner;
    assert(owner && slot.index);
    if (slot.previous == 0) {
        owner->firstSlot = slot.next;
    } else {
        slots_[slot.previous - 1].next = slot.next;
    }
    if (slot.next != 0) {
        slots_[slot.next - 1].previous = slot.previous;
    }

    pairCount_ -= slot.index->count();
    std::destroy_at(slot.index);
    budget_.deallocate(slot.index, sizeof(Index), alignof(Index));
    slot.index = nullptr;
    slot.owner = nullptr;
    slot.previous = 0;
    --owner->liveSlots;
    --liveSlots_;

    if (slot.generation == std::numeric_limits<std::uint64_t>::max()) {
        slot.next = 0;
        ++retiredSlots_;
    } else {
        ++slot.generation;
        slot.next = freeHead_;
        freeHead_ = id;
    }
}

Status Manager::destroy(OwnerId amx, Handle handle) noexcept
{
    Slot* slot;
    const auto status = findOwned(amx, handle, slot);
    if (status == Status::ok) {
        release(handle.slot);
    }
    return status;
}

std::size_t Manager::countLimit(const Index& index) const noexcept
{
    const auto usedByOtherRegistries = pairCount_ - index.count();
    return std::min(limits_.pairsPerRegistry, limits_.pairsTotal - usedByOtherRegistries);
}

Status Manager::clear(OwnerId amx, Handle handle) noexcept
{
    return mutate(amx, handle, [](Index& index) { return index.clear(); });
}

Status Manager::reserve(OwnerId amx, Handle handle, std::size_t capacity) noexcept
{
    return mutate(amx, handle, [&](Index& index) {
        return capacity <= limits_.pairsPerRegistry ? index.reserve(capacity) : Status::capacity;
    });
}

Status Manager::shrink(OwnerId amx, Handle handle) noexcept
{
    return mutate(amx, handle, [](Index& index) { return index.shrink(); });
}

Status Manager::swap(OwnerId amx, Handle left, Handle right) noexcept
{
    Slot* lhs;
    const auto leftStatus = findOwned(amx, left, lhs);
    if (leftStatus != Status::ok) {
        return leftStatus;
    }
    Slot* rhs;
    const auto rightStatus = findOwned(amx, right, rhs);
    return rightStatus == Status::ok ? lhs->index->swap(*rhs->index) : rightStatus;
}

Status Manager::set(OwnerId amx, Handle handle, std::int32_t id, std::int32_t index, WriteMode mode) noexcept
{
    return mutate(amx, handle, [&](Index& record) { return record.set(id, index, mode, countLimit(record)); });
}

Status Manager::remove(OwnerId amx, Handle handle, std::int32_t id) noexcept
{
    return mutate(amx, handle, [&](Index& index) { return index.remove(id); });
}

Status Manager::removeIndex(OwnerId amx, Handle handle, std::int32_t index) noexcept
{
    return mutate(amx, handle, [&](Index& record) { return record.removeIndex(index); });
}

Status Manager::removeIf(OwnerId amx, Handle handle, std::int32_t id, std::int32_t expected) noexcept
{
    return mutate(amx, handle, [&](Index& index) { return index.removeIf(id, expected); });
}

Status Manager::compareExchange(OwnerId amx, Handle handle, std::int32_t id,
    std::int32_t expected, std::int32_t replacement) noexcept
{
    return mutate(amx, handle, [&](Index& index) { return index.compareExchange(id, expected, replacement); });
}

Status Manager::setMany(OwnerId amx, Handle handle, std::span<const std::int32_t> ids,
    std::span<const std::int32_t> indices, WriteMode mode, std::int32_t& failedRow) noexcept
{
    return mutate(amx, handle, [&](Index& index) {
        return ids.size() <= limits_.batchRows && indices.size() <= limits_.batchRows
            ? index.setMany(ids, indices, mode, failedRow, countLimit(index)) : Status::capacity;
    });
}

Status Manager::removeMany(OwnerId amx, Handle handle, std::span<const std::int32_t> ids,
    std::int32_t& failedRow) noexcept
{
    return mutate(amx, handle, [&](Index& index) {
        return ids.size() <= limits_.batchRows ? index.removeMany(ids, failedRow) : Status::capacity;
    });
}

} // namespace omp_index
