#include "core/registry.hpp"
#include "support/test.hpp"

#include <array>
#include <limits>
#include <memory_resource>
#include <new>

using namespace omp_index;

namespace omp_index {

class RegistryTestAccess {
public:
    static void forceGeneration(Manager& manager, Handle& handle, std::uint64_t generation)
    {
        manager.slots_[handle.slot - 1].generation = generation;
        handle.generation = generation;
    }
};

}

namespace {

#define CHECK(...) omp_index::test::check((__VA_ARGS__), #__VA_ARGS__)

class FaultResource final : public std::pmr::memory_resource {
public:
    void failAfter(std::size_t successful) { remaining_ = successful; }
    void allow() { remaining_ = std::numeric_limits<std::size_t>::max(); }

    std::size_t attempts{};
    std::size_t liveBytes{};

private:
    std::size_t remaining_ = std::numeric_limits<std::size_t>::max();

    void* do_allocate(std::size_t bytes, std::size_t alignment) override
    {
        ++attempts;
        if (remaining_ == 0) {
            throw std::bad_alloc{};
        }
        --remaining_;
        auto* memory = std::pmr::new_delete_resource()->allocate(bytes, alignment);
        liveBytes += bytes;
        return memory;
    }

    void do_deallocate(void* memory, std::size_t bytes, std::size_t alignment) override
    {
        std::pmr::new_delete_resource()->deallocate(memory, bytes, alignment);
        liveBytes -= bytes;
    }

    bool do_is_equal(const std::pmr::memory_resource& other) const noexcept override
    {
        return this == &other;
    }
};

Handle open(Manager& manager, OwnerId owner, Mode mode = Mode::direct)
{
    Handle handle;
    CHECK(manager.create(owner, mode, handle) == Status::ok);
    CHECK(handle.slot != 0 && handle.generation != 0);
    return handle;
}

const Index& lookup(Manager& manager, OwnerId owner, Handle handle)
{
    const Index* index = nullptr;
    CHECK(manager.resolve(owner, handle, index) == Status::ok);
    CHECK(index != nullptr);
    return *index;
}

void ownershipAndHandleOverwrite()
{
    Manager manager;
    int amxA, amxB;
    CHECK(manager.attach(&amxA) == Status::ok);
    CHECK(manager.attach(&amxB) == Status::ok);
    auto first = open(manager, &amxA, Mode::bidirectional);
    const auto original = first;
    const auto* result = &lookup(manager, &amxA, first);
    CHECK(manager.create(&amxA, Mode::direct, first) == Status::conflict);
    CHECK(manager.create(&amxB, Mode::direct, first) == Status::wrong_owner);
    CHECK(first.slot == original.slot && first.generation == original.generation);
    CHECK(manager.resolve(&amxB, first, result) == Status::wrong_owner);
    CHECK(result == &lookup(manager, &amxA, first));
    CHECK(manager.destroy(&amxB, first) == Status::wrong_owner);
    CHECK(manager.destroy(&amxA, first) == Status::ok);
    CHECK(first.slot == original.slot && first.generation == original.generation);
    CHECK(manager.destroy(&amxA, original) == Status::invalid_handle);
    CHECK(manager.resolve(&amxA, {original.slot, 0}, result) == Status::invalid_handle);
    CHECK(manager.resolve(&amxA, {std::numeric_limits<std::uint32_t>::max(), 1}, result)
        == Status::invalid_handle);
    CHECK(manager.create(&amxA, Mode::direct, first) == Status::ok);
    CHECK(first.slot == original.slot && first.generation == original.generation + 1);
    CHECK(manager.resolve(&amxA, original, result) == Status::invalid_handle);

    const auto other = open(manager, &amxB);
    CHECK(manager.set(&amxB, other, 42, 7, WriteMode::upsert) == Status::ok);
    CHECK(manager.attach(&amxA) == Status::ok);
    const auto reloaded = open(manager, &amxA);
    CHECK(reloaded.slot == first.slot && reloaded.generation == first.generation + 1);
    CHECK(manager.resolve(&amxA, first, result) == Status::invalid_handle);
    CHECK(lookup(manager, &amxB, other).count() == 1);
    manager.detach(&amxA);
    CHECK(!manager.attached(&amxA) && manager.attached(&amxB));
    CHECK(manager.stats().liveSlots == 1 && manager.stats().pairs == 1);
}

void generationRetirement()
{
    Limits limits;
    limits.slots = 2;
    limits.registriesPerOwner = 2;
    Manager manager{limits};
    int owner;
    CHECK(manager.attach(&owner) == Status::ok);

    auto almostSpent = open(manager, &owner);
    constexpr auto exhausted = std::numeric_limits<std::uint64_t>::max();
    RegistryTestAccess::forceGeneration(manager, almostSpent, exhausted - 1);
    CHECK(manager.destroy(&owner, almostSpent) == Status::ok);
    const auto last = open(manager, &owner);
    CHECK(last.slot == almostSpent.slot && last.generation == exhausted);
    CHECK(manager.destroy(&owner, last) == Status::ok);
    const auto only = open(manager, &owner);
    CHECK(only.slot != last.slot && only.generation == 1);
    Handle extra;
    CHECK(manager.create(&owner, Mode::direct, extra) == Status::capacity);
    CHECK(manager.destroy(&owner, last) == Status::invalid_handle);
    CHECK(manager.stats().retiredSlots == 1 && manager.stats().materializedSlots == 2);
    CHECK(manager.destroy(&owner, only) == Status::ok);
    CHECK(manager.create(&owner, Mode::direct, extra) == Status::ok);
    CHECK(extra.slot == only.slot && extra.generation == 2);
}

void ownershipAllocationFailuresAndChurn()
{
    FaultResource resource;
    Manager manager{{}, &resource};
    int owner;
    resource.failAfter(0);
    CHECK(manager.attach(&owner) == Status::allocation);
    CHECK(!manager.attached(&owner) && resource.liveBytes == 0);
    resource.allow();
    CHECK(manager.attach(&owner) == Status::ok);
    const auto ownerBytes = resource.liveBytes;

    for (const auto boundary : {0u, 1u}) {
        resource.failAfter(boundary);
        Handle probe{98, 10};
        CHECK(manager.create(&owner, Mode::direct, probe) == Status::allocation);
        CHECK(probe.slot == 98 && probe.generation == 10);
        CHECK(resource.liveBytes == ownerBytes);
        CHECK(manager.stats().liveSlots == 0 && manager.stats().materializedSlots == 0);
    }
    resource.allow();
    auto next = open(manager, &owner, Mode::bidirectional);
    CHECK(manager.set(&owner, next, -2, 17, WriteMode::upsert) == Status::ok);

    resource.failAfter(0);
    const auto attempts = resource.attempts;
    CHECK(manager.destroy(&owner, next) == Status::ok);
    CHECK(attempts == resource.attempts);
    const auto retained = manager.stats().requestedBytes;
    CHECK(retained == resource.liveBytes && retained > ownerBytes);
    resource.allow();
    const auto slot = next.slot;
    for (std::uint64_t pass = 1; pass <= 300000; ++pass) {
        CHECK(manager.create(&owner, Mode::direct, next) == Status::ok);
        CHECK(next.slot == slot && next.generation == pass + 1);
        CHECK(manager.destroy(&owner, next) == Status::ok);
    }
    CHECK(manager.stats().materializedSlots == 1 && manager.stats().requestedBytes == retained);

    const auto a = open(manager, &owner);
    const auto b = open(manager, &owner);
    const auto c = open(manager, &owner);
    CHECK(manager.destroy(&owner, b) == Status::ok);
    const auto reused = open(manager, &owner);
    CHECK(reused.slot == b.slot);
    resource.failAfter(0);
    const auto beforeDetach = resource.attempts;
    CHECK(manager.destroy(&owner, a) == Status::ok);
    manager.detach(&owner);
    CHECK(resource.attempts == beforeDetach && !manager.attached(&owner));
    CHECK(manager.destroy(&owner, c) == Status::invalid_handle);
    CHECK(manager.destroy(&owner, reused) == Status::invalid_handle);
    manager.close();
    manager.close();
    CHECK(resource.attempts == beforeDetach && resource.liveBytes == 0);
    CHECK(manager.stats().allocationFailures == 3);
}

void quotasAndSwap()
{
    Limits limits;
    limits.slots = 3;
    limits.registriesPerOwner = 2;
    limits.pairsPerRegistry = 2;
    limits.pairsTotal = 3;
    limits.batchRows = 2;
    Manager manager{limits};
    int owner, other;
    CHECK(manager.attach(&owner) == Status::ok && manager.attach(&other) == Status::ok);
    const auto main = open(manager, &owner, Mode::bidirectional);
    const auto stage = open(manager, &owner, Mode::bidirectional);
    const auto foreign = open(manager, &other);
    Handle extra;
    CHECK(manager.create(&owner, Mode::direct, extra) == Status::capacity);
    CHECK(manager.create(&other, Mode::direct, extra) == Status::capacity);
    CHECK(manager.swap(&owner, main, foreign) == Status::wrong_owner);

    CHECK(manager.set(&owner, main, 10, 0, WriteMode::upsert) == Status::ok);
    CHECK(manager.set(&owner, main, 11, 1, WriteMode::upsert) == Status::ok);
    CHECK(manager.reserve(&owner, stage, 3) == Status::capacity);
    CHECK(manager.reserve(&owner, stage, 2) == Status::ok);
    const std::array<std::int32_t, 2> ids{20, 21};
    const std::array<std::int32_t, 2> indices{99, 100};
    std::int32_t row = 123;
    CHECK(manager.setMany(&owner, stage, ids, indices, WriteMode::upsert, row) == Status::capacity);
    CHECK(row == 123 && lookup(manager, &owner, stage).count() == 0);
    const std::array<std::int32_t, 3> oversized{10, 11, 12};
    CHECK(manager.removeMany(&owner, main, oversized, row) == Status::capacity);
    CHECK(row == 123);
    CHECK(manager.removeIf(&owner, main, 10, 0) == Status::ok);
    CHECK(manager.setMany(&owner, stage, ids, indices, WriteMode::upsert, row) == Status::ok);
    CHECK(row == -1 && manager.stats().pairs == 3);
    CHECK(manager.swap(&owner, main, stage) == Status::ok);
    CHECK(manager.swap(&owner, main, main) == Status::ok);
    std::int32_t value = 0;
    CHECK(lookup(manager, &owner, main).get(21, value) == Status::ok && value == 100);
    CHECK(lookup(manager, &owner, stage).getId(1, value) == Status::ok && value == 11);
    CHECK(manager.set(&owner, main, 22, 101, WriteMode::upsert) == Status::capacity);
    CHECK(manager.set(&owner, main, 20, 102, WriteMode::update_only) == Status::ok);
    CHECK(manager.clear(&owner, stage) == Status::ok && manager.stats().pairs == 2);
    CHECK(manager.shrink(&owner, stage) == Status::ok);
    CHECK(lookup(manager, &owner, stage).stats().requestedBytes == 0);
}

void transientBudget()
{
    const auto fill = [](Manager& manager, OwnerId owner) {
        CHECK(manager.attach(owner) == Status::ok);
        const auto handle = open(manager, owner, Mode::bidirectional);
        CHECK(manager.reserve(owner, handle, 4) == Status::ok);
        CHECK(manager.set(owner, handle, 10, 1, WriteMode::upsert) == Status::ok);
        return handle;
    };

    Manager trial;
    int owner;
    const auto trialHandle = fill(trial, &owner);
    const auto steady = trial.stats().requestedBytes;
    CHECK(trial.reserve(&owner, trialHandle, 60) == Status::ok);
    const auto largerTable = lookup(trial, &owner, trialHandle).stats().requestedBytes / 2;

    Limits limits;
    limits.requestedBytes = steady + largerTable;
    Manager constrained{limits};
    const auto constrainedHandle = fill(constrained, &owner);
    const auto before = lookup(constrained, &owner, constrainedHandle).stats();
    CHECK(constrained.reserve(&owner, constrainedHandle, 60) == Status::capacity);
    const auto& source = lookup(constrained, &owner, constrainedHandle);
    std::int32_t value;
    CHECK(source.get(10, value) == Status::ok && value == 1);
    CHECK(source.getId(1, value) == Status::ok && value == 10);
    CHECK(source.stats().forwardSlots > before.forwardSlots && source.stats().reverseSlots == before.reverseSlots);
    CHECK(constrained.stats().peakRequestedBytes == limits.requestedBytes);
    CHECK(constrained.stats().budgetRejections == 1 && constrained.stats().allocationFailures == 0);
}

void peakAccounting()
{
    FaultResource upstream;
    Manager manager{{}, &upstream};
    int owner, laterOwner;
    CHECK(manager.attach(&owner) == Status::ok);
    const auto metadataBytes = manager.stats().requestedBytes;
    CHECK(metadataBytes > 0 && metadataBytes == upstream.liveBytes);
    const auto large = open(manager, &owner, Mode::bidirectional);
    CHECK(manager.reserve(&owner, large, 512) == Status::ok);
    const auto high = manager.stats();
    CHECK(high.requestedBytes == upstream.liveBytes && high.peakRequestedBytes >= high.requestedBytes);
    CHECK(manager.destroy(&owner, large) == Status::ok);
    const auto afterDestroy = manager.stats();
    CHECK(afterDestroy.requestedBytes == upstream.liveBytes && afterDestroy.requestedBytes < high.requestedBytes);
    CHECK(manager.attach(&laterOwner) == Status::ok);
    CHECK(manager.stats().requestedBytes == afterDestroy.requestedBytes + metadataBytes);
    CHECK(manager.stats().requestedBytes == upstream.liveBytes && upstream.liveBytes < high.requestedBytes);
    CHECK(manager.stats().peakRequestedBytes == high.peakRequestedBytes);
    manager.close();
    CHECK(manager.stats().requestedBytes == 0 && upstream.liveBytes == 0);
    CHECK(manager.stats().peakRequestedBytes == high.peakRequestedBytes);
}

void limitsAndOwnerBudget()
{
    using Limit = std::size_t Limits::*;
    const std::array<Limit, 6> positive{&Limits::slots, &Limits::registriesPerOwner,
        &Limits::pairsPerRegistry, &Limits::pairsTotal, &Limits::batchRows, &Limits::requestedBytes};
    const std::array<Limit, 4> pawnSized{&Limits::slots, &Limits::pairsPerRegistry,
        &Limits::pairsTotal, &Limits::batchRows};
    const auto cellMax = static_cast<std::size_t>(std::numeric_limits<std::int32_t>::max());
    int owner, other;

    for (const auto field : positive) {
        Limits limits;
        limits.*field = 0;
        Manager invalid{limits};
        CHECK(!limits.valid() && invalid.attach(&owner) == Status::invalid_argument);
        CHECK(invalid.stats().owners == 0 && invalid.stats().requestedBytes == 0);
    }
    for (const auto field : pawnSized) {
        Limits limits;
        limits.*field = cellMax;
        CHECK(limits.valid());
        limits.*field = cellMax + 1;
        CHECK(!limits.valid());
    }
    Limits limits;
    limits.registriesPerOwner = limits.slots + 1;
    CHECK(!limits.valid());

    FaultResource upstream;
    Manager sample{{}, &upstream};
    CHECK(sample.attach(nullptr) == Status::invalid_argument);
    CHECK(sample.attach(&owner) == Status::ok);
    limits = {};
    limits.requestedBytes = sample.stats().requestedBytes;
    CHECK(limits.requestedBytes > 0);
    sample.close();
    CHECK(upstream.liveBytes == 0);

    Manager constrained{limits, &upstream};
    CHECK(constrained.attach(&owner) == Status::ok);
    const auto attempts = upstream.attempts;
    CHECK(constrained.attach(&other) == Status::capacity);
    CHECK(upstream.attempts == attempts);
    CHECK(constrained.stats().owners == 1 && constrained.attached(&owner) && !constrained.attached(&other));
    CHECK(constrained.stats().requestedBytes == limits.requestedBytes && upstream.liveBytes == limits.requestedBytes);
    CHECK(constrained.stats().budgetRejections == 1 && constrained.stats().allocationFailures == 0);
    constrained.detach(&owner);
    CHECK(constrained.stats().requestedBytes == 0 && upstream.liveBytes == 0);
    CHECK(constrained.attach(&other) == Status::ok);
    constrained.close();
    CHECK(constrained.attach(&owner) == Status::internal && !constrained.attached(&other));
    CHECK(constrained.stats().requestedBytes == 0 && constrained.stats().owners == 0);
    CHECK(constrained.stats().peakRequestedBytes == limits.requestedBytes);
}

void slotGrowthRollback()
{
    FaultResource upstream;
    Manager manager{{}, &upstream};
    int owners[2];
    CHECK(manager.attach(&owners[0]) == Status::ok);
    CHECK(manager.attach(&owners[1]) == Status::ok);
    std::array<Handle, 17> handles{};
    for (std::size_t i = 0; i < handles.size(); ++i) {
        const auto owner = &owners[i % 2];
        if (i == 8 || i == 16) {
            const auto before = manager.stats();
            upstream.failAfter(1);
            Handle sentinel{999, 777};
            CHECK(manager.createGroup(owner, sentinel) == Status::allocation);
            CHECK(sentinel.slot == 999 && sentinel.generation == 777);
            CHECK(manager.stats().materializedSlots == before.materializedSlots);
            CHECK(manager.stats().liveSlots == before.liveSlots);
            CHECK(manager.stats().requestedBytes == before.requestedBytes && upstream.liveBytes == before.requestedBytes);
            CHECK(manager.stats().allocationFailures == before.allocationFailures + 1);
            upstream.allow();
        }
        handles[i] = open(manager, owner);
        CHECK(manager.set(owner, handles[i], -1, static_cast<std::int32_t>(i), WriteMode::insert_only) == Status::ok);
    }
    CHECK(manager.stats().materializedSlots == handles.size() && manager.stats().pairs == handles.size());
    manager.detach(&owners[0]);
    for (std::size_t i = 0; i < handles.size(); ++i) {
        const Index* index = nullptr;
        const auto status = manager.resolve(&owners[i % 2], handles[i], index);
        if (i % 2 == 0) {
            CHECK(status == Status::invalid_handle && index == nullptr);
        } else {
            std::int32_t value = -1;
            CHECK(status == Status::ok && index && index->get(-1, value) == Status::ok);
            CHECK(value == static_cast<std::int32_t>(i));
        }
    }
    CHECK(manager.stats().pairs == handles.size() / 2 && manager.stats().owners == 1);
    manager.close();
    CHECK(manager.stats().requestedBytes == 0 && upstream.liveBytes == 0);
}

void groupedLifecycleAndBudgets()
{
    Limits limits;
    limits.slots = 4;
    limits.registriesPerOwner = 3;
    limits.pairsPerRegistry = 3;
    limits.pairsTotal = 3;
    limits.batchRows = 2;
    FaultResource upstream;
    Manager manager{limits, &upstream};
    int owner, foreign;
    CHECK(manager.attach(&owner) == Status::ok && manager.attach(&foreign) == Status::ok);
    Handle groups, staging;
    const auto pairs = open(manager, &owner);
    CHECK(manager.createGroup(&owner, groups) == Status::ok);
    CHECK(manager.createGroup(&owner, staging) == Status::ok);
    CHECK(manager.create(&owner, Mode::direct, groups) == Status::conflict);
    CHECK(manager.createGroup(&foreign, groups) == Status::wrong_owner);
    CHECK(manager.swap(&owner, pairs, groups) == Status::mode);
    CHECK(manager.reserve(&owner, groups, 2) == Status::mode);
    const Index* pair = &lookup(manager, &owner, pairs);
    CHECK(manager.resolve(&owner, groups, pair) == Status::mode && pair == &lookup(manager, &owner, pairs));
    CHECK(manager.set(&owner, groups, 1, 5, WriteMode::upsert) == Status::mode);
    CHECK(manager.groupSet(&owner, pairs, 1, 5, WriteMode::upsert) == Status::mode);

    constexpr auto minimum = std::numeric_limits<std::int32_t>::min();
    constexpr auto maximum = std::numeric_limits<std::int32_t>::max();
    CHECK(manager.groupSet(&owner, groups, minimum, maximum, WriteMode::insert_only) == Status::ok);
    CHECK(manager.groupSet(&owner, groups, maximum, maximum, WriteMode::insert_only) == Status::ok);
    CHECK(manager.set(&owner, pairs, 7, 4, WriteMode::upsert) == Status::ok);
    CHECK(manager.groupSet(&owner, staging, -5, minimum, WriteMode::upsert) == Status::capacity);
    CHECK(manager.groupSet(&owner, groups, minimum, minimum, WriteMode::update_only) == Status::ok);
    CHECK(manager.stats().pairs == 3);

    std::array<std::int32_t, 3> page{10, 20, 30};
    std::size_t written = 77;
    std::size_t total = 88;
    CHECK(manager.groupRead(&owner, groups, minimum, 0, page, written, total) == Status::capacity);
    CHECK(written == 77 && total == 88 && page[0] == 10);
    CHECK(manager.groupRead(&foreign, groups, minimum, 0, std::span(page).first(2), written, total)
        == Status::wrong_owner);
    CHECK(written == 77 && total == 88 && page[0] == 10);
    CHECK(manager.groupRead(&owner, groups, minimum, 0, std::span(page).first(2), written, total) == Status::ok);
    CHECK(written == 1 && total == 1 && page[0] == minimum && page[1] == 20);
    RegistryStats stats{};
    CHECK(manager.stats(&owner, groups, stats) == Status::ok);
    CHECK(stats.kind == RegistryKind::groups && stats.count == 2 && stats.groupCount == 2);

    upstream.failAfter(0);
    const auto before = upstream.attempts;
    CHECK(manager.remove(&owner, groups, maximum) == Status::ok);
    CHECK(manager.swap(&owner, groups, staging) == Status::ok);
    std::int32_t key = 9;
    CHECK(manager.groupGetKey(&owner, groups, minimum, key) == Status::not_found && key == 9);
    CHECK(manager.groupGetKey(&owner, staging, minimum, key) == Status::ok && key == minimum);
    CHECK(manager.destroy(&owner, groups) == Status::ok);
    CHECK(upstream.attempts == before && manager.stats().pairs == 2);

    upstream.allow();
    const auto pairInReusedSlot = open(manager, &owner);
    CHECK(pairInReusedSlot.slot == groups.slot && pairInReusedSlot.generation != groups.generation);
    CHECK(manager.groupGetKey(&owner, groups, minimum, key) == Status::invalid_handle);
    CHECK(manager.clear(&owner, staging) == Status::ok);
    CHECK(manager.shrink(&owner, staging) == Status::ok);
    CHECK(manager.count(&owner, staging, written) == Status::ok && written == 0);
    CHECK(manager.stats(&owner, staging, stats) == Status::ok && stats.requestedBytes == 0);
    manager.detach(&owner);
    CHECK(manager.attach(&owner) == Status::ok);
    CHECK(manager.count(&owner, staging, written) == Status::invalid_handle);
    manager.close();
    CHECK(upstream.liveBytes == 0);
}

}

int main(int argc, char** argv)
{
    const omp_index::test::Scenario scenarios[] = {
        {"ownership", ownershipAndHandleOverwrite},
        {"generation-retirement", generationRetirement},
        {"allocation-and-churn", ownershipAllocationFailuresAndChurn},
        {"quotas-and-swap", quotasAndSwap},
        {"transient-budget", transientBudget},
        {"peak-accounting", peakAccounting},
        {"limits-and-owner-budget", limitsAndOwnerBudget},
        {"slot-growth-rollback", slotGrowthRollback},
        {"groups-and-budgets", groupedLifecycleAndBudgets},
    };
    return omp_index::test::run(argc, argv, scenarios);
}
