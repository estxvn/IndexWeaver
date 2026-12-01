#include "core/index.hpp"

#include <algorithm>
#include <cassert>
#include <cstring>
#include <limits>
#include <memory>
#include <new>
#include <type_traits>
#include <utility>

namespace omp_index {
namespace {

constexpr auto noSlot = std::numeric_limits<std::size_t>::max();
constexpr auto maxRowCount = static_cast<std::size_t>(std::numeric_limits<std::int32_t>::max());

Status allocationStatus() noexcept {
    try {
        throw;
    } catch (const CapacityError&) {
        return Status::capacity;
    } catch (const std::bad_alloc&) {
        return Status::allocation;
    } catch (...) {
        return Status::internal;
    }
}

bool validWriteMode(WriteMode mode) noexcept {
    return mode == WriteMode::upsert || mode == WriteMode::insert_only || mode == WriteMode::update_only;
}

Status validateWrite(bool exists, WriteMode mode) noexcept {
    if (exists && mode == WriteMode::insert_only) {
        return Status::duplicate_id;
    }
    if (!exists && mode == WriteMode::update_only) {
        return Status::not_found;
    }
    return Status::ok;
}

// A raw PMR allocation keeps the fallible work out of checked-container constructors.
template<class T>
class Scratch final {
public:
    Scratch(std::pmr::memory_resource* memory, std::size_t size)
        : allocator_(memory), size_(size) {
        static_assert(std::is_trivial_v<T>);
        if (size > std::numeric_limits<std::size_t>::max() / sizeof(T)) {
            throw CapacityError{};
        }
        data_ = allocator_.allocate(size);
        std::uninitialized_default_construct_n(data_, size_);
    }

    ~Scratch() { allocator_.deallocate(data_, size_); }
    Scratch(const Scratch&) = delete;
    Scratch& operator=(const Scratch&) = delete;

    T* data() noexcept { return data_; }
    T& operator[](std::size_t index) noexcept { return data_[index]; }

private:
    std::pmr::polymorphic_allocator<T> allocator_;
    std::size_t size_;
    T* data_;
};

struct Change {
    std::int32_t previous;
    bool exists;
    bool duplicateId;
    bool duplicateIndex;
};

struct Removal {
    std::size_t position;
    std::int32_t id;
};

unsigned char fingerprint(std::uint32_t hash) noexcept {
    // The low bit leaves zero available as the empty marker.
    return static_cast<unsigned char>((hash >> 24) | 1U);
}

}

Index::Table::Table(std::pmr::memory_resource* memory, std::uint32_t seed) noexcept
    : memory_(memory), seed_(seed) {}

Index::Table::~Table() {
    if (slots_ != 0) {
        memory_->deallocate(entries_, bytes(), alignof(Entry));
    }
}

std::size_t Index::Table::bytes() const noexcept {
    return slots_ * bytesPerSlot;
}

std::size_t Index::Table::slotsFor(std::size_t pairs) {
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

std::uint32_t Index::Table::hash(std::int32_t key) const noexcept {
    auto bits = static_cast<std::uint32_t>(key) ^ seed_;
    bits = (bits ^ (bits >> 16)) * UINT32_C(0x7feb352d);
    bits = (bits ^ (bits >> 15)) * UINT32_C(0x846ca68b);
    bits ^= bits >> 16;
    return bits;
}

std::size_t Index::Table::find(std::int32_t key) const noexcept {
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

bool Index::Table::get(std::int32_t key, std::int32_t& value) const noexcept {
    const auto slot = find(key);
    if (slot == noSlot) {
        return false;
    }
    value = entries_[slot].value;
    return true;
}

std::int32_t* Index::Table::valueOf(std::int32_t key) noexcept {
    const auto slot = find(key);
    return slot == noSlot ? nullptr : &entries_[slot].value;
}

void Index::Table::put(std::int32_t key, std::int32_t value) noexcept {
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

void Index::Table::erase(std::int32_t key) noexcept {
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

void Index::Table::clear() noexcept {
    if (slots_ != 0) {
        std::memset(occupied_, 0, slots_);
    }
    size_ = 0;
}

void Index::Table::rebuild(std::size_t slots, Table& destination) const {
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

void Index::Table::reserve(std::size_t pairs) {
    if (pairs > slots_ - slots_ / 4) {
        Table replacement(memory_, seed_);
        rebuild(slotsFor(pairs), replacement);
        swapStorage(replacement);
    }
}

void Index::Table::swapStorage(Table& other) noexcept {
    assert(memory_ == other.memory_);
    std::swap(seed_, other.seed_);
    std::swap(entries_, other.entries_);
    std::swap(occupied_, other.occupied_);
    std::swap(slots_, other.slots_);
    std::swap(size_, other.size_);
}

Index::Index(Mode mode, std::pmr::memory_resource* memory, std::uint32_t seed) noexcept
    : mode_(mode), memory_(memory), forward_(memory, seed), reverse_(memory, seed ^ UINT32_C(0x9e3779b9)) {}

IndexStats Index::stats() const noexcept {
    return {forward_.slots(), reverse_.slots(), forward_.bytes() + reverse_.bytes()};
}

Status Index::get(std::int32_t id, std::int32_t& index) const noexcept {
    return forward_.get(id, index) ? Status::ok : Status::not_found;
}

Status Index::getId(std::int32_t index, std::int32_t& id) const noexcept {
    if (index < 0) {
        return Status::invalid_argument;
    }
    if (mode_ != Mode::bidirectional) {
        return Status::mode;
    }
    return reverse_.get(index, id) ? Status::ok : Status::not_found;
}

Status Index::set(std::int32_t id, std::int32_t index, WriteMode mode, std::size_t countLimit) noexcept {
    if (index < 0 || !validWriteMode(mode)) {
        return Status::invalid_argument;
    }

    auto* current = forward_.valueOf(id);
    if (const auto status = validateWrite(current != nullptr, mode); status != Status::ok) {
        return status;
    }

    std::int32_t owner;
    if (mode_ == Mode::bidirectional && reverse_.get(index, owner) && owner != id) {
        return Status::occupied_index;
    }
    if (current != nullptr) {
        replace(id, *current, index);
        return Status::ok;
    }
    if (count() >= countLimit) {
        return Status::capacity;
    }
    if (const auto status = reserve(count() + 1); status != Status::ok) {
        return status;
    }

    forward_.put(id, index);
    if (mode_ == Mode::bidirectional) {
        reverse_.put(index, id);
    }
    return Status::ok;
}

Status Index::compareExchange(std::int32_t id, std::int32_t expected, std::int32_t replacement) noexcept {
    if (expected < 0 || replacement < 0) {
        return Status::invalid_argument;
    }
    auto* current = forward_.valueOf(id);
    if (current == nullptr) {
        return Status::not_found;
    }
    if (*current != expected) {
        return Status::conflict;
    }
    std::int32_t owner;
    if (mode_ == Mode::bidirectional && reverse_.get(replacement, owner) && owner != id) {
        return Status::occupied_index;
    }
    replace(id, *current, replacement);
    return Status::ok;
}

void Index::replace(std::int32_t id, std::int32_t& current, std::int32_t replacement) noexcept {
    if (current == replacement) {
        return;
    }
    if (mode_ == Mode::bidirectional) {
        reverse_.erase(current);
        reverse_.put(replacement, id);
    }
    current = replacement;
}

Status Index::remove(std::int32_t id) noexcept {
    std::int32_t index;
    if (!forward_.get(id, index)) {
        return Status::not_found;
    }
    erasePair(id, index);
    return Status::ok;
}

Status Index::removeIndex(std::int32_t index) noexcept {
    std::int32_t id;
    const auto status = getId(index, id);
    if (status == Status::ok) {
        erasePair(id, index);
    }
    return status;
}

Status Index::removeIf(std::int32_t id, std::int32_t expected) noexcept {
    if (expected < 0) {
        return Status::invalid_argument;
    }
    std::int32_t current;
    if (!forward_.get(id, current)) {
        return Status::not_found;
    }
    if (current != expected) {
        return Status::conflict;
    }
    erasePair(id, current);
    return Status::ok;
}

void Index::erasePair(std::int32_t id, std::int32_t index) noexcept {
    forward_.erase(id);
    if (mode_ == Mode::bidirectional) {
        reverse_.erase(index);
    }
}

Status Index::clear() noexcept {
    forward_.clear();
    reverse_.clear();
    return Status::ok;
}

Status Index::reserve(std::size_t pairs) noexcept {
    try {
        forward_.reserve(pairs);
        if (mode_ == Mode::bidirectional) {
            reverse_.reserve(pairs);
        }
        return Status::ok;
    } catch (...) {
        return allocationStatus();
    }
}

Status Index::shrink() noexcept {
    try {
        const auto wanted = Table::slotsFor(count());
        const bool shrinkForward = wanted < forward_.slots();
        const bool shrinkReverse = wanted < reverse_.slots();
        // A replacement must hash with the seed of the table being rebuilt.
        Table forward(memory_, 0);
        Table reverse(memory_, 0);
        if (shrinkForward) {
            forward_.rebuild(wanted, forward);
        }
        if (shrinkReverse) {
            reverse_.rebuild(wanted, reverse);
        }
        if (shrinkForward) {
            forward_.swapStorage(forward);
        }
        if (shrinkReverse) {
            reverse_.swapStorage(reverse);
        }
        return Status::ok;
    } catch (...) {
        return allocationStatus();
    }
}

Status Index::swap(Index& other) noexcept {
    if (mode_ != other.mode_) {
        return Status::mode;
    }
    if (memory_ != other.memory_) {
        return Status::invalid_argument;
    }
    forward_.swapStorage(other.forward_);
    reverse_.swapStorage(other.reverse_);
    return Status::ok;
}

Status Index::setMany(std::span<const std::int32_t> ids, std::span<const std::int32_t> indexes,
                      WriteMode mode, std::int32_t& failedRow, std::size_t countLimit) noexcept {
    if (ids.size() != indexes.size() || !validWriteMode(mode)) {
        return Status::invalid_argument;
    }
    if (ids.size() > maxRowCount) {
        return Status::capacity;
    }
    if (ids.empty()) {
        failedRow = -1;
        return Status::ok;
    }

    try {
        const auto rows = ids.size();
        const bool bidirectional = mode_ == Mode::bidirectional;
        Scratch<Change> changes(memory_, rows);
        Scratch<std::size_t> order(memory_, bidirectional ? rows * 2 : rows);
        auto* byId = order.data();
        auto* byIndex = byId + rows;

        for (std::size_t row = 0; row < rows; ++row) {
            changes[row] = {};
            byId[row] = row;
            if (bidirectional) {
                byIndex[row] = row;
            }
        }

        const auto orderBy = [](const auto keys) {
            return [keys](std::size_t left, std::size_t right) noexcept {
                return keys[left] == keys[right] ? left < right : keys[left] < keys[right];
            };
        };
        std::sort(byId, byId + rows, orderBy(ids));
        for (std::size_t row = 1; row < rows; ++row) {
            if (ids[byId[row]] == ids[byId[row - 1]]) {
                changes[byId[row]].duplicateId = true;
            }
        }
        if (bidirectional) {
            std::sort(byIndex, byIndex + rows, orderBy(indexes));
            for (std::size_t row = 1; row < rows; ++row) {
                if (indexes[byIndex[row]] == indexes[byIndex[row - 1]]) {
                    changes[byIndex[row]].duplicateIndex = true;
                }
            }
        }

        const auto fail = [&failedRow](std::size_t row, Status status) noexcept {
            failedRow = static_cast<std::int32_t>(row);
            return status;
        };
        std::size_t additions = 0;
        for (std::size_t row = 0; row < rows; ++row) {
            auto& change = changes[row];
            if (indexes[row] < 0) {
                return fail(row, Status::invalid_argument);
            }
            if (change.duplicateId) {
                return fail(row, Status::duplicate_id);
            }
            change.exists = forward_.get(ids[row], change.previous);
            if (const auto status = validateWrite(change.exists, mode); status != Status::ok) {
                return fail(row, status);
            }
            if (change.duplicateIndex) {
                return fail(row, Status::occupied_index);
            }

            std::int32_t owner;
            if (bidirectional && reverse_.get(indexes[row], owner) && owner != ids[row]) {
                const auto* ownerRow = std::lower_bound(
                    byId, byId + rows, owner, [ids](std::size_t position, std::int32_t key) noexcept {
                        return ids[position] < key;
                    });
                if (ownerRow == byId + rows || ids[*ownerRow] != owner || indexes[*ownerRow] == indexes[row]) {
                    return fail(row, Status::occupied_index);
                }
            }

            additions += !change.exists;
        }

        if (additions != 0) {
            if (count() > countLimit || additions > countLimit - count()) {
                return Status::capacity;
            }
            if (const auto status = reserve(count() + additions); status != Status::ok) {
                return status;
            }
        }

        if (bidirectional) {
            for (std::size_t row = 0; row < rows; ++row) {
                if (changes[row].exists && changes[row].previous != indexes[row]) {
                    reverse_.erase(changes[row].previous);
                }
            }
        }
        for (std::size_t row = 0; row < rows; ++row) {
            forward_.put(ids[row], indexes[row]);
            if (bidirectional) {
                reverse_.put(indexes[row], ids[row]);
            }
        }
        failedRow = -1;
        return Status::ok;
    } catch (...) {
        return allocationStatus();
    }
}

Status Index::removeMany(std::span<const std::int32_t> ids, std::int32_t& failedRow) noexcept {
    if (ids.size() > maxRowCount) {
        return Status::capacity;
    }
    if (ids.empty()) {
        failedRow = -1;
        return Status::ok;
    }

    try {
        const auto rows = ids.size();
        Scratch<Removal> ordered(memory_, rows);
        for (std::size_t row = 0; row < rows; ++row) {
            ordered[row] = {row, ids[row]};
        }
        std::sort(ordered.data(), ordered.data() + rows, [](const Removal& left, const Removal& right) noexcept {
            return left.id == right.id ? left.position < right.position : left.id < right.id;
        });
        auto repeatedAt = rows;
        for (std::size_t row = 1; row < rows; ++row) {
            if (ordered[row].id == ordered[row - 1].id) {
                repeatedAt = std::min(repeatedAt, ordered[row].position);
            }
        }
        for (std::size_t row = 0; row < rows; ++row) {
            if (row == repeatedAt) {
                failedRow = static_cast<std::int32_t>(row);
                return Status::duplicate_id;
            }
            std::int32_t value;
            if (!forward_.get(ids[row], value)) {
                failedRow = static_cast<std::int32_t>(row);
                return Status::not_found;
            }
        }
        for (const auto id : ids) {
            remove(id);
        }
        failedRow = -1;
        return Status::ok;
    } catch (...) {
        return allocationStatus();
    }
}

}
