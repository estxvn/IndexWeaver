#include "pawn/amx_memory.hpp"
#include "pawn/pawn_bridge.hpp"

#include <algorithm>
#include <array>
#include <cstdlib>
#include <initializer_list>
#include <iostream>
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

void require(bool passed, const char* test, int line) {
    if (!passed) {
        std::cerr << test << " failed at line " << line << '\n';
        std::exit(1);
    }
}

#define REQUIRE(expression) require((expression), #expression, __LINE__)

class FailingResource final : public std::pmr::memory_resource {
public:
    bool fail = false;

private:
    void* do_allocate(std::size_t bytes, std::size_t alignment) override {
        if (fail) {
            throw std::bad_alloc{};
        }
        return std::pmr::new_delete_resource()->allocate(bytes, alignment);
    }

    void do_deallocate(void* address, std::size_t bytes, std::size_t alignment) override {
        std::pmr::new_delete_resource()->deallocate(address, bytes, alignment);
    }

    bool do_is_equal(const std::pmr::memory_resource& other) const noexcept override {
        return this == &other;
    }
};

struct TestAmx {
    static constexpr std::size_t stack = 48;
    AMX amx{};
    std::array<cell, 64> cells{};

    TestAmx() {
        amx.data = reinterpret_cast<unsigned char*>(cells.data());
        amx.hea = address(32);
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
        REQUIRE(result != end);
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
    REQUIRE(actual.cells(0, std::numeric_limits<std::size_t>::max()).empty());

    alignas(cell) std::array<unsigned char, 512> inlineImage{};
    auto* header = new (inlineImage.data()) AMX_HEADER{};
    header->dat = 128;
    header->stp = header->dat + at(65);
    vm.amx.data = nullptr;
    vm.amx.base = inlineImage.data();
    REQUIRE(Memory(vm.amx).cells(at(4), 2).size() == 2);
    header->stp -= 1;
    REQUIRE(Memory(vm.amx).cells(at(4), 2).empty());
}

void boundary_dispatch() {
    REQUIRE(native_count() == 20);
    FailingResource upstream;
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
    REQUIRE(first.call("idx_get_version", {at(24)}) == Status::ok);
    REQUIRE(first.cells[24] == 2);
    REQUIRE(first.call("idx_create", {1}) == Status::invalid_argument);
    REQUIRE(first.call("idx_create", {1, at(30)}) == Status::invalid_argument);
    upstream.fail = true;
    REQUIRE(first.call("idx_create", {1, handle}) == Status::allocation);
    REQUIRE(first.cells[0] == 0 && first.cells[1] == 0 && first.cells[2] == 0);
    upstream.fail = false;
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

    upstream.fail = true;
    REQUIRE(first.call("idx_set", {handle, -21, 2, 0}) == Status::allocation);
    first.cells[3] = 91;
    REQUIRE(first.call("idx_get", {handle, -21, scalar}) == Status::not_found);
    REQUIRE(first.cells[3] == 91);
    upstream.fail = false;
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

} // namespace

int main() {
    bounds();
    boundary_dispatch();
    std::cout << "Pawn boundary tests passed\n";
}
