#include "core/registry.hpp"

#include <algorithm>
#include <array>
#include <charconv>
#include <chrono>
#include <cstdint>
#include <cstdlib>
#include <iostream>
#include <limits>
#include <string_view>

using namespace omp_index;

namespace {

using Clock = std::chrono::steady_clock;
constexpr std::int32_t absent = -1;
constexpr std::size_t domain = 4096;

void require(bool condition, const char* message)
{
    if (!condition) {
        std::cerr << "Stress failure: " << message << '\n';
        std::exit(1);
    }
}

const Index& lookup(const Manager& manager, OwnerId owner, Handle handle)
{
    const Index* index = nullptr;
    require(manager.resolve(owner, handle, index) == Status::ok, "active handle");
    return *index;
}

std::uint32_t random(std::uint32_t& state)
{
    state ^= state << 13;
    state ^= state >> 17;
    state ^= state << 5;
    return state;
}

void fullSizeStage()
{
    Manager manager;
    int owner;
    require(manager.attach(&owner) == Status::ok, "stage owner");
    Handle active, stage;
    require(manager.create(&owner, Mode::bidirectional, active) == Status::ok, "active registry");
    require(manager.create(&owner, Mode::bidirectional, stage) == Status::ok, "staged registry");
    const auto maximum = manager.limits().pairsPerRegistry;
    require(manager.reserve(&owner, active, maximum) == Status::ok, "active reserve");
    require(manager.reserve(&owner, stage, maximum) == Status::ok, "stage reserve");

    std::array<std::int32_t, domain> ids{}, indices{};
    for (const auto handle : {active, stage}) {
        for (std::size_t offset = 0; offset < maximum; offset += ids.size()) {
            const auto size = std::min(ids.size(), maximum - offset);
            for (std::size_t position = 0; position < size; ++position) {
                ids[position] = static_cast<std::int32_t>(offset + position);
                indices[position] = handle.slot == active.slot ? ids[position]
                    : static_cast<std::int32_t>(maximum) - ids[position];
            }
            std::int32_t row = -1;
            require(manager.setMany(&owner, handle, std::span(ids).first(size),
                std::span(indices).first(size), WriteMode::insert_only, row) == Status::ok && row == -1,
                "stage batch insert");
        }
    }
    require(manager.stats().pairs == manager.limits().pairsTotal, "full default pair allowance");
    require(manager.set(&owner, active, -1, -1, WriteMode::upsert) == Status::invalid_argument, "argument rejection");
    require(manager.swap(&owner, active, stage) == Status::ok, "full-size swap");

    for (std::size_t key = 0; key < maximum; ++key) {
        const auto id = static_cast<std::int32_t>(key);
        std::int32_t value = -1;
        require(lookup(manager, &owner, active).get(id, value) == Status::ok
            && value == static_cast<std::int32_t>(maximum) - id, "new forward index");
        require(lookup(manager, &owner, active).getId(value, value) == Status::ok && value == id,
            "new inverse index");
        require(lookup(manager, &owner, stage).get(id, value) == Status::ok && value == id,
            "old forward index");
    }
    require(manager.destroy(&owner, stage) == Status::ok, "destroy previous payload");
    require(manager.stats().pairs == maximum, "stage quota released");
    const auto report = manager.stats();
    manager.close();
    require(manager.stats().requestedBytes == 0, "stage cleanup");
    std::cout << "PASS stage pairs=" << maximum << " each peak_requested_bytes="
        << report.peakRequestedBytes << " after_destroy_requested_bytes=" << report.requestedBytes << '\n';
}

void fullSizeGroupStage(bool singletons)
{
    Manager manager;
    int owner;
    require(manager.attach(&owner) == Status::ok, "group stage owner");
    Handle active, staging;
    require(manager.createGroup(&owner, active) == Status::ok, "active group registry");
    require(manager.createGroup(&owner, staging) == Status::ok, "staged group registry");
    const auto maximum = static_cast<std::int32_t>(manager.limits().pairsPerRegistry);
    const auto keyFor = [singletons](std::int32_t member, bool staged) {
        if (!singletons) {
            return staged ? -1 : 0;
        }
        return staged ? -member - 1 : member;
    };
    for (std::int32_t member = 0; member < maximum; ++member) {
        require(manager.groupSet(&owner, active, member, keyFor(member, false), WriteMode::insert_only)
            == Status::ok, "populate active groups");
    }

    std::int32_t loaded = 0;
    while (loaded < maximum) {
        const auto status = manager.groupSet(&owner, staging, loaded, keyFor(loaded, true), WriteMode::insert_only);
        if (status == Status::capacity && singletons) {
            std::int32_t untouched = 19;
            require(manager.groupGetKey(&owner, staging, loaded, untouched) == Status::not_found && untouched == 19,
                "capacity failure leaves member absent");
            break;
        }
        require(status == Status::ok, "populate staged groups");
        ++loaded;
    }
    const auto report = manager.stats();
    require(report.pairs == static_cast<std::size_t>(maximum) + static_cast<std::size_t>(loaded),
        "active and staged memberships are charged together");
    if (loaded == maximum) {
        require(manager.swap(&owner, active, staging) == Status::ok, "group swap");
    }
    std::int32_t key;
    require(manager.groupGetKey(&owner, active, maximum - 1, key) == Status::ok
        && key == keyFor(maximum - 1, loaded == maximum), "active registry remains complete");
    manager.close();
    require(manager.stats().requestedBytes == 0, "group stage cleanup");
    std::cout << "PASS group_stage shape=" << (singletons ? "singletons" : "hot")
        << " active=" << maximum << " staged=" << loaded
        << " swapped=" << (loaded == maximum)
        << " peak_requested_bytes=" << report.peakRequestedBytes
        << " budget_rejections=" << report.budgetRejections << '\n';
}

void mixedWorkload(std::uint64_t target, std::chrono::seconds duration)
{
    Manager manager;
    int owner, temporaryOwner;
    require(manager.attach(&owner) == Status::ok, "mixed owner");
    Handle primary;
    require(manager.create(&owner, Mode::bidirectional, primary) == Status::ok, "mixed registry");
    require(manager.reserve(&owner, primary, domain) == Status::ok, "mixed reserve");
    std::array<std::int32_t, domain> model{};
    model.fill(absent);
    std::size_t count = 0;
    std::uint32_t seed = 0x95cf21b5;
    std::uint64_t operations = 0;
    const auto began = Clock::now();
    auto nextReport = began + std::chrono::minutes(1);

    while (true) {
        const auto now = Clock::now();
        const auto elapsed = now - began;
        if (duration.count() > 0 ? elapsed >= duration : operations >= target) {
            break;
        }

        const auto sample = random(seed);
        const auto slot = static_cast<std::size_t>(sample % domain);
        auto& expected = model[slot];
        const auto id = static_cast<std::int32_t>(slot) - static_cast<std::int32_t>(domain / 2);
        if ((sample & (1u << 20)) != 0) {
            const auto index = static_cast<std::int32_t>(slot * 2 + ((sample >> 21) & 1));
            require(manager.set(&owner, primary, id, index, WriteMode::upsert) == Status::ok,
                "mixed upsert");
            count += expected == absent ? 1 : 0;
            expected = index;
        } else if ((sample & (1u << 22)) != 0) {
            const auto result = manager.remove(&owner, primary, id);
            require(result == (expected == absent ? Status::not_found : Status::ok), "mixed remove");
            count -= expected == absent ? 0 : 1;
            expected = absent;
        } else {
            std::int32_t result = -7;
            const auto& index = lookup(manager, &owner, primary);
            require(index.get(id, result) == (expected == absent ? Status::not_found : Status::ok),
                "mixed forward status");
            require(result == (expected == absent ? -7 : expected), "mixed forward value");
            if (expected != absent) {
                require(index.getId(expected, result) == Status::ok && result == id, "mixed inverse");
            }
        }

        ++operations;
        if (operations % 1024 == 0) {
            Handle handle;
            require(manager.attach(&temporaryOwner) == Status::ok, "attach temporary owner");
            require(manager.create(&temporaryOwner, Mode::direct, handle) == Status::ok, "temporary registry");
            require(manager.set(&temporaryOwner, handle, id, 0, WriteMode::upsert) == Status::ok, "temporary write");
            manager.detach(&temporaryOwner);
            const Index* index = nullptr;
            require(manager.resolve(&temporaryOwner, handle, index) == Status::invalid_handle, "stale handle");
            require(manager.stats().pairs == count && manager.stats().materializedSlots == 2, "mixed accounting");
        }
        if (now >= nextReport) {
            const auto measured = std::chrono::duration_cast<std::chrono::seconds>(elapsed).count();
            std::cout << "elapsed_seconds=" << measured << " operations=" << operations
                << " live_requested_bytes=" << manager.stats().requestedBytes << std::endl;
            nextReport = now + std::chrono::minutes(1);
        }
    }

    const auto report = manager.stats();
    require(report.pairs == count && report.materializedSlots <= 2, "final mixed accounting");
    manager.close();
    require(manager.stats().requestedBytes == 0, "mixed cleanup");
    std::cout << "PASS mixed elapsed_ms="
        << std::chrono::duration_cast<std::chrono::milliseconds>(Clock::now() - began).count()
        << " operations=" << operations << " peak_requested_bytes=" << report.peakRequestedBytes << '\n';
}

}

int main(int argc, char** argv)
{
    if (argc == 2 && std::string_view(argv[1]) == "--stage-fixture") {
        fullSizeStage();
        return 0;
    }
    if (argc == 3 && std::string_view(argv[1]) == "--group-stage") {
        const auto shape = std::string_view(argv[2]);
        require(shape == "hot" || shape == "singletons", "group stage shape must be hot or singletons");
        fullSizeGroupStage(shape == "singletons");
        return 0;
    }

    std::uint64_t value = 450000;
    std::chrono::seconds duration{};
    if (argc == 3) {
        const auto option = std::string_view(argv[1]);
        const auto argument = std::string_view(argv[2]);
        const auto result = std::from_chars(argument.data(), argument.data() + argument.size(), value);
        require(result.ec == std::errc{} && result.ptr == argument.data() + argument.size() && value > 0,
            "positive integer count or seconds required");
        if (option == "--seconds") {
            const auto maximum = std::chrono::duration_cast<std::chrono::seconds>(Clock::duration::max());
            require(value <= static_cast<std::uint64_t>(maximum.count()), "seconds out of range");
            duration = std::chrono::seconds(static_cast<std::chrono::seconds::rep>(value));
        } else {
            require(option == "--iterations", "unknown option");
        }
    } else {
        require(argc == 1, "expected --iterations N, --seconds N, --stage-fixture or --group-stage SHAPE");
    }
    mixedWorkload(value, duration);
}
