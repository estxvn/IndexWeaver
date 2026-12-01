#pragma once

#include "core/types.hpp"

#include <cassert>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <limits>
#include <memory>
#include <memory_resource>
#include <type_traits>
#include <utility>

namespace omp_index::detail {

template<class Value>
class FlatTable {
    static_assert(std::is_trivial_v<Value>);

public:
    FlatTable(std::pmr::memory_resource* memory, std::uint32_t seed) noexcept;
    ~FlatTable();
    FlatTable(const FlatTable&) = delete;
    FlatTable& operator=(const FlatTable&) = delete;

    std::size_t size() const noexcept { return size_; }
    std::size_t slots() const noexcept { return slots_; }
    std::size_t bytes() const noexcept;
    static std::size_t slotsFor(std::size_t pairs);

    bool get(std::int32_t key, Value& value) const noexcept;
    const Value* valueOf(std::int32_t key) const noexcept;
    Value* valueOf(std::int32_t key) noexcept;
    void put(std::int32_t key, Value value) noexcept;
    void erase(std::int32_t key) noexcept;
    void clear() noexcept;
    void rebuild(std::size_t slots, FlatTable& destination) const;
    void reserve(std::size_t pairs);
    void swapStorage(FlatTable& other) noexcept;

    template<class Visitor>
    void forEach(Visitor&& visit) {
        for (std::size_t slot = 0; slot < slots_; ++slot) {
            if (occupied_[slot]) {
                const auto key = entries_[slot].key;
                visit(key, entries_[slot].value);
            }
        }
    }

private:
    struct Entry { std::int32_t key; Value value; };
    static constexpr std::size_t bytesPerSlot = sizeof(Entry) + sizeof(unsigned char);

    static constexpr auto noSlot = std::numeric_limits<std::size_t>::max();

    static unsigned char fingerprint(std::uint32_t hash) noexcept {
        // The low bit leaves zero available as the empty marker.
        return static_cast<unsigned char>((hash >> 24) | 1U);
    }

    std::uint32_t hash(std::int32_t key) const noexcept;
    std::size_t find(std::int32_t key) const noexcept;

    std::pmr::memory_resource* memory_;
    std::uint32_t seed_;
    Entry* entries_ = nullptr;
    unsigned char* occupied_ = nullptr;
    std::size_t slots_ = 0;
    std::size_t size_ = 0;
};

template<class Value>
FlatTable<Value>::FlatTable(std::pmr::memory_resource* memory, std::uint32_t seed) noexcept
    : memory_(memory), seed_(seed) {}

template<class Value>
FlatTable<Value>::~FlatTable() {
    if (slots_ != 0) {
        memory_->deallocate(entries_, bytes(), alignof(Entry));
    }
}

template<class Value>
std::size_t FlatTable<Value>::bytes() const noexcept {
    return slots_ * bytesPerSlot;
}

template<class Value>
std::size_t FlatTable<Value>::slotsFor(std::size_t pairs) {
    if (pairs == 0) {
        return 0;
    }
    constexpr auto largest = std::numeric_limits<std::size_t>::max() / bytesPerSlot;
    std::size_t slots = 8;
    while (pairs > slots - slots / 4) {
        if (slots > largest / 2) {
            throw CapacityError{};
        }
        slots *= 2;
    }
    return slots;
}

template<class Value>
std::uint32_t FlatTable<Value>::hash(std::int32_t key) const noexcept {
    auto bits = static_cast<std::uint32_t>(key) ^ seed_;
    bits = (bits ^ (bits >> 16)) * UINT32_C(0x7feb352d);
    bits = (bits ^ (bits >> 15)) * UINT32_C(0x846ca68b);
    bits ^= bits >> 16;
    return bits;
}

template<class Value>
std::size_t FlatTable<Value>::find(std::int32_t key) const noexcept {
    if (slots_ == 0) {
        return noSlot;
    }
    const auto mask = slots_ - 1;
    const auto bits = hash(key);
    const auto tag = fingerprint(bits);
    for (auto slot = bits & mask; occupied_[slot]; slot = (slot + 1) & mask) {
        if (occupied_[slot] == tag && entries_[slot].key == key) {
            return slot;
        }
    }
    return noSlot;
}

template<class Value>
bool FlatTable<Value>::get(std::int32_t key, Value& value) const noexcept {
    const auto slot = find(key);
    if (slot == noSlot) {
        return false;
    }
    value = entries_[slot].value;
    return true;
}

template<class Value>
const Value* FlatTable<Value>::valueOf(std::int32_t key) const noexcept {
    const auto slot = find(key);
    return slot == noSlot ? nullptr : &entries_[slot].value;
}

template<class Value>
Value* FlatTable<Value>::valueOf(std::int32_t key) noexcept {
    const auto slot = find(key);
    return slot == noSlot ? nullptr : &entries_[slot].value;
}

template<class Value>
void FlatTable<Value>::put(std::int32_t key, Value value) noexcept {
    assert(slots_ != 0);
    const auto mask = slots_ - 1;
    const auto bits = hash(key);
    const auto tag = fingerprint(bits);
    auto slot = bits & mask;
    while (occupied_[slot]) {
        if (occupied_[slot] == tag && entries_[slot].key == key) {
            entries_[slot].value = value;
            return;
        }
        slot = (slot + 1) & mask;
    }
    assert(size_ < slots_ - slots_ / 4);
    entries_[slot] = {key, value};
    occupied_[slot] = tag;
    ++size_;
}

template<class Value>
void FlatTable<Value>::erase(std::int32_t key) noexcept {
    auto gap = find(key);
    if (gap == noSlot) {
        return;
    }
    const auto mask = slots_ - 1;
    for (auto slot = (gap + 1) & mask; occupied_[slot]; slot = (slot + 1) & mask) {
        const auto origin = hash(entries_[slot].key) & mask;
        // Move a row only if its probe from home runs through the current gap.
        if (((gap - origin) & mask) < ((slot - origin) & mask)) {
            entries_[gap] = entries_[slot];
            occupied_[gap] = occupied_[slot];
            gap = slot;
        }
    }
    occupied_[gap] = 0;
    --size_;
}

template<class Value>
void FlatTable<Value>::clear() noexcept {
    if (slots_ != 0) {
        std::memset(occupied_, 0, slots_);
    }
    size_ = 0;
}

template<class Value>
void FlatTable<Value>::rebuild(std::size_t slots, FlatTable& destination) const {
    assert(destination.slots_ == 0);
    destination.seed_ = seed_;
    if (slots == 0) {
        assert(size_ == 0);
        return;
    }

    auto* block = static_cast<std::byte*>(memory_->allocate(slots * bytesPerSlot, alignof(Entry)));
    destination.entries_ = reinterpret_cast<Entry*>(block);
    destination.occupied_ = reinterpret_cast<unsigned char*>(block + slots * sizeof(Entry));
    destination.slots_ = slots;
    std::uninitialized_default_construct_n(destination.entries_, slots);
    std::memset(destination.occupied_, 0, slots);

    for (std::size_t slot = 0; slot < slots_; ++slot) {
        if (occupied_[slot]) {
            const auto& entry = entries_[slot];
            destination.put(entry.key, entry.value);
        }
    }
}

template<class Value>
void FlatTable<Value>::reserve(std::size_t pairs) {
    if (pairs > slots_ - slots_ / 4) {
        FlatTable replacement(memory_, seed_);
        rebuild(slotsFor(pairs), replacement);
        swapStorage(replacement);
    }
}

template<class Value>
void FlatTable<Value>::swapStorage(FlatTable& other) noexcept {
    assert(memory_ == other.memory_);
    std::swap(seed_, other.seed_);
    std::swap(entries_, other.entries_);
    std::swap(occupied_, other.occupied_);
    std::swap(slots_, other.slots_);
    std::swap(size_, other.size_);
}

}
