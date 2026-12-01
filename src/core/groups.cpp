#include "core/groups.hpp"

#include <algorithm>
#include <cassert>
#include <limits>
#include <memory>
#include <utility>

namespace omp_index {

GroupIndex::GroupIndex(std::pmr::memory_resource* memory, std::uint32_t seed) noexcept
    : memory_(memory), members_(memory, seed), groups_(memory, seed ^ UINT32_C(0x9e3779b9)) {}

GroupIndex::~GroupIndex() {
    groups_.forEach([this](Cell, const Bucket& bucket) { releaseBucket(bucket); });
}

GroupStats GroupIndex::stats() const noexcept {
    return {members_.slots(), groups_.slots(), groups_.size(),
            members_.bytes() + groups_.bytes() + bucketBytes_};
}

Status GroupIndex::getKey(Cell member, Cell& key) const noexcept {
    const auto* position = members_.valueOf(member);
    if (position == nullptr) {
        return Status::not_found;
    }
    key = position->key;
    return Status::ok;
}

Status GroupIndex::set(Cell member, Cell key, WriteMode mode, std::size_t countLimit) noexcept {
    if (!detail::validWriteMode(mode)) {
        return Status::invalid_argument;
    }

    auto* previous = members_.valueOf(member);
    const auto condition = detail::validateWrite(previous != nullptr, mode);
    if (condition != Status::ok) {
        return condition;
    }
    if (previous != nullptr && previous->key == key) {
        return Status::ok;
    }
    if (previous == nullptr && count() >= std::min(countLimit, static_cast<std::size_t>(maxSize))) {
        return Status::capacity;
    }

    try {
        if (previous == nullptr) {
            members_.reserve(count() + 1);
        }

        const bool retireSource = previous != nullptr && groups_.valueOf(previous->key)->size() == 1;
        prepareAppend(key, retireSource);
    } catch (...) {
        return detail::allocationStatus();
    }

    // The destination has room before a member is removed from its original group.
    if (previous != nullptr) {
        detach(*previous);
        *previous = Position{key, append(member, key)};
    } else {
        members_.put(member, Position{key, append(member, key)});
    }
    return Status::ok;
}

Status GroupIndex::remove(Cell member) noexcept {
    const auto* position = members_.valueOf(member);
    if (position == nullptr) {
        return Status::not_found;
    }
    detach(*position);
    members_.erase(member);
    return Status::ok;
}

Status GroupIndex::read(Cell key, std::size_t offset, std::span<Cell> output,
                        std::size_t& written, std::size_t& total) const noexcept {
    const auto* bucket = groups_.valueOf(key);
    total = bucket == nullptr ? 0 : bucket->size();
    written = offset >= total ? 0 : std::min(output.size(), total - offset);
    if (written != 0) {
        std::copy_n(bucket->data() + offset, written, output.data());
    }
    return Status::ok;
}

Status GroupIndex::clear() noexcept {
    groups_.forEach([this](Cell, const Bucket& bucket) { releaseBucket(bucket); });
    groups_.clear();
    members_.clear();
    return Status::ok;
}

Status GroupIndex::shrink() noexcept {
    MemberTable preparedMembers(memory_, 0);
    GroupTable preparedGroups(memory_, 0);
    try {
        const auto memberSlots = MemberTable::slotsFor(count());
        const auto groupSlots = GroupTable::slotsFor(groups_.size());
        const bool resizeMembers = memberSlots != members_.slots();
        bool resizeGroups = groupSlots != groups_.slots();
        if (!resizeGroups) {
            groups_.forEach([&resizeGroups](Cell, const Bucket& bucket) {
                resizeGroups |= bucket.isHeap() &&
                    (bucket.size() <= inlineCapacity || bucket.size() < bucket.capacity());
            });
        }
        if (resizeMembers) {
            members_.rebuild(memberSlots, preparedMembers);
        }
        if (resizeGroups) {
            // The candidate table initially borrows the current buffers.
            groups_.rebuild(groupSlots, preparedGroups);
            preparedGroups.forEach([this](Cell, Bucket& bucket) {
                if (bucket.isHeap() &&
                    (bucket.size() <= inlineCapacity || bucket.size() < bucket.capacity())) {
                    bucket = copyBucket(bucket, bucket.size());
                }
            });
        }

        if (resizeMembers) {
            members_.swapStorage(preparedMembers);
        }
        if (resizeGroups) {
            groups_.swapStorage(preparedGroups);
            releaseSupersededBuckets(preparedGroups, groups_);
        }
        return Status::ok;
    } catch (...) {
        releaseSupersededBuckets(preparedGroups, groups_);
        return detail::allocationStatus();
    }
}

Status GroupIndex::swap(GroupIndex& other) noexcept {
    if (memory_ != other.memory_) {
        return Status::invalid_argument;
    }
    members_.swapStorage(other.members_);
    groups_.swapStorage(other.groups_);
    std::swap(bucketBytes_, other.bucketBytes_);
    return Status::ok;
}

GroupIndex::Bucket GroupIndex::copyBucket(const Bucket& source, std::uint32_t capacity) {
    assert(capacity >= source.size());
    Bucket result{};
    if (capacity > inlineCapacity) {
        const auto slots = std::size_t{capacity} + 1;
        if (slots > std::numeric_limits<std::size_t>::max() / sizeof(Cell)) {
            throw CapacityError{};
        }

        auto* block = std::pmr::polymorphic_allocator<Cell>{memory_}.allocate(slots);
        std::uninitialized_default_construct_n(block, slots);
        block[0] = static_cast<Cell>(capacity);
        result.storage.block = block;
        result.sizeAndHeapFlag = heapFlag;
        bucketBytes_ += slots * sizeof(Cell);
    }
    std::copy_n(source.data(), source.size(), result.data());
    result.setSize(source.size());
    return result;
}

void GroupIndex::releaseBucket(const Bucket& bucket) noexcept {
    if (bucket.isHeap()) {
        const auto slots = std::size_t{bucket.capacity()} + 1;
        bucketBytes_ -= slots * sizeof(Cell);
        std::pmr::polymorphic_allocator<Cell>{memory_}.deallocate(bucket.storage.block, slots);
    }
}

void GroupIndex::releaseSupersededBuckets(GroupTable& old, const GroupTable& retained) noexcept {
    old.forEach([this, &retained](Cell key, const Bucket& bucket) {
        if (!bucket.isHeap()) {
            return;
        }
        const auto* remaining = retained.valueOf(key);
        if (remaining == nullptr || !remaining->isHeap() || remaining->storage.block != bucket.storage.block) {
            releaseBucket(bucket);
        }
    });
}

void GroupIndex::prepareAppend(Cell key, bool retireSource) {
    auto* target = groups_.valueOf(key);
    if (target == nullptr) {
        if (!retireSource) {
            groups_.reserve(groups_.size() + 1);
        }
    } else if (target->size() == target->capacity()) {
        if (target->size() == maxSize) {
            throw CapacityError{};
        }
        const auto next = target->capacity() > maxSize / 2 ? maxSize : target->capacity() * 2;
        const auto prepared = copyBucket(*target, next);
        releaseBucket(*target);
        *target = prepared;
    }
}

std::uint32_t GroupIndex::append(Cell member, Cell key) noexcept {
    auto* bucket = groups_.valueOf(key);
    if (bucket == nullptr) {
        Bucket singleton{};
        singleton.storage.inlineMembers[0] = member;
        singleton.setSize(1);
        groups_.put(key, singleton);
        return 0;
    }

    const auto offset = bucket->size();
    assert(offset < bucket->capacity());
    bucket->data()[offset] = member;
    bucket->setSize(offset + 1);
    return offset;
}

void GroupIndex::detach(Position position) noexcept {
    auto* bucket = groups_.valueOf(position.key);
    assert(bucket != nullptr);
    assert(position.offset < bucket->size());
    const auto last = bucket->size() - 1;
    if (position.offset != last) {
        auto* entries = bucket->data();
        const auto moved = entries[last];
        entries[position.offset] = moved;
        auto* memberPosition = members_.valueOf(moved);
        assert(memberPosition != nullptr);
        memberPosition->offset = position.offset;
    }
    if (last == 0) {
        releaseBucket(*bucket);
        groups_.erase(position.key);
    } else {
        bucket->setSize(last);
    }
}

}
