#include "core/groups.hpp"
#include "support/fault_memory.hpp"
#include "support/test.hpp"

#include <algorithm>
#include <array>
#include <limits>
#include <map>
#include <memory_resource>
#include <random>
#include <vector>

#define CHECK(...) ::omp_index::test::check((__VA_ARGS__), #__VA_ARGS__)

namespace {

using omp_index::GroupIndex;
using omp_index::Status;
using omp_index::WriteMode;
using omp_index::test::FaultMemory;

using Cell = std::int32_t;
using Model = std::map<Cell, Cell>;
constexpr auto unlimited = std::numeric_limits<std::size_t>::max();
constexpr auto low = std::numeric_limits<Cell>::min();
constexpr auto high = std::numeric_limits<Cell>::max();
constexpr auto upsert = WriteMode::upsert;
constexpr auto insertOnly = WriteMode::insert_only;
constexpr auto updateOnly = WriteMode::update_only;

std::vector<Cell> page(const GroupIndex& index, Cell key) {
    std::size_t written = unlimited;
    std::size_t total = unlimited;
    CHECK(index.read(key, 0, {}, written, total) == Status::ok);
    CHECK(written == 0);
    std::vector<Cell> result(total);
    CHECK(index.read(key, 0, result, written, total) == Status::ok);
    CHECK(written == result.size());
    CHECK(total == result.size());
    return result;
}

void expectKey(const GroupIndex& index, Cell member, Cell key) {
    Cell output = 99;
    CHECK(index.getKey(member, output) == Status::ok);
    CHECK(output == key);
}

void expectMissing(const GroupIndex& index, Cell member) {
    Cell output = 99;
    CHECK(index.getKey(member, output) == Status::not_found);
    CHECK(output == 99);
}

void matchGroups(const GroupIndex& index, const Model& expected) {
    CHECK(index.count() == expected.size());
    std::map<Cell, std::vector<Cell>> reversed;
    for (const auto& [member, key] : expected) {
        expectKey(index, member, key);
        reversed[key].push_back(member);
    }
    CHECK(index.stats().groupCount == reversed.size());
    for (const auto& [key, wanted] : reversed) {
        auto actual = page(index, key);
        std::ranges::sort(actual);
        CHECK(actual == wanted);
    }
}

void operationsAndPagination() {
    FaultMemory memory;
    GroupIndex index(&memory);
    CHECK(index.count() == 0);
    CHECK(index.stats().requestedBytes == 0);
    CHECK(memory.attempts == 0);

    std::array<Cell, 4> out = {77, 77, 77, 77};
    std::size_t written = unlimited;
    std::size_t total = unlimited;
    CHECK(index.read(low, 0, out, written, total) == Status::ok);
    CHECK(written == 0 && total == 0 && out[0] == 77);
    CHECK(index.remove(low) == Status::not_found);
    expectMissing(index, low);

    CHECK(index.set(low, high, insertOnly, 4) == Status::ok);
    const auto slabBytes = index.stats().requestedBytes;
    memory.remaining = 0;
    CHECK(index.set(high, high, insertOnly, 4) == Status::ok);
    CHECK(index.stats().requestedBytes == slabBytes);
    CHECK(index.set(0, high, upsert, 4) == Status::allocation);
    CHECK(index.stats().requestedBytes == slabBytes);
    memory.remaining = unlimited;
    CHECK(index.set(0, high, upsert, 4) == Status::ok);
    CHECK(index.stats().requestedBytes > slabBytes);
    CHECK(index.set(-11, low, upsert, 4) == Status::ok);
    CHECK(index.set(1, low, upsert, 4) == Status::capacity);
    CHECK(index.set(high, high, insertOnly, 4) == Status::duplicate_id);
    CHECK(index.set(high, high, updateOnly, 4) == Status::ok);
    CHECK(index.set(1, low, updateOnly, 4) == Status::not_found);
    CHECK(index.set(high, high, static_cast<WriteMode>(-7), 4) == Status::invalid_argument);
    CHECK(index.stats().groupCount == 2);
    const auto members = page(index, high);
    CHECK(members.size() == 3);
    CHECK(index.read(high, 1, std::span(out).first(1), written, total) == Status::ok);
    CHECK(written == 1 && total == 3 && out[0] == members[1] && out[1] == 77);
    CHECK(index.read(high, 2, {}, written, total) == Status::ok);
    CHECK(written == 0 && total == 3);
    CHECK(index.read(high, unlimited, out, written, total) == Status::ok);
    CHECK(written == 0 && total == 3 && out[0] == members[1] && out[1] == 77);

    // The last member has moved into the removed position. Moving that
    // member again exercises the lookup-table repair.
    CHECK(index.remove(members[1]) == Status::ok);
    CHECK(index.read(high, 1, out, written, total) == Status::ok);
    CHECK(written == 1 && total == 2 && out[1] == 77);
    CHECK(out[0] == members[0] || out[0] == members[2]);
    CHECK(index.set(members[2], low, updateOnly, 0) == Status::ok);
    CHECK(index.remove(-11) == Status::ok);
    matchGroups(index, {{members[2], low}, {members[0], high}});
    expectMissing(index, members[1]);
}

void paginationBoundaries() {
    FaultMemory memory;
    GroupIndex index(&memory);
    constexpr Cell key = 41;
    constexpr Cell sentinel = 77;
    constexpr std::array<Cell, 7> members{low, -30, -1, 0, 2, 40, high};
    for (const auto member : members) {
        CHECK(index.set(member, key, insertOnly, unlimited) == Status::ok);
    }
    memory.remaining = 0;
    const auto attempts = memory.attempts;
    const auto snapshot = page(index, key);
    CHECK(snapshot.size() == members.size());

    std::array<Cell, 3> out;
    std::vector<Cell> seen;
    std::size_t written = unlimited;
    std::size_t total = unlimited;
    for (std::size_t offset = 0; offset < members.size(); offset += out.size()) {
        out.fill(sentinel);
        CHECK(index.read(key, offset, out, written, total) == Status::ok);
        CHECK(written == std::min(out.size(), members.size() - offset));
        CHECK(total == members.size());
        const auto prefix = std::span(out).first(written);
        CHECK(std::ranges::equal(prefix, std::span(snapshot).subspan(offset, written)));
        for (const auto unused : std::span(out).subspan(written)) {
            CHECK(unused == sentinel);
        }
        seen.insert(seen.end(), prefix.begin(), prefix.end());
    }
    std::ranges::sort(seen);
    CHECK(std::ranges::equal(seen, members));

    for (const auto offset : {members.size(), members.size() + 1, unlimited}) {
        out.fill(sentinel);
        CHECK(index.read(key, offset, out, written, total) == Status::ok);
        CHECK(written == 0 && total == members.size());
        CHECK(std::ranges::all_of(out, [](Cell cell) { return cell == sentinel; }));
    }
    CHECK(index.read(key, members.size() - 1, {}, written, total) == Status::ok);
    CHECK(written == 0 && total == members.size());
    CHECK(memory.attempts == attempts);
}

void clearShrinkAndSwap() {
    FaultMemory memory;
    {
        GroupIndex first(&memory, 10);
        GroupIndex other(&memory, 12);
        FaultMemory differentMemory;
        GroupIndex foreign(&differentMemory);
        for (Cell member = 0; member < 4000; ++member) {
            CHECK(first.set(member, low, upsert, unlimited) == Status::ok);
        }
        for (Cell member = 4000; member < 8064; ++member) {
            CHECK(first.set(member, member, upsert, unlimited) == Status::ok);
        }
        CHECK(first.stats().groupCount == 4065);
        const auto members = page(first, low);
        CHECK(members.size() == 4000);
        std::array<Cell, 32> out;
        out.fill(-99);
        std::size_t written = unlimited;
        std::size_t total = unlimited;
        CHECK(first.read(low, 3970, out, written, total) == Status::ok);
        CHECK(written == 30 && total == 4000);
        CHECK(std::ranges::equal(std::span(out).first(written), std::span(members).subspan(3970)));
        CHECK(out[30] == -99 && out[31] == -99);
        auto sortedMembers = members;
        std::ranges::sort(sortedMembers);
        for (std::size_t position = 0; position < sortedMembers.size(); ++position) {
            CHECK(sortedMembers[position] == static_cast<Cell>(position));
        }
        CHECK(other.set(-5, 123, upsert, unlimited) == Status::ok);
        const auto before = first.stats().requestedBytes;
        CHECK(first.swap(foreign) == Status::invalid_argument);
        CHECK(first.swap(other) == Status::ok);
        CHECK(first.count() == 1 && other.count() == 8064);
        expectKey(first, -5, 123);
        expectKey(other, 1234, low);
        expectKey(other, 5000, 5000);
        CHECK(other.stats().requestedBytes == before);
        memory.remaining = 0;
        const auto attempts = memory.attempts;
        CHECK(other.clear() == Status::ok);
        CHECK(other.stats().requestedBytes < before);
        CHECK(other.stats().requestedBytes != 0);
        CHECK(other.shrink() == Status::ok);
        CHECK(other.stats().requestedBytes == 0);
        CHECK(memory.attempts == attempts);
    }
    CHECK(memory.outstanding == 0);
}

void allocationFailures() {
    for (const auto capacityFailure : {false, true}) {
        const auto rejection = capacityFailure ? Status::capacity : Status::allocation;
        for (std::size_t allocations = 0; allocations <= 2; ++allocations) {
            FaultMemory memory;
            GroupIndex index(&memory);
            Model reference;
            for (Cell member = 0; member < 6; ++member) {
                CHECK(index.set(member, member, insertOnly, 7) == Status::ok);
                reference[member] = member;
            }
            memory.remaining = allocations;
            memory.capacityFailure = capacityFailure;
            const auto result = index.set(6, 6, insertOnly, 7);
            CHECK(result == (allocations < 2 ? rejection : Status::ok));
            if (result == Status::ok) {
                reference[6] = 6;
            } else {
                expectMissing(index, 6);
                CHECK(page(index, 6).empty());
            }
            matchGroups(index, reference);
            CHECK(index.stats().requestedBytes == memory.outstanding);
        }

        FaultMemory memory;
        GroupIndex index(&memory);
        CHECK(index.set(1, low, upsert, 3) == Status::ok);
        CHECK(index.set(2, high, upsert, 3) == Status::ok);
        CHECK(index.set(3, high, upsert, 3) == Status::ok);
        const auto before = memory.outstanding;
        memory.remaining = 0;
        memory.capacityFailure = capacityFailure;
        CHECK(index.set(1, high, updateOnly, 3) == rejection);
        CHECK(memory.outstanding == before);
        matchGroups(index, {{1, low}, {2, high}, {3, high}});
        memory.remaining = 1;
        CHECK(index.set(1, high, updateOnly, 3) == Status::ok);
        CHECK(memory.remaining == 0);
        CHECK(page(index, low).empty());
        matchGroups(index, {{1, high}, {2, high}, {3, high}});
        const auto attempts = memory.attempts;
        CHECK(index.remove(2) == Status::ok);
        CHECK(index.clear() == Status::ok);
        CHECK(memory.attempts == attempts);
        CHECK(index.count() == 0 && index.stats().groupCount == 0);
        CHECK(index.stats().requestedBytes == before);
    }
}

void groupSlotReuseAndHeapGrowth() {
    FaultMemory memory;
    GroupIndex index(&memory, 200);
    for (Cell member = 0; member < 6; ++member) {
        CHECK(index.set(member, member, upsert, unlimited) == Status::ok);
    }
    memory.remaining = 0;
    CHECK(index.set(2, 18, updateOnly, 6) == Status::ok);
    expectKey(index, 2, 18);
    CHECK(page(index, 2).empty());

    // The current bucket now remains nonempty during the next move.
    CHECK(index.set(7, 18, upsert, 7) == Status::allocation);
    memory.remaining = unlimited;
    CHECK(index.set(7, 18, upsert, 7) == Status::ok);
    memory.remaining = 0;
    CHECK(index.set(7, 27, updateOnly, 7) == Status::allocation);
    matchGroups(index, {{0, 0}, {1, 1}, {2, 18}, {3, 3}, {4, 4}, {5, 5}, {7, 18}});

    for (std::size_t allocations = 0; allocations <= 2; ++allocations) {
        FaultMemory growingMemory;
        GroupIndex growing(&growingMemory);
        for (Cell i = 0; i < 6; ++i) {
            CHECK(growing.set(i, i < 4 ? low : high, upsert, 7) == Status::ok);
        }
        const auto snapshot = page(growing, low);
        growingMemory.remaining = allocations;
        const auto result = growing.set(8, low, upsert, 7);
        CHECK(result == (allocations < 2 ? Status::allocation : Status::ok));
        if (result == Status::ok) {
            expectKey(growing, 8, low);
            CHECK(page(growing, low).size() == 5);
        } else {
            expectMissing(growing, 8);
            CHECK(page(growing, low) == snapshot);
        }
        CHECK(growingMemory.outstanding == growing.stats().requestedBytes);
    }
}

void shrinkFailuresAndOrder() {
    for (std::size_t allocations = 0; allocations <= 4; ++allocations) {
        FaultMemory memory;
        {
            GroupIndex index(&memory, 94);
            Model reference;
            for (Cell key = 5; key < 8; ++key) {
                for (Cell slot = 0; slot < 19; ++slot) {
                    CHECK(index.set(key * 100 + slot, key, upsert, unlimited) == Status::ok);
                }
                const auto keep = key == 7 ? 1 : 4;
                for (Cell slot = 0; slot < keep; ++slot) {
                    reference[key * 100 + slot] = key;
                }
                for (Cell slot = keep; slot < 19; ++slot) {
                    CHECK(index.remove(key * 100 + slot) == Status::ok);
                }
            }
            for (Cell member = -64; member < 0; ++member) {
                CHECK(index.set(member, member, upsert, unlimited) == Status::ok);
            }
            for (Cell member = -64; member < 0; ++member) {
                CHECK(index.remove(member) == Status::ok);
            }
            const auto previously = index.stats();
            const std::array original = {page(index, 5), page(index, 6), page(index, 7)};

            memory.remaining = allocations;
            const auto result = index.shrink();
            const auto current = index.stats();
            CHECK(result == (allocations < 4 ? Status::allocation : Status::ok));
            if (result == Status::ok) {
                CHECK(current.requestedBytes < previously.requestedBytes);
                CHECK(current.memberSlots < previously.memberSlots);
                CHECK(current.groupSlots < previously.groupSlots);
            } else {
                CHECK(current.requestedBytes == previously.requestedBytes);
                CHECK(current.memberSlots == previously.memberSlots);
                CHECK(current.groupSlots == previously.groupSlots);
            }
            CHECK(current.requestedBytes == memory.outstanding);
            CHECK(page(index, 5) == original[0]);
            CHECK(page(index, 6) == original[1]);
            CHECK(page(index, 7) == original[2]);
            matchGroups(index, reference);
        }
        CHECK(memory.outstanding == 0);
    }
}

void randomReferenceModel() {
    auto* memory = std::pmr::new_delete_resource();
    GroupIndex index(memory, 114);
    Model reference;
    std::mt19937 random(9215);
    constexpr auto domain = 100;
    constexpr auto countLimit = 80;
    for (int step = 0; step < 24000; ++step) {
        const auto member = static_cast<Cell>(random() % domain) - domain / 2;
        const auto key = static_cast<Cell>(random() % 17) - 8;
        const auto found = reference.find(member);
        switch (random() % 6U) {
            case 0:
            case 1:
            case 2: {
                const auto mode = static_cast<WriteMode>(random() % 3U);
                auto expected = Status::ok;
                if (mode == insertOnly && found != reference.end()) {
                    expected = Status::duplicate_id;
                } else if (mode == updateOnly && found == reference.end()) {
                    expected = Status::not_found;
                } else if (found == reference.end() && reference.size() == countLimit) {
                    expected = Status::capacity;
                }
                CHECK(index.set(member, key, mode, countLimit) == expected);
                if (expected == Status::ok) {
                    reference[member] = key;
                }
                break;
            }
            case 3:
            case 4:
                CHECK(index.remove(member) == (reference.erase(member) ? Status::ok : Status::not_found));
                break;
            case 5:
                if (found == reference.end()) {
                    expectMissing(index, member);
                } else {
                    expectKey(index, member, found->second);
                }
                break;
        }
        if (step % 61 == 0) {
            const auto before = page(index, key);
            CHECK(index.shrink() == Status::ok);
            CHECK(page(index, key) == before);
            matchGroups(index, reference);
        }
    }
    matchGroups(index, reference);
}

}

int main(int argc, char** argv) {
    using omp_index::test::Scenario;
    constexpr Scenario scenarios[] = {
        {"operations-pagination", operationsAndPagination},
        {"clear-shrink-swap", clearShrinkAndSwap},
        {"allocation-failures", allocationFailures},
        {"slot-reuse-heap-growth", groupSlotReuseAndHeapGrowth},
        {"shrink-rollback", shrinkFailuresAndOrder},
        {"reference-model", randomReferenceModel},
        {"pagination-boundaries", paginationBoundaries},
    };
    return omp_index::test::run(argc, argv, scenarios);
}
