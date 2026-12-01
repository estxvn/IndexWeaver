#include "core/index.hpp"

#include <algorithm>
#include <array>
#include <cstdint>
#include <cstdlib>
#include <iostream>
#include <limits>
#include <map>
#include <memory_resource>
#include <new>
#include <random>
#include <span>

namespace {

using omp_index::Index;
using omp_index::Mode;
using omp_index::Status;
using omp_index::WriteMode;
using Cell = std::int32_t;
constexpr auto upsert = WriteMode::upsert;
constexpr auto insertOnly = WriteMode::insert_only;
constexpr auto updateOnly = WriteMode::update_only;
constexpr auto maxCount = std::size_t{1000};

void check(bool pass, const char* expression, int line) {
    if (!pass) {
        std::cerr << "Line " << line << " failed: " << expression << '\n';
        std::exit(EXIT_FAILURE);
    }
}

#define CHECK(expression) check((expression), #expression, __LINE__)

class FaultMemory final : public std::pmr::memory_resource {
public:
    std::size_t remaining = std::numeric_limits<std::size_t>::max();
    std::size_t outstanding = 0;
    std::size_t attempts = 0;
    bool capacityFailure = false;

private:
    void* do_allocate(std::size_t bytes, std::size_t alignment) override {
        ++attempts;
        if (remaining == 0) {
            if (capacityFailure) {
                throw omp_index::CapacityError{};
            }
            throw std::bad_alloc{};
        }
        --remaining;
        auto* ptr = std::pmr::new_delete_resource()->allocate(bytes, alignment);
        outstanding += bytes;
        return ptr;
    }

    void do_deallocate(void* ptr, std::size_t bytes, std::size_t alignment) noexcept override {
        CHECK(bytes <= outstanding);
        outstanding -= bytes;
        std::pmr::new_delete_resource()->deallocate(ptr, bytes, alignment);
    }

    bool do_is_equal(const std::pmr::memory_resource& other) const noexcept override {
        return this == &other;
    }
};

void expect(const Index& index, Cell id, Cell value) {
    Cell output = -99;
    CHECK(index.get(id, output) == Status::ok);
    CHECK(output == value);
    if (index.mode() == Mode::bidirectional) {
        output = -99;
        CHECK(index.getId(value, output) == Status::ok);
        CHECK(output == id);
    }
}

void expectMissing(const Index& index, Cell id) {
    Cell output = -99;
    CHECK(index.get(id, output) == Status::not_found);
    CHECK(output == -99);
}

void directOperations() {
    FaultMemory memory;
    {
        Index index(Mode::direct, &memory);
        CHECK(memory.attempts == 0);
        CHECK(index.stats().requestedBytes == 0);
        CHECK(index.mode() == Mode::direct);
        CHECK(index.count() == 0);
        expectMissing(index, 0);

        const auto low = std::numeric_limits<Cell>::min();
        const auto high = std::numeric_limits<Cell>::max();
        CHECK(index.set(low, high, insertOnly, 2) == Status::ok);
        CHECK(index.set(high, high, upsert, 2) == Status::ok);
        CHECK(index.set(7, 2, upsert, 2) == Status::capacity);
        CHECK(index.set(high, high, insertOnly, 2) == Status::duplicate_id);
        CHECK(index.set(7, 2, updateOnly, 2) == Status::not_found);
        CHECK(index.set(7, -1, upsert, 2) == Status::invalid_argument);
        CHECK(index.set(7, 2, static_cast<WriteMode>(99), 2) == Status::invalid_argument);
        expect(index, high, high);
        expect(index, low, high);

        Cell output = -3;
        CHECK(index.getId(1, output) == Status::mode);
        CHECK(output == -3);
        CHECK(index.removeIndex(1) == Status::mode);
        CHECK(index.removeIf(low, -1) == Status::invalid_argument);
        CHECK(index.removeIf(low, 2) == Status::conflict);
        CHECK(index.compareExchange(low, high, 0) == Status::ok);
        CHECK(index.compareExchange(low, high, 0) == Status::conflict);
        expect(index, low, 0);
        CHECK(index.removeIf(low, 0) == Status::ok);
        CHECK(index.remove(low) == Status::not_found);

        CHECK(index.reserve(100) == Status::ok);
        CHECK(index.reserve(0) == Status::ok);
        CHECK(index.reserve(std::numeric_limits<std::size_t>::max()) == Status::capacity);
        CHECK(index.stats().forwardSlots >= 100);
        CHECK(index.stats().reverseSlots == 0);
        CHECK(index.stats().requestedBytes == memory.outstanding);
        auto capacity = index.stats().forwardSlots;
        memory.remaining = 0;
        auto attempts = memory.attempts;
        CHECK(index.clear() == Status::ok);
        CHECK(index.count() == 0);
        CHECK(index.stats().forwardSlots == capacity);
        CHECK(index.set(high, 0, updateOnly, maxCount) == Status::not_found);
        CHECK(index.set(high, 0, upsert, maxCount) == Status::ok);
        CHECK(index.remove(high) == Status::ok);
        CHECK(index.shrink() == Status::ok);
        CHECK(index.stats().requestedBytes == 0);
        CHECK(memory.outstanding == 0);
        CHECK(memory.attempts == attempts);
    }
    CHECK(memory.outstanding == 0);
}

void inverseAndSwap() {
    FaultMemory memory;
    {
        Index first(Mode::bidirectional, &memory, 1);
        Index second(Mode::bidirectional, &memory, 42);
        Index direct(Mode::direct, &memory);
        Index foreign(Mode::bidirectional, std::pmr::new_delete_resource());
        CHECK(first.swap(direct) == Status::mode);
        CHECK(first.swap(foreign) == Status::invalid_argument);

        CHECK(first.set(-10, 50, upsert, maxCount) == Status::ok);
        CHECK(first.set(-11, 50, upsert, maxCount) == Status::occupied_index);
        CHECK(first.set(-11, 51, upsert, maxCount) == Status::ok);
        CHECK(first.compareExchange(-10, 50, 51) == Status::occupied_index);
        CHECK(first.compareExchange(-10, 50, 50) == Status::ok);
        CHECK(first.compareExchange(-10, 50, 54) == Status::ok);
        CHECK(first.compareExchange(-12, 50, 54) == Status::not_found);
        CHECK(second.set(-50, 9, upsert, maxCount) == Status::ok);
        CHECK(first.reserve(100) == Status::ok);

        CHECK(first.swap(second) == Status::ok);
        CHECK(first.swap(first) == Status::ok);
        expect(first, -50, 9);
        expectMissing(first, -11);
        expect(second, -11, 51);
        expect(second, -10, 54);
        CHECK(second.stats().forwardSlots > first.stats().forwardSlots);
        CHECK(second.shrink() == Status::ok);
        expect(second, -10, 54);
        expect(second, -11, 51);
        CHECK(second.removeIndex(54) == Status::ok);
        CHECK(second.removeIndex(54) == Status::not_found);
        expectMissing(second, -10);
        CHECK(second.removeIndex(-1) == Status::invalid_argument);
        memory.remaining = 0;
        const auto attempts = memory.attempts;
        CHECK(second.removeIndex(51) == Status::ok);
        CHECK(second.shrink() == Status::ok);
        CHECK(memory.attempts == attempts);
    }
    CHECK(memory.outstanding == 0);
}

void transactions() {
    Index index(Mode::bidirectional, std::pmr::new_delete_resource());
    const std::array<Cell, 3> ids{100, 200, 300};
    const std::array<Cell, 3> initial{1, 2, 3};
    const std::array<Cell, 3> rotated{2, 3, 1};
    Cell failed = 44;
    CHECK(index.setMany({}, {}, upsert, failed, maxCount) == Status::ok);
    CHECK(failed == -1);
    CHECK(index.setMany(ids, initial, insertOnly, failed, maxCount) == Status::ok);
    CHECK(failed == -1);
    CHECK(index.setMany(ids, rotated, updateOnly, failed, maxCount) == Status::ok);
    CHECK(failed == -1);
    expect(index, 100, 2);
    expect(index, 200, 3);
    expect(index, 300, 1);

    const std::array<Cell, 3> negative{2, -1, 4};
    CHECK(index.setMany(ids, negative, updateOnly, failed, maxCount) == Status::invalid_argument);
    CHECK(failed == 1);
    const std::array<Cell, 2> repeatedIds{100, 100};
    const std::array<Cell, 2> newValues{55, 56};
    CHECK(index.setMany(repeatedIds, newValues, upsert, failed, maxCount) == Status::duplicate_id);
    CHECK(failed == 1);
    const std::array<Cell, 2> repeatedValues{55, 55};
    const std::array<Cell, 2> someIds{100, 200};
    CHECK(index.setMany(someIds, repeatedValues, upsert, failed, maxCount) == Status::occupied_index);
    CHECK(failed == 1);
    const std::array<Cell, 2> otherOwner{1, 56};
    CHECK(index.setMany(someIds, otherOwner, upsert, failed, maxCount) == Status::occupied_index);
    CHECK(failed == 0);
    const std::array<Cell, 2> missing{100, 700};
    CHECK(index.setMany(missing, newValues, updateOnly, failed, maxCount) == Status::not_found);
    CHECK(failed == 1);
    CHECK(index.setMany(ids, initial, insertOnly, failed, maxCount) == Status::duplicate_id);
    CHECK(failed == 0);
    failed = 44;
    CHECK(index.setMany(missing, newValues, upsert, failed, 3) == Status::capacity);
    CHECK(failed == 44);
    CHECK(index.setMany(missing, initial, upsert, failed, 3) == Status::invalid_argument);
    CHECK(failed == 44);
    CHECK(index.removeMany(missing, failed) == Status::not_found);
    CHECK(failed == 1);
    CHECK(index.removeMany(repeatedIds, failed) == Status::duplicate_id);
    CHECK(failed == 1);
    expect(index, 100, 2);
    expect(index, 200, 3);
    expect(index, 300, 1);
    CHECK(index.removeMany(someIds, failed) == Status::ok);
    CHECK(failed == -1);
    expectMissing(index, 100);
    expectMissing(index, 200);
    expect(index, 300, 1);
    CHECK(index.count() == 1);

    Index direct(Mode::direct, std::pmr::new_delete_resource());
    CHECK(direct.setMany(someIds, repeatedValues, upsert, failed, maxCount) == Status::ok);
    expect(direct, 100, 55);
    expect(direct, 200, 55);
}

void allocationFailures() {
    for (std::size_t allowed = 0; allowed < 3; ++allowed) {
        FaultMemory memory;
        {
            Index index(Mode::bidirectional, &memory);
            memory.remaining = allowed;
            const auto result = index.set(5, 9, upsert, maxCount);
            CHECK(result == (allowed < 2 ? Status::allocation : Status::ok));
            if (allowed < 2) {
                CHECK(index.count() == 0);
                expectMissing(index, 5);
                Cell output = -99;
                CHECK(index.getId(9, output) == Status::not_found);
                CHECK(output == -99);
            } else {
                expect(index, 5, 9);
            }
        }
        CHECK(memory.outstanding == 0);
    }
    for (std::size_t allowed = 0; allowed < 3; ++allowed) {
        FaultMemory memory;
        {
            Index index(Mode::bidirectional, &memory);
            CHECK(index.reserve(100) == Status::ok);
            CHECK(index.set(5, 9, upsert, maxCount) == Status::ok);
            const auto originalBytes = memory.outstanding;
            memory.remaining = allowed;
            CHECK(index.shrink() == (allowed < 2 ? Status::allocation : Status::ok));
            if (allowed < 2) {
                CHECK(index.stats().requestedBytes == originalBytes);
            }
            expect(index, 5, 9);
            CHECK(index.stats().requestedBytes == memory.outstanding);

            memory.remaining = 0;
            memory.capacityFailure = true;
            CHECK(index.reserve(500) == Status::capacity);
            expect(index, 5, 9);
            const auto attempts = memory.attempts;
            CHECK(index.compareExchange(5, 9, 17) == Status::ok);
            expect(index, 5, 17);
            CHECK(index.removeIf(5, 17) == Status::ok);
            CHECK(memory.attempts == attempts);
        }
        CHECK(memory.outstanding == 0);
    }
    for (std::size_t allowed = 0; allowed < 5; ++allowed) {
        FaultMemory memory;
        {
            Index index(Mode::bidirectional, &memory);
            CHECK(index.set(99, 19, upsert, maxCount) == Status::ok);
            const std::array<Cell, 7> ids{99, 100, 200, 300, 400, 500, 600};
            const std::array<Cell, 7> indexes{0, 1, 2, 3, 4, 5, 6};
            memory.remaining = allowed;
            Cell failed = -90;
            CHECK(index.setMany(ids, indexes, upsert, failed, maxCount) ==
                  (allowed < 4 ? Status::allocation : Status::ok));
            if (allowed < 4) {
                CHECK(failed == -90);
                CHECK(index.count() == 1);
                expect(index, 99, 19);
                expectMissing(index, 100);
            } else {
                CHECK(failed == -1);
                CHECK(index.count() == 7);
                expect(index, 99, 0);
                expect(index, 600, 6);
                memory.remaining = 0;
                failed = -90;
                CHECK(index.removeMany(ids, failed) == Status::allocation);
                CHECK(failed == -90);
                expect(index, 99, 0);
                expect(index, 600, 6);
            }
        }
        CHECK(memory.outstanding == 0);
    }
}

using Model = std::map<Cell, Cell>;

Model::const_iterator byIndex(const Model& model, Cell index) {
    return std::find_if(model.begin(), model.end(), [index](const auto& pair) { return pair.second == index; });
}

Status modelBatch(Model& model, std::span<const Cell> ids, std::span<const Cell> indexes,
                  WriteMode mode, bool bidirectional, Cell& failed) {
    const auto rowError = [&](std::size_t row, Status status) {
        failed = static_cast<Cell>(row);
        return status;
    };
    for (std::size_t row = 0; row < ids.size(); ++row) {
        const auto seenIds = ids.first(row);
        if (std::ranges::find(seenIds, ids[row]) != seenIds.end()) {
            return rowError(row, Status::duplicate_id);
        }
        const bool exists = model.contains(ids[row]);
        if (mode == insertOnly && exists) {
            return rowError(row, Status::duplicate_id);
        }
        if (mode == updateOnly && !exists) {
            return rowError(row, Status::not_found);
        }
        if (bidirectional) {
            const auto seenIndexes = indexes.first(row);
            if (std::ranges::find(seenIndexes, indexes[row]) != seenIndexes.end()) {
                return rowError(row, Status::occupied_index);
            }
            const auto occupant = byIndex(model, indexes[row]);
            if (occupant != model.end() && occupant->first != ids[row]) {
                const auto position = std::ranges::find(ids, occupant->first);
                if (position == ids.end() || indexes[static_cast<std::size_t>(position - ids.begin())] == indexes[row]) {
                    return rowError(row, Status::occupied_index);
                }
            }
        }
    }
    for (std::size_t row = 0; row < ids.size(); ++row) {
        model[ids[row]] = indexes[row];
    }
    failed = -1;
    return Status::ok;
}

void compareWithModel(bool bidirectional) {
    auto mode = bidirectional ? Mode::bidirectional : Mode::direct;
    Index index(mode, std::pmr::new_delete_resource(), 0x7654U);
    Model model;
    std::mt19937 random(2391);
    for (int step = 0; step < 25000; ++step) {
        const Cell id = static_cast<Cell>(random() % 61) - 30;
        const Cell value = static_cast<Cell>(random() % 33);
        switch (random() % 8) {
        case 0:
        case 1:
        case 2: {
            const auto writeMode = static_cast<WriteMode>(random() % 3);
            Cell unused = -1;
            const auto expected = modelBatch(model, std::span(&id, 1), std::span(&value, 1), writeMode,
                                             bidirectional, unused);
            CHECK(index.set(id, value, writeMode, maxCount) == expected);
            break;
        }
        case 3: {
            const auto expected = model.erase(id) != 0 ? Status::ok : Status::not_found;
            CHECK(index.remove(id) == expected);
            break;
        }
        case 4: {
            if (bidirectional) {
                const auto owner = byIndex(model, value);
                const auto expected = owner != model.end() ? Status::ok : Status::not_found;
                if (owner != model.end()) {
                    model.erase(owner);
                }
                CHECK(index.removeIndex(value) == expected);
            }
            break;
        }
        case 5: {
            const std::array<Cell, 3> ids{id, id + 1, id + 2};
            const std::array<Cell, 3> values{value, (value + 1) % 33, (value + 2) % 33};
            const auto writeMode = static_cast<WriteMode>(random() % 3);
            Cell expectedRow = -7;
            Cell actualRow = -8;
            CHECK(index.setMany(ids, values, writeMode, actualRow, maxCount) ==
                  modelBatch(model, ids, values, writeMode, bidirectional, expectedRow));
            CHECK(actualRow == expectedRow);
            break;
        }
        case 6: {
            const std::array<Cell, 2> ids{id, id + 1};
            auto expected = Status::not_found;
            Cell expectedRow = 0;
            if (model.contains(ids[0])) {
                expectedRow = 1;
                if (model.contains(ids[1])) {
                    model.erase(ids[0]);
                    model.erase(ids[1]);
                    expected = Status::ok;
                    expectedRow = -1;
                }
            }
            Cell actualRow = -8;
            CHECK(index.removeMany(ids, actualRow) == expected);
            CHECK(actualRow == expectedRow);
            break;
        }
        default:
            if (step % 32 == 0) {
                CHECK(index.shrink() == Status::ok);
            } else {
                CHECK(index.reserve(static_cast<std::size_t>(random() % 128)) == Status::ok);
            }
        }
        CHECK(index.count() == model.size());
        if (step % 13 == 0 || step == 24999) {
            for (Cell probe = -30; probe <= 32; ++probe) {
                const auto row = model.find(probe);
                if (row == model.end()) {
                    expectMissing(index, probe);
                } else {
                    expect(index, probe, row->second);
                }
            }
            if (bidirectional) {
                for (Cell probe = 0; probe <= 32; ++probe) {
                    const auto owner = byIndex(model, probe);
                    Cell output = -99;
                    if (owner == model.end()) {
                        CHECK(index.getId(probe, output) == Status::not_found && output == -99);
                    } else {
                        CHECK(index.getId(probe, output) == Status::ok && output == owner->first);
                    }
                }
            }
        }
    }
}

std::uint32_t mix(std::uint32_t value) {
    value = (value ^ (value >> 16)) * UINT32_C(0x7feb352d);
    value = (value ^ (value >> 15)) * UINT32_C(0x846ca68b);
    return value ^ (value >> 16);
}

void collisionChurn() {
    Index index(Mode::direct, std::pmr::new_delete_resource());
    CHECK(index.reserve(192) == Status::ok);
    const auto mask = index.stats().forwardSlots - 1;
    std::array<Cell, 140> clustered{};
    Cell candidate = 0;
    for (auto& key : clustered) {
        while ((mix(static_cast<std::uint32_t>(candidate)) & mask) != mask) {
            ++candidate;
        }
        key = candidate++;
    }
    for (const auto key : clustered) {
        CHECK(index.set(key, key, upsert, maxCount) == Status::ok);
    }
    for (int cycle = 0; cycle < 100; ++cycle) {
        for (std::size_t row = 0; row < clustered.size(); row += 2) {
            CHECK(index.remove(clustered[row]) == Status::ok);
        }
        for (std::size_t row = 0; row < clustered.size(); ++row) {
            if (row % 2 == 0) {
                expectMissing(index, clustered[row]);
                CHECK(index.set(clustered[row], clustered[row], upsert, maxCount) == Status::ok);
            } else {
                expect(index, clustered[row], clustered[row]);
            }
        }
    }
    CHECK(index.count() == clustered.size());
}

}

int main() {
    directOperations();
    inverseAndSwap();
    transactions();
    allocationFailures();
    compareWithModel(false);
    compareWithModel(true);
    collisionChurn();
    std::cout << "Index operations, transactions, failpoints, reference model and collisions passed.\n";
}
