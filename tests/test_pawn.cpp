#include "pawn/amx_memory.hpp"
#include "pawn/event_subscription.hpp"
#include "pawn/pawn_bridge.hpp"
#include "support/fault_memory.hpp"
#include "support/test.hpp"

#include <algorithm>
#include <array>
#include <initializer_list>
#include <iostream>
#include <iterator>
#include <limits>
#include <new>
#include <string_view>

namespace {

using omp_index::Manager;
using omp_index::Status;
using omp_index::pawn::Bridge;
using omp_index::pawn::Memory;
using omp_index::pawn::native_count;
using omp_index::pawn::native_table;
using omp_index::test::FaultMemory;

constexpr auto unlimitedAllocations = std::numeric_limits<std::size_t>::max();

#define REQUIRE(expression) omp_index::test::check((expression), #expression)

void event_subscription() {
    struct Dispatcher {
        enum class Result { reject, allocationFailure, accept };
        Result result = Result::reject;
        int calls = 0;

        bool addEventHandler(int*) {
            ++calls;
            if (result == Result::allocationFailure) {
                throw std::bad_alloc{};
            }
            return result == Result::accept;
        }
    };
    struct Pawn {
        Dispatcher dispatcher;
        Dispatcher& getEventDispatcher() { return dispatcher; }
    };

    using omp_index::pawn::subscribeEvents;
    Pawn candidate, other;
    Pawn* subscribed = nullptr;
    int handler = 0;
    REQUIRE(!subscribeEvents(subscribed, candidate, handler) && subscribed == nullptr);
    candidate.dispatcher.result = Dispatcher::Result::allocationFailure;
    REQUIRE(!subscribeEvents(subscribed, candidate, handler) && subscribed == nullptr);
    candidate.dispatcher.result = Dispatcher::Result::accept;
    REQUIRE(subscribeEvents(subscribed, candidate, handler) && subscribed == &candidate);
    REQUIRE(subscribeEvents(subscribed, candidate, handler) && candidate.dispatcher.calls == 3);
    REQUIRE(!subscribeEvents(subscribed, other, handler) && subscribed == &candidate && other.dispatcher.calls == 0);
}

struct TestAmx {
    static constexpr std::size_t heap = 32;
    static constexpr std::size_t stack = 48;
    AMX amx{};
    std::array<cell, 64> cells{};

    TestAmx() {
        amx.data = reinterpret_cast<unsigned char*>(cells.data());
        amx.hea = address(heap);
        amx.stk = address(stack);
        amx.stp = address(cells.size());
    }

    static constexpr cell address(std::size_t index) {
        return static_cast<cell>(index * sizeof(cell));
    }

    AMX_NATIVE native(std::string_view name) const {
        const auto* begin = native_table();
        const auto* end = begin + native_count();
        const auto* result = std::find_if(begin, end, [name](const auto& item) { return item.name == name; });
        REQUIRE(result != end && result->func != nullptr);
        return result->func;
    }

    Status call(std::string_view name, std::initializer_list<cell> args) {
        cells[stack] = address(args.size());
        std::copy(args.begin(), args.end(), cells.begin() + stack + 1);
        return static_cast<Status>(native(name)(&amx, &cells[stack]));
    }
};

constexpr auto at = TestAmx::address;

void bounds() {
    TestAmx vm;
    vm.cells[48] = at(2);
    const Memory actual(vm.amx);
    REQUIRE(actual.frame(&vm.cells[48], 2).size() == 3);
    REQUIRE(actual.frame(&vm.cells[49], 2).empty());
    REQUIRE(actual.frame(&vm.cells[48], 3).empty());
    REQUIRE(actual.cells(at(31), 1).size() == 1);
    REQUIRE(actual.cells(at(31), 2).empty());
    REQUIRE(actual.cells(at(33), 1).empty());
    REQUIRE(actual.cells(at(47), 2).empty());
    REQUIRE(actual.cells(at(63), 1).size() == 1);
    REQUIRE(actual.cells(at(63), 2).empty());
    REQUIRE(actual.cells(-1, 1).empty());
    REQUIRE(actual.cells(1, 1).empty());
    REQUIRE(actual.cells(0, 0).empty());
    REQUIRE(actual.cells(0, std::numeric_limits<std::size_t>::max()).empty());

    AMX invalid = vm.amx;
    invalid.hea = -at(1);
    REQUIRE(Memory(invalid).cells(0, 1).empty());
    invalid = vm.amx;
    invalid.stk = invalid.hea - at(1);
    REQUIRE(Memory(invalid).cells(0, 1).empty());
    invalid = vm.amx;
    invalid.stp = invalid.stk - at(1);
    REQUIRE(Memory(invalid).cells(0, 1).empty());
    invalid = vm.amx;
    ++invalid.hea;
    REQUIRE(Memory(invalid).cells(0, 1).empty());
    invalid = vm.amx;
    ++invalid.data;
    REQUIRE(Memory(invalid).cells(0, 1).empty());

    alignas(cell) std::array<unsigned char, 512> inlineImage{};
    auto* header = new (inlineImage.data()) AMX_HEADER{};
    header->dat = 128;
    header->stp = header->dat + at(65);
    vm.amx.data = nullptr;
    vm.amx.base = inlineImage.data();
    REQUIRE(Memory(vm.amx).cells(at(4), 2).size() == 2);
    header->stp -= 1;
    REQUIRE(Memory(vm.amx).cells(at(4), 2).empty());
    header->dat = -at(1);
    REQUIRE(Memory(vm.amx).cells(at(4), 2).empty());
    header->dat = 129;
    REQUIRE(Memory(vm.amx).cells(at(4), 2).empty());
}

void boundary_dispatch() {
    REQUIRE(native_count() == 24);
    FaultMemory upstream;
    Manager manager({}, &upstream);
    Bridge bridge(manager);
    TestAmx first;
    TestAmx second;
    REQUIRE(manager.attach(&first.amx) == Status::ok);
    REQUIRE(manager.attach(&second.amx) == Status::ok);

    constexpr auto handle = at(0);
    constexpr auto scalar = at(3);
    constexpr auto ids = at(4);
    constexpr auto indices = at(8);
    constexpr auto statuses = at(12);
    constexpr auto failed = at(20);
    constexpr auto stats = at(24);

    REQUIRE(first.call("idx_get_version", {at(30)}) == Status::invalid_argument);
    REQUIRE(first.call("idx_get_version", {at(TestAmx::stack + 1)}) == Status::invalid_argument);
    first.cells[27] = 81;
    REQUIRE(first.call("idx_get_version", {at(24)}) == Status::ok);
    REQUIRE(first.cells[24] == 2 && first.cells[25] == 0 && first.cells[26] == 0);
    REQUIRE(first.cells[27] == 81);
    REQUIRE(first.call("idx_create", {1}) == Status::invalid_argument);
    REQUIRE(first.call("idx_create", {1, at(30)}) == Status::invalid_argument);
    upstream.remaining = 0;
    REQUIRE(first.call("idx_create", {1, handle}) == Status::allocation);
    REQUIRE(first.cells[0] == 0 && first.cells[1] == 0 && first.cells[2] == 0);
    upstream.remaining = unlimitedAllocations;
    REQUIRE(first.call("idx_create", {1, handle}) == Status::ok);
    const std::array<cell, 3> token{first.cells[0], first.cells[1], first.cells[2]};
    REQUIRE(first.call("idx_create", {0, handle}) == Status::conflict);
    REQUIRE(std::equal(token.begin(), token.end(), first.cells.begin()));

    std::copy(token.begin(), token.end(), second.cells.begin());
    REQUIRE(second.call("idx_create", {1, handle}) == Status::wrong_owner);
    REQUIRE(second.call("idx_destroy", {handle}) == Status::wrong_owner);
    second.cells[3] = 41;
    REQUIRE(second.call("idx_get", {handle, -21, scalar}) == Status::wrong_owner);
    REQUIRE(second.cells[3] == 41);
    second.cells[8] = -1;
    second.cells[4] = 43;
    second.cells[12] = 47;
    REQUIRE(second.call("idx_get_ids_many", {handle, 1, indices, 1, ids, 1, statuses, 1}) ==
        Status::invalid_argument);
    REQUIRE(second.cells[4] == 43 && second.cells[12] == 47);
    REQUIRE(second.call("idx_get_stats", {handle, at(31), 7}) == Status::invalid_argument);
    REQUIRE(second.call("idx_get_stats", {handle, handle, 7}) == Status::invalid_argument);
    REQUIRE(std::equal(token.begin(), token.end(), second.cells.begin()));
    second.cells[24] = 49;
    REQUIRE(second.call("idx_get_stats", {handle, stats, 7}) == Status::wrong_owner);
    REQUIRE(second.cells[24] == 49);

    upstream.remaining = 0;
    REQUIRE(first.call("idx_set", {handle, -21, 2, 0}) == Status::allocation);
    first.cells[3] = 91;
    REQUIRE(first.call("idx_get", {handle, -21, scalar}) == Status::not_found);
    REQUIRE(first.cells[3] == 91);
    upstream.remaining = unlimitedAllocations;
    REQUIRE(first.call("idx_set", {handle, -21, 2, 0}) == Status::ok);
    REQUIRE(first.call("idx_get", {handle, -21, handle}) == Status::invalid_argument);
    REQUIRE(first.call("idx_get", {handle, -21, scalar}) == Status::ok);
    REQUIRE(first.cells[3] == 2);

    first.cells[4] = -21;
    first.cells[5] = 81;
    first.cells[8] = 41;
    first.cells[9] = 42;
    first.cells[12] = 51;
    first.cells[13] = 52;
    REQUIRE(first.call("idx_get_many", {handle, 2, ids, 2, indices, 2, indices, 2}) == Status::invalid_argument);
    REQUIRE(first.call("idx_get_many", {handle, 2, ids, 2, ids, 2, statuses, 2}) == Status::invalid_argument);
    REQUIRE(first.call("idx_get_many", {handle, 2, ids, 2, indices, 1, statuses, 2}) == Status::capacity);
    REQUIRE(first.call("idx_get_many", {handle, 2, ids, 2, at(31), 2, statuses, 2}) == Status::invalid_argument);
    REQUIRE(first.cells[8] == 41 && first.cells[9] == 42 && first.cells[12] == 51 && first.cells[13] == 52);
    REQUIRE(first.call("idx_get_many", {handle, 2, ids, 2, indices, 2, statuses, 2}) == Status::ok);
    REQUIRE(first.cells[8] == 2 && first.cells[9] == 42);
    REQUIRE(first.cells[12] == 0 && first.cells[13] == static_cast<cell>(Status::not_found));

    first.cells[9] = -1;
    REQUIRE(first.call("idx_get_ids_many", {handle, 2, indices, 2, ids, 2, statuses, 2}) == Status::invalid_argument);
    REQUIRE(first.cells[4] == -21 && first.cells[5] == 81);
    REQUIRE(first.call("idx_get_many", {handle, 0, -1, 0, -1, 0, -1, 0}) == Status::ok);
    REQUIRE(first.call("idx_get_many", {handle, 4097, ids, 4097, indices, 4097, statuses, 4097}) == Status::capacity);
    REQUIRE(first.call("idx_set_many", {handle, 0, -1, 0, -1, 0, failed, 0}) == Status::ok);
    REQUIRE(first.cells[20] == -1);
    first.cells[20] = 77;
    REQUIRE(first.call("idx_remove_many", {handle, 2, ids, 2, ids}) == Status::invalid_argument);
    REQUIRE(first.cells[4] == -21 && first.cells[20] == 77);
    REQUIRE(first.call("idx_remove_many", {handle, 2, ids, 2, failed}) == Status::not_found);
    REQUIRE(first.cells[20] == 1);
    REQUIRE(first.call("idx_get_stats", {handle, stats, 6}) == Status::capacity);
    REQUIRE(first.call("idx_get_stats", {handle, stats, 7}) == Status::ok);
    REQUIRE(first.cells[24] == 1 && first.cells[25] == 1 && first.cells[26] == 1);

    REQUIRE(first.call("idx_destroy", {handle}) == Status::ok);
    REQUIRE(std::equal(token.begin(), token.end(), first.cells.begin()));
    REQUIRE(first.call("idx_destroy", {handle}) == Status::invalid_handle);
    first.cells[31] = 54;
    REQUIRE(first.call("idx_get_stats", {handle, at(31), 7}) == Status::invalid_argument);
    REQUIRE(first.cells[31] == 54);
    REQUIRE(first.call("idx_create", {1, handle}) == Status::ok);
    REQUIRE(first.cells[0] == token[0] && first.cells[1] != token[1]);
    manager.detach(&first.amx);
    REQUIRE(first.call("idx_count", {handle}) == Status::invalid_argument);
    REQUIRE(first.call("idx_count", {handle, scalar}) == Status::internal);
    REQUIRE(manager.attach(&first.amx) == Status::ok);
    REQUIRE(first.call("idx_count", {handle, scalar}) == Status::invalid_handle);
    bridge.close();
    REQUIRE(first.call("idx_get_version", {stats}) == Status::internal);
    REQUIRE(first.cells[24] == 1);
}

void group_dispatch() {
    FaultMemory upstream;
    omp_index::Limits limits;
    limits.batchRows = 2;
    Manager manager(limits, &upstream);
    Bridge bridge(manager);
    TestAmx first, second;
    REQUIRE(manager.attach(&first.amx) == Status::ok);
    REQUIRE(manager.attach(&second.amx) == Status::ok);

    constexpr auto group = at(0);
    constexpr auto stage = at(3);
    constexpr auto pair = at(6);
    constexpr auto key = at(9);
    constexpr auto members = at(12);
    constexpr auto written = at(20);
    constexpr auto total = at(21);
    constexpr auto stats = at(22);
    constexpr auto low = std::numeric_limits<cell>::min();
    constexpr auto high = std::numeric_limits<cell>::max();

    REQUIRE(first.call("idx_group_create", {at(30)}) == Status::invalid_argument);
    upstream.remaining = 0;
    REQUIRE(first.call("idx_group_create", {group}) == Status::allocation);
    REQUIRE(first.cells[0] == 0 && first.cells[1] == 0 && first.cells[2] == 0);
    upstream.remaining = unlimitedAllocations;
    REQUIRE(first.call("idx_group_create", {group}) == Status::ok);
    const std::array<cell, 3> token{first.cells[0], first.cells[1], first.cells[2]};
    REQUIRE(first.call("idx_group_create", {group}) == Status::conflict);
    REQUIRE(first.call("idx_create", {0, group}) == Status::conflict);
    REQUIRE(first.call("idx_create", {2, pair}) == Status::invalid_argument);
    REQUIRE(first.call("idx_create", {1, pair}) == Status::ok);
    REQUIRE(first.call("idx_group_create", {pair}) == Status::conflict);
    REQUIRE(first.call("idx_group_create", {stage}) == Status::ok);

    std::copy(token.begin(), token.end(), second.cells.begin());
    std::fill(second.cells.begin() + 12, second.cells.begin() + 22, 41);
    REQUIRE(second.call("idx_group_create", {group}) == Status::wrong_owner);
    REQUIRE(second.call("idx_group_set", {group, low, high, 0}) == Status::wrong_owner);
    REQUIRE(second.call("idx_remove", {group, low}) == Status::wrong_owner);
    REQUIRE(second.call("idx_group_read", {group, low, 0, members, 2, written, total}) == Status::wrong_owner);
    REQUIRE(second.cells[12] == 41 && second.cells[13] == 41 && second.cells[20] == 41 && second.cells[21] == 41);

    upstream.remaining = 0;
    REQUIRE(first.call("idx_group_set", {group, high, low, 0}) == Status::allocation);
    REQUIRE(first.call("idx_count", {group, key}) == Status::ok && first.cells[9] == 0);
    upstream.remaining = unlimitedAllocations;
    REQUIRE(first.call("idx_group_set", {group, high, low, 3}) == Status::invalid_argument);
    REQUIRE(first.call("idx_group_set", {group, high, low, 2}) == Status::not_found);
    REQUIRE(first.call("idx_group_set", {group, high, low, 1}) == Status::ok);
    REQUIRE(first.call("idx_group_set", {group, high, low, 1}) == Status::duplicate_id);
    REQUIRE(first.call("idx_group_set", {group, high, low, 2}) == Status::ok);
    REQUIRE(first.call("idx_group_set", {group, low, low, 0}) == Status::ok);
    REQUIRE(first.call("idx_group_set", {group, -2, low, 0}) == Status::ok);
    REQUIRE(first.call("idx_group_get_key", {group, high, key}) == Status::ok && first.cells[9] == low);
    REQUIRE(first.call("idx_group_get_key", {group, 13, key}) == Status::not_found && first.cells[9] == low);
    REQUIRE(first.call("idx_group_get_key", {group, high, at(1)}) == Status::invalid_argument);

    first.cells[12] = first.cells[13] = first.cells[14] = first.cells[20] = first.cells[21] = 41;
    REQUIRE(first.call("idx_group_read", {group, low, -1, members, 2, written, total}) == Status::invalid_argument);
    REQUIRE(first.call("idx_group_read", {group, low, 0, members, -1, written, total}) == Status::invalid_argument);
    REQUIRE(first.call("idx_group_read", {group, low, 0, at(31), 2, written, total}) == Status::invalid_argument);
    REQUIRE(first.call("idx_group_read", {group, low, 0, at(TestAmx::stack + 1), 2, written, total}) == Status::invalid_argument);
    REQUIRE(first.call("idx_group_read", {group, low, 0, members, 2, members, total}) == Status::invalid_argument);
    REQUIRE(first.call("idx_group_read", {group, low, 0, members, 2, written, written}) == Status::invalid_argument);
    REQUIRE(first.call("idx_group_read", {group, low, 0, group, 2, written, total}) == Status::invalid_argument);
    REQUIRE(first.call("idx_group_read", {group, low, 0, members, 2, at(1), total}) == Status::invalid_argument);
    REQUIRE(first.cells[12] == 41 && first.cells[13] == 41 && first.cells[20] == 41 && first.cells[21] == 41);

    REQUIRE(first.call("idx_group_read", {group, low, 0, -1, 0, written, total}) == Status::ok);
    REQUIRE(first.cells[20] == 0 && first.cells[21] == 3);
    REQUIRE(first.call("idx_group_read", {group, high, 0, members, 2, written, total}) == Status::ok);
    REQUIRE(first.cells[20] == 0 && first.cells[21] == 0 && first.cells[12] == 41);
    REQUIRE(first.call("idx_group_read", {group, low, high, members, 2, written, total}) == Status::ok);
    REQUIRE(first.cells[20] == 0 && first.cells[21] == 3 && first.cells[12] == 41);
    REQUIRE(first.call("idx_group_read", {group, low, 3, members, 2, written, total}) == Status::ok);
    REQUIRE(first.cells[20] == 0 && first.cells[21] == 3 && first.cells[12] == 41 && first.cells[13] == 41);
    REQUIRE(first.call("idx_group_read", {group, low, 0, members, high, written, total}) == Status::ok);
    REQUIRE(first.cells[20] == 2 && first.cells[21] == 3 && first.cells[14] == 41);
    std::array<cell, 3> page{first.cells[12], first.cells[13], 0};
    REQUIRE(first.call("idx_group_read", {group, low, 2, members, 2, written, total}) == Status::ok);
    REQUIRE(first.cells[20] == 1 && first.cells[21] == 3 && first.cells[13] == page[1]);
    page[2] = first.cells[12];
    std::sort(page.begin(), page.end());
    REQUIRE((page == std::array<cell, 3>{low, -2, high}));

    REQUIRE(first.call("idx_group_set", {group, high, high, 2}) == Status::ok);
    REQUIRE(first.call("idx_group_get_key", {group, high, key}) == Status::ok && first.cells[9] == high);
    REQUIRE(first.call("idx_remove", {group, low}) == Status::ok);
    REQUIRE(first.call("idx_group_get_key", {group, low, key}) == Status::not_found && first.cells[9] == high);
    REQUIRE(first.call("idx_group_read", {group, low, 0, members, 2, written, total}) == Status::ok);
    REQUIRE(first.cells[12] == -2 && first.cells[20] == 1 && first.cells[21] == 1);
    REQUIRE(first.call("idx_remove", {group, low}) == Status::not_found);
    REQUIRE(first.call("idx_shrink", {group}) == Status::ok);
    REQUIRE(first.call("idx_count", {group, key}) == Status::ok && first.cells[9] == 2);

    std::fill_n(first.cells.begin() + 22, 9, 41);
    REQUIRE(first.call("idx_get_stats", {group, stats, 7}) == Status::capacity);
    REQUIRE(std::all_of(first.cells.begin() + 22, first.cells.begin() + 31, [](auto v) { return v == 41; }));
    const auto beforeInaccessibleStats = first.cells;
    REQUIRE(first.call("idx_get_stats", {group, at(25), 8}) == Status::invalid_argument);
    REQUIRE(std::equal(first.cells.begin(), first.cells.begin() + TestAmx::heap, beforeInaccessibleStats.begin()));
    REQUIRE(first.call("idx_get_stats", {pair, at(25), 8}) == Status::ok);
    std::fill_n(first.cells.begin() + 22, 9, 41);
    REQUIRE(first.call("idx_get_stats", {group, stats, 9}) == Status::ok);
    REQUIRE(first.cells[22] == 2 && first.cells[23] == 2 && first.cells[24] == 2);
    REQUIRE(first.cells[25] >= 2 && first.cells[26] >= 2 && (first.cells[27] != 0 || first.cells[28] != 0));
    REQUIRE(first.cells[29] == 2 && first.cells[30] == 41);
    REQUIRE(first.call("idx_get_stats", {pair, stats, 8}) == Status::ok);
    REQUIRE(first.cells[22] == 1 && first.cells[23] == 1 && first.cells[24] == 0 && first.cells[29] == 2);

    REQUIRE(first.call("idx_swap", {group, pair}) == Status::mode);
    REQUIRE(first.call("idx_get", {group, -2, key}) == Status::mode);
    REQUIRE(first.call("idx_get_id", {group, 0, key}) == Status::mode);
    REQUIRE(first.call("idx_set", {group, -2, 1, 0}) == Status::mode);
    REQUIRE(first.call("idx_reserve", {group, 0}) == Status::mode);
    REQUIRE(first.call("idx_remove_index", {group, 0}) == Status::mode);
    REQUIRE(first.call("idx_remove_if", {group, -2, 0}) == Status::mode);
    REQUIRE(first.call("idx_compare_exchange", {group, -2, 0, 1}) == Status::mode);
    REQUIRE(first.call("idx_set_many", {group, 0, -1, 0, -1, 0, written, 0}) == Status::mode);
    REQUIRE(first.call("idx_get_many", {group, 0, -1, 0, -1, 0, -1, 0}) == Status::mode);
    REQUIRE(first.call("idx_get_ids_many", {group, 0, -1, 0, -1, 0, -1, 0}) == Status::mode);
    first.cells[10] = -1;
    REQUIRE(first.call("idx_get_ids_many", {group, 1, at(10), 1, members, 1, written, 1}) ==
        Status::invalid_argument);
    REQUIRE(first.call("idx_remove_many", {group, 0, -1, 0, written}) == Status::mode);
    REQUIRE(first.call("idx_group_set", {pair, low, low, 0}) == Status::mode);
    REQUIRE(first.call("idx_group_get_key", {pair, low, key}) == Status::mode && first.cells[9] == 2);
    REQUIRE(first.call("idx_group_read", {pair, low, 0, members, 2, written, total}) == Status::mode);
    REQUIRE(first.cells[12] == -2 && first.cells[20] == 1 && first.cells[21] == 1);

    REQUIRE(first.call("idx_swap", {group, stage}) == Status::ok);
    REQUIRE(first.call("idx_count", {group, key}) == Status::ok && first.cells[9] == 0);
    REQUIRE(first.call("idx_count", {stage, key}) == Status::ok && first.cells[9] == 2);
    REQUIRE(first.call("idx_clear", {stage}) == Status::ok);
    REQUIRE(first.call("idx_count", {stage, key}) == Status::ok && first.cells[9] == 0);
    REQUIRE(first.call("idx_destroy", {group}) == Status::ok);
    REQUIRE(std::equal(token.begin(), token.end(), first.cells.begin()));
    REQUIRE(first.call("idx_group_read", {group, low, 0, members, 2, written, total}) == Status::invalid_handle);
    REQUIRE(first.call("idx_create", {0, group}) == Status::ok);
    REQUIRE(first.cells[0] == token[0] && (first.cells[1] != token[1] || first.cells[2] != token[2]));
    std::copy(token.begin(), token.end(), first.cells.begin());
    REQUIRE(first.call("idx_group_get_key", {group, high, key}) == Status::invalid_handle);

    constexpr auto groupAtEighthCell = at(29);
    REQUIRE(first.call("idx_group_create", {groupAtEighthCell}) == Status::ok);
    const auto beforeStats = first.cells;
    REQUIRE(first.call("idx_get_stats", {groupAtEighthCell, stats, 8}) == Status::invalid_argument);
    REQUIRE(std::equal(first.cells.begin(), first.cells.begin() + TestAmx::heap, beforeStats.begin()));
}

void registration_and_handles() {
    Manager manager;
    Bridge bridge(manager);
    TestAmx owner, other;
    REQUIRE(manager.attach(&owner.amx) == Status::ok);
    REQUIRE(manager.attach(&other.amx) == Status::ok);

    constexpr auto handle = at(0);
    constexpr auto query = at(4);
    constexpr auto values = at(8);
    constexpr auto results = at(12);
    constexpr auto written = at(16);
    constexpr auto total = at(17);
    constexpr auto stats = at(24);
    struct Call {
        std::string_view name;
        std::initializer_list<cell> args;
    };
    const Call consumers[]{
        {"idx_destroy", {handle}}, {"idx_clear", {handle}}, {"idx_reserve", {handle, 4}},
        {"idx_shrink", {handle}}, {"idx_count", {handle, values}}, {"idx_swap", {handle, handle}},
        {"idx_set", {handle, -23, 9, 0}}, {"idx_get", {handle, -23, values}},
        {"idx_get_id", {handle, 9, values}}, {"idx_remove", {handle, -23}},
        {"idx_remove_index", {handle, 9}}, {"idx_remove_if", {handle, -23, 9}},
        {"idx_compare_exchange", {handle, -23, 9, 8}},
        {"idx_set_many", {handle, 1, query, 1, values, 1, written, 0}},
        {"idx_get_many", {handle, 1, query, 1, values, 1, results, 1}},
        {"idx_get_ids_many", {handle, 1, query, 1, values, 1, results, 1}},
        {"idx_remove_many", {handle, 1, query, 1, written}},
        {"idx_get_stats", {handle, stats, 8}}, {"idx_group_set", {handle, -23, -9, 0}},
        {"idx_group_get_key", {handle, -23, values}},
        {"idx_group_read", {handle, -9, 0, values, 1, written, total}},
    };
    const Call creatorsAndVersion[]{
        {"idx_create", {1, handle}}, {"idx_group_create", {handle}}, {"idx_get_version", {stats}},
    };
    REQUIRE(static_cast<std::size_t>(native_count()) == std::size(consumers) + std::size(creatorsAndVersion));
    const auto& sentinel = native_table()[native_count()];
    REQUIRE(sentinel.name == nullptr && sentinel.func == nullptr);

    auto emptyData = other.cells;
    std::fill(emptyData.begin() + 3, emptyData.begin() + TestAmx::heap, 71);
    other.cells = emptyData;
    const auto expect = [&other](const Call& call, Status expected) {
        const auto actual = other.call(call.name, call.args);
        if (actual != expected) {
            std::cerr << call.name << " returned " << static_cast<cell>(actual)
                      << ", expected " << static_cast<cell>(expected) << '\n';
        }
        REQUIRE(actual == expected);
    };
    const auto checkData = [&other](const auto& snapshot) {
        REQUIRE(std::equal(other.cells.begin(), other.cells.begin() + TestAmx::heap, snapshot.begin()));
    };
    const auto checkFrames = [&other, &checkData, &emptyData](const Call& call) {
        const auto native = other.native(call.name);
        auto* frame = other.cells.data() + TestAmx::stack;
        std::copy(call.args.begin(), call.args.end(), frame + 1);
        for (const auto argc : {call.args.size() - 1, call.args.size() + 1}) {
            frame[0] = at(argc);
            const auto result = native(&other.amx, frame);
            if (result != -1) {
                std::cerr << call.name << " accepted an incorrect argument count of " << argc << '\n';
            }
            REQUIRE(result == -1);
            checkData(emptyData);
        }
    };
    for (const auto& call : creatorsAndVersion) {
        checkFrames(call);
    }
    for (const auto& call : consumers) {
        checkFrames(call);
        expect(call, Status::invalid_handle);
        checkData(emptyData);
    }

    REQUIRE(owner.call("idx_create", {1, handle}) == Status::ok);
    REQUIRE(owner.call("idx_set", {handle, -23, 9, 0}) == Status::ok);
    auto foreignData = emptyData;
    std::copy_n(owner.cells.begin(), 3, foreignData.begin());
    other.cells = foreignData;
    for (const auto& call : consumers) {
        expect(call, Status::wrong_owner);
        checkData(foreignData);
    }
    REQUIRE(owner.call("idx_count", {handle, values}) == Status::ok && owner.cells[8] == 1);
    REQUIRE(owner.call("idx_get_id", {handle, 9, values}) == Status::ok && owner.cells[8] == -23);
    REQUIRE(owner.call("idx_destroy", {handle}) == Status::ok);
    REQUIRE(owner.call("idx_group_create", {handle}) == Status::ok);
    for (const auto& call : consumers) {
        expect(call, Status::invalid_handle);
        checkData(foreignData);
    }
}

void batch_contract() {
    omp_index::Limits limits;
    limits.batchRows = 3;
    Manager manager(limits);
    Bridge bridge(manager);
    TestAmx vm;
    REQUIRE(manager.attach(&vm.amx) == Status::ok);
    constexpr auto direct = at(0);
    constexpr auto pair = at(3);
    constexpr auto input = at(6);
    constexpr auto values = at(11);
    constexpr auto statuses = at(16);
    constexpr auto failed = at(21);
    constexpr auto low = std::numeric_limits<cell>::min();
    constexpr auto high = std::numeric_limits<cell>::max();

    REQUIRE(vm.call("idx_create", {0, direct}) == Status::ok);
    REQUIRE(vm.call("idx_create", {1, pair}) == Status::ok);
    vm.cells[6] = 0;
    vm.cells[7] = high;
    REQUIRE(vm.call("idx_set_many", {direct, 2, input, 2, input, 2, failed, 0}) == Status::ok);
    REQUIRE(vm.cells[21] == -1);
    REQUIRE(vm.call("idx_set", {direct, low, high, 0}) == Status::ok);

    const std::array<cell, 4> ids{low, -7, low, -99};
    std::copy(ids.begin(), ids.end(), vm.cells.begin() + 6);
    const auto read = [&](std::string_view native, cell handle) {
        return vm.call(native, {handle, 3, input, 4, values, 4, statuses, 4});
    };
    const auto resetOutputs = [&] {
        std::fill_n(vm.cells.begin() + 11, 4, 41);
        std::fill_n(vm.cells.begin() + 16, 4, 53);
    };
    const auto checkResults = [&](cell hit) {
        const std::array<cell, 4> expectedValues{hit, 41, hit, 41};
        const std::array<cell, 4> expectedStatuses{0, -4, 0, 53};
        REQUIRE(std::equal(expectedValues.begin(), expectedValues.end(), vm.cells.begin() + 11));
        REQUIRE(std::equal(expectedStatuses.begin(), expectedStatuses.end(), vm.cells.begin() + 16));
    };
    resetOutputs();
    REQUIRE(read("idx_get_many", direct) == Status::ok);
    checkResults(high);

    REQUIRE(vm.call("idx_set", {pair, low, high, 0}) == Status::ok);
    REQUIRE(vm.call("idx_set", {pair, high, 0, 0}) == Status::ok);
    const std::array<cell, 4> indices{high, 1, high, -1};
    std::copy(indices.begin(), indices.end(), vm.cells.begin() + 6);
    resetOutputs();
    REQUIRE(read("idx_get_ids_many", pair) == Status::ok);
    checkResults(low);

    resetOutputs();
    auto unchanged = vm.cells;
    REQUIRE(read("idx_get_ids_many", direct) == Status::mode);
    REQUIRE(vm.call("idx_get_ids_many", {pair, 4, input, 4, values, 4, statuses, 4}) == Status::capacity);
    REQUIRE(vm.call("idx_get_many", {direct, 0, -1, -1, -1, 0, -1, 0}) == Status::invalid_argument);
    REQUIRE(std::equal(vm.cells.begin(), vm.cells.begin() + TestAmx::heap, unchanged.begin()));
    vm.cells[7] = -1;
    unchanged = vm.cells;
    REQUIRE(read("idx_get_ids_many", pair) == Status::invalid_argument);
    REQUIRE(read("idx_get_ids_many", direct) == Status::invalid_argument);
    REQUIRE(std::equal(vm.cells.begin(), vm.cells.begin() + TestAmx::heap, unchanged.begin()));

    REQUIRE(vm.call("idx_remove_many", {pair, 0, -1, 0, failed}) == Status::ok && vm.cells[21] == -1);
    REQUIRE(vm.call("idx_get_id", {pair, high, values}) == Status::ok && vm.cells[11] == low);
}

void resource_errors() {
    FaultMemory upstream;
    omp_index::Limits limits;
    limits.registriesPerOwner = 1;
    limits.pairsPerRegistry = 2;
    limits.pairsTotal = 2;
    Manager manager(limits, &upstream);
    Bridge bridge(manager);
    TestAmx first, second;
    REQUIRE(manager.attach(&first.amx) == Status::ok);
    REQUIRE(manager.attach(&second.amx) == Status::ok);
    constexpr auto handle = at(0);
    constexpr auto spare = at(3);
    constexpr auto ids = at(6);
    constexpr auto indices = at(8);
    constexpr auto failed = at(10);

    REQUIRE(first.call("idx_create", {1, handle}) == Status::ok);
    std::fill_n(first.cells.begin() + 3, 3, 73);
    REQUIRE(first.call("idx_group_create", {spare}) == Status::capacity);
    REQUIRE(first.cells[3] == 73 && first.cells[4] == 73 && first.cells[5] == 73);
    REQUIRE(second.call("idx_group_create", {handle}) == Status::ok);
    REQUIRE(first.call("idx_reserve", {handle, -1}) == Status::invalid_argument);
    REQUIRE(first.call("idx_reserve", {handle, 3}) == Status::capacity);
    upstream.remaining = 0;
    REQUIRE(first.call("idx_reserve", {handle, 2}) == Status::allocation);
    upstream.remaining = unlimitedAllocations;

    REQUIRE(first.call("idx_set", {handle, -7, 0, 0}) == Status::ok);
    REQUIRE(second.call("idx_group_set", {handle, -8, -9, 0}) == Status::ok);
    first.cells[6] = -6;
    first.cells[8] = 1;
    first.cells[10] = 79;
    REQUIRE(first.call("idx_set_many", {handle, 1, ids, 1, indices, 1, failed, 0}) == Status::capacity);
    REQUIRE(first.cells[10] == 79);
    REQUIRE(first.call("idx_count", {handle, spare}) == Status::ok && first.cells[3] == 1);

    REQUIRE(second.call("idx_destroy", {handle}) == Status::ok);
    upstream.remaining = 0;
    REQUIRE(first.call("idx_set_many", {handle, 1, ids, 1, indices, 1, failed, 0}) == Status::allocation);
    REQUIRE(first.cells[10] == 79);
    first.cells[6] = -7;
    REQUIRE(first.call("idx_remove_many", {handle, 1, ids, 1, failed}) == Status::allocation);
    REQUIRE(first.cells[10] == 79);
    REQUIRE(first.call("idx_get_id", {handle, 0, spare}) == Status::ok && first.cells[3] == -7);
    upstream.remaining = unlimitedAllocations;

    first.cells[6] = -6;
    REQUIRE(first.call("idx_set_many", {handle, 1, ids, 1, indices, 1, failed, 0}) == Status::ok);
    REQUIRE(first.cells[10] == -1);
    REQUIRE(first.call("idx_count", {handle, spare}) == Status::ok && first.cells[3] == 2);
    REQUIRE(first.call("idx_get_id", {handle, 1, spare}) == Status::ok && first.cells[3] == -6);
}

} // namespace

int main(int argc, char** argv) {
    using omp_index::test::Scenario;
    constexpr Scenario scenarios[]{
        {"event_subscription", event_subscription},
        {"bounds", bounds},
        {"boundary_dispatch", boundary_dispatch},
        {"group_dispatch", group_dispatch},
        {"registration_and_handles", registration_and_handles},
        {"batch_contract", batch_contract},
        {"resource_errors", resource_errors},
    };
    return omp_index::test::run(argc, argv, scenarios);
}
