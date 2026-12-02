#include "pawn/pawn_bridge.hpp"

#include "omp_index/version.hpp"
#include "pawn/amx_memory.hpp"

#include <algorithm>
#include <bit>
#include <iterator>
#include <new>
#include <stdexcept>

namespace omp_index::pawn {
namespace {

constexpr std::size_t handleCells = 3;
constexpr std::size_t versionCells = 3;
constexpr std::size_t statsCells = 7;
constexpr std::size_t groupStatsCells = 8;
Manager* active = nullptr;

[[nodiscard]] constexpr cell to_cell(Status status) noexcept {
    return static_cast<cell>(status);
}

[[nodiscard]] Handle decode(std::span<const cell> span) noexcept {
    const auto low = std::bit_cast<ucell>(span[1]);
    const auto high = std::bit_cast<ucell>(span[2]);
    return {std::bit_cast<ucell>(span[0]), (std::uint64_t{high} << 32) | low};
}

void write_words(std::span<cell> destination, std::uint64_t bits) noexcept {
    destination[0] = std::bit_cast<cell>(static_cast<ucell>(bits));
    destination[1] = std::bit_cast<cell>(static_cast<ucell>(bits >> 32));
}

void encode(std::span<cell> span, Handle handle) noexcept {
    span[0] = std::bit_cast<cell>(handle.slot);
    write_words(span.subspan(1), handle.generation);
}

struct Context {
    Manager& manager;
    OwnerId owner;
    const Memory& memory;
    std::span<const cell> args;

    [[nodiscard]] std::span<const cell> handle(std::size_t at = 1) const noexcept {
        return memory.cells(args[at], handleCells);
    }

    [[nodiscard]] std::span<cell> output(std::size_t at, std::size_t count = 1) const noexcept {
        const auto result = memory.cells(args[at], count);
        return overlap(args, result) ? std::span<cell>{} : result;
    }
};

template<std::size_t Argc, bool OwnsRegistry = true, typename Function>
cell invoke(AMX* amx, const cell* params, Function function) noexcept {
    if (!amx || !params) {
        return to_cell(Status::invalid_argument);
    }
    if (!active) {
        return to_cell(Status::internal);
    }
    const Memory memory(*amx);
    const auto frame = memory.frame(params, Argc);
    if (frame.empty()) {
        return to_cell(Status::invalid_argument);
    }
    try {
        const auto status = function(Context{*active, amx, memory, frame});
        if constexpr (OwnsRegistry) {
            // The ordinary resolution path checks a live slot's owner in O(1).
            // Consult the owner list only to distinguish an unattached caller.
            if ((status == Status::invalid_handle || status == Status::wrong_owner) &&
                !active->attached(amx)) {
                return to_cell(Status::internal);
            }
        }
        return to_cell(status);
    } catch (const std::bad_alloc&) {
        return to_cell(Status::allocation);
    } catch (...) {
        return to_cell(Status::internal);
    }
}

template<bool Groups>
cell AMX_NATIVE_CALL create(AMX* amx, const cell* p) {
    return invoke<Groups ? 1 : 2>(amx, p, [](const Context& c) {
        const auto out = c.output(Groups ? 1 : 2, handleCells);
        if (out.empty()) {
            return Status::invalid_argument;
        }
        auto handle = decode(out);
        Status status;
        if constexpr (Groups) {
            status = c.manager.createGroup(c.owner, handle);
        } else {
            const auto mode = static_cast<Mode>(c.args[1]);
            if (mode != Mode::direct && mode != Mode::bidirectional) {
                return Status::invalid_argument;
            }
            status = c.manager.create(c.owner, mode, handle);
        }
        if (status == Status::ok) {
            encode(out, handle);
        }
        return status;
    });
}

template<auto Operation>
cell AMX_NATIVE_CALL handle_op(AMX* amx, const cell* p) {
    return invoke<1>(amx, p, [](const Context& c) {
        const auto handle = c.handle();
        if (handle.empty()) {
            return Status::invalid_argument;
        }
        return (c.manager.*Operation)(c.owner, decode(handle));
    });
}

cell AMX_NATIVE_CALL reserve(AMX* amx, const cell* p) {
    return invoke<2>(amx, p, [](const Context& c) {
        const auto handle = c.handle();
        if (handle.empty() || c.args[2] < 0) {
            return Status::invalid_argument;
        }
        return c.manager.reserve(c.owner, decode(handle), static_cast<std::size_t>(c.args[2]));
    });
}

[[nodiscard]] bool representable(std::size_t size) noexcept {
    return size <= static_cast<std::size_t>(std::numeric_limits<cell>::max());
}

cell AMX_NATIVE_CALL count(AMX* amx, const cell* p) {
    return invoke<2>(amx, p, [](const Context& c) {
        const auto handle = c.handle();
        const auto out = c.output(2);
        if (handle.empty() || out.empty() || overlap(handle, out)) {
            return Status::invalid_argument;
        }
        std::size_t rows;
        const auto status = c.manager.count(c.owner, decode(handle), rows);
        if (status != Status::ok) {
            return status;
        }
        if (!representable(rows)) {
            return Status::internal;
        }
        out[0] = static_cast<cell>(rows);
        return Status::ok;
    });
}

cell AMX_NATIVE_CALL swap(AMX* amx, const cell* p) {
    return invoke<2>(amx, p, [](const Context& c) {
        const auto left = c.handle();
        const auto right = c.handle(2);
        if (left.empty() || right.empty()) {
            return Status::invalid_argument;
        }
        return c.manager.swap(c.owner, decode(left), decode(right));
    });
}

[[nodiscard]] bool valid_write_mode(WriteMode mode) noexcept {
    return mode == WriteMode::upsert || mode == WriteMode::insert_only ||
           mode == WriteMode::update_only;
}

cell AMX_NATIVE_CALL group_set(AMX* amx, const cell* p) {
    return invoke<4>(amx, p, [](const Context& c) {
        const auto handle = c.handle();
        const auto mode = static_cast<WriteMode>(c.args[4]);
        if (handle.empty() || !valid_write_mode(mode)) {
            return Status::invalid_argument;
        }
        return c.manager.groupSet(c.owner, decode(handle), c.args[2], c.args[3], mode);
    });
}

cell AMX_NATIVE_CALL group_get_key(AMX* amx, const cell* p) {
    return invoke<3>(amx, p, [](const Context& c) {
        const auto handle = c.handle();
        const auto out = c.output(3);
        if (handle.empty() || out.empty() || overlap(handle, out)) {
            return Status::invalid_argument;
        }
        return c.manager.groupGetKey(c.owner, decode(handle), c.args[2], out[0]);
    });
}

cell AMX_NATIVE_CALL group_read(AMX* amx, const cell* p) {
    return invoke<7>(amx, p, [](const Context& c) {
        if (c.args[3] < 0 || c.args[5] < 0) {
            return Status::invalid_argument;
        }
        const auto page = std::min(static_cast<std::size_t>(c.args[5]), c.manager.limits().batchRows);
        const auto handle = c.handle();
        const auto members = c.output(4, page);
        const auto written = c.output(6);
        const auto total = c.output(7);
        if (handle.empty() || members.size() != page || written.empty() || total.empty() ||
            overlap(handle, members) || overlap(handle, written) || overlap(handle, total) ||
            overlap(members, written) || overlap(members, total) || overlap(written, total)) {
            return Status::invalid_argument;
        }
        std::size_t writtenRows, totalRows;
        const auto status = c.manager.groupRead(c.owner, decode(handle), c.args[2],
            static_cast<std::size_t>(c.args[3]), members, writtenRows, totalRows);
        if (status == Status::ok) {
            // Manager limits bound both counts to the signed Pawn cell range.
            written[0] = static_cast<cell>(writtenRows);
            total[0] = static_cast<cell>(totalRows);
        }
        return status;
    });
}

cell AMX_NATIVE_CALL set(AMX* amx, const cell* p) {
    return invoke<4>(amx, p, [](const Context& c) {
        const auto handle = c.handle();
        const auto mode = static_cast<WriteMode>(c.args[4]);
        if (handle.empty() || c.args[3] < 0 || !valid_write_mode(mode)) {
            return Status::invalid_argument;
        }
        return c.manager.set(c.owner, decode(handle), c.args[2], c.args[3], mode);
    });
}

template<bool Inverse>
cell AMX_NATIVE_CALL get(AMX* amx, const cell* p) {
    return invoke<3>(amx, p, [](const Context& c) {
        const auto handle = c.handle();
        const auto out = c.output(3);
        if (handle.empty() || out.empty() || overlap(handle, out) ||
            (Inverse && c.args[2] < 0)) {
            return Status::invalid_argument;
        }
        const Index* index = nullptr;
        const auto status = c.manager.resolve(c.owner, decode(handle), index);
        if (status != Status::ok) {
            return status;
        }
        if constexpr (Inverse) {
            return index->getId(c.args[2], out[0]);
        } else {
            return index->get(c.args[2], out[0]);
        }
    });
}

template<bool Inverse>
cell AMX_NATIVE_CALL remove(AMX* amx, const cell* p) {
    return invoke<2>(amx, p, [](const Context& c) {
        const auto handle = c.handle();
        if (handle.empty() || (Inverse && c.args[2] < 0)) {
            return Status::invalid_argument;
        }
        if constexpr (Inverse) {
            return c.manager.removeIndex(c.owner, decode(handle), c.args[2]);
        } else {
            return c.manager.remove(c.owner, decode(handle), c.args[2]);
        }
    });
}

template<bool Replace>
cell AMX_NATIVE_CALL mutate_if(AMX* amx, const cell* p) {
    return invoke<Replace ? 4 : 3>(amx, p, [](const Context& c) {
        const auto handle = c.handle();
        if (handle.empty() || c.args[3] < 0 || (Replace && c.args[4] < 0)) {
            return Status::invalid_argument;
        }
        if constexpr (Replace) {
            return c.manager.compareExchange(c.owner, decode(handle), c.args[2], c.args[3], c.args[4]);
        } else {
            return c.manager.removeIf(c.owner, decode(handle), c.args[2], c.args[3]);
        }
    });
}

template<class... Capacities>
[[nodiscard]] Status batch_limits(const Context& c, Capacities... capacities) noexcept {
    const auto rows = c.args[2];
    if (rows < 0 || ((capacities < 0) || ...)) {
        return Status::invalid_argument;
    }
    if (static_cast<std::size_t>(rows) > c.manager.limits().batchRows ||
        ((rows > capacities) || ...)) {
        return Status::capacity;
    }
    return Status::ok;
}

template<bool Inverse>
cell AMX_NATIVE_CALL get_many(AMX* amx, const cell* p) {
    return invoke<8>(amx, p, [](const Context& c) {
        const auto limits = batch_limits(c, c.args[4], c.args[6], c.args[8]);
        if (limits != Status::ok) {
            return limits;
        }
        const auto rows = static_cast<std::size_t>(c.args[2]);
        const auto handle = c.handle();
        const auto input = c.memory.cells(c.args[3], rows);
        const auto values = c.output(5, rows);
        const auto statuses = c.output(7, rows);
        if (handle.empty() || input.size() != rows || values.size() != rows || statuses.size() != rows ||
            overlap(handle, values) || overlap(handle, statuses) || overlap(input, values) ||
            overlap(input, statuses) || overlap(values, statuses)) {
            return Status::invalid_argument;
        }
        if constexpr (Inverse) {
            if (std::any_of(input.begin(), input.end(), [](cell key) { return key < 0; })) {
                return Status::invalid_argument;
            }
        }
        const Index* index = nullptr;
        const auto status = c.manager.resolve(c.owner, decode(handle), index);
        if (status != Status::ok) {
            return status;
        }
        if constexpr (Inverse) {
            if (index->mode() != Mode::bidirectional) {
                return Status::mode;
            }
        }
        // With the range and mode checked, reads are allocation-free and each
        // engine operation yields either a hit (with value) or a miss.
        for (std::size_t i = 0; i < rows; ++i) {
            if constexpr (Inverse) {
                statuses[i] = to_cell(index->getId(input[i], values[i]));
            } else {
                statuses[i] = to_cell(index->get(input[i], values[i]));
            }
        }
        return Status::ok;
    });
}

template<bool Insert>
cell AMX_NATIVE_CALL mutate_many(AMX* amx, const cell* p) {
    return invoke<Insert ? 8 : 5>(amx, p, [](const Context& c) {
        Status limits;
        if constexpr (Insert) {
            limits = batch_limits(c, c.args[4], c.args[6]);
        } else {
            limits = batch_limits(c, c.args[4]);
        }
        if (limits != Status::ok) {
            return limits;
        }
        const auto rows = static_cast<std::size_t>(c.args[2]);
        const auto handle = c.handle();
        const auto ids = c.memory.cells(c.args[3], rows);
        const auto failed = c.output(Insert ? 7 : 5);
        if (handle.empty() || ids.size() != rows || failed.empty() ||
            overlap(handle, failed) || overlap(ids, failed)) {
            return Status::invalid_argument;
        }

        // This marker is outside the allowable failed-row range.
        constexpr auto unchanged = std::numeric_limits<cell>::max();
        auto failedRow = unchanged;
        Status status;
        if constexpr (Insert) {
            const auto indices = c.memory.cells(c.args[5], rows);
            const auto mode = static_cast<WriteMode>(c.args[8]);
            if (indices.size() != rows || overlap(indices, failed) || !valid_write_mode(mode)) {
                return Status::invalid_argument;
            }
            status = c.manager.setMany(c.owner, decode(handle), ids, indices, mode, failedRow);
        } else {
            status = c.manager.removeMany(c.owner, decode(handle), ids, failedRow);
        }
        if (failedRow != unchanged) {
            failed[0] = failedRow;
        }
        return status;
    });
}

cell AMX_NATIVE_CALL stats(AMX* amx, const cell* p) {
    return invoke<3>(amx, p, [](const Context& c) {
        if (c.args[3] < 0) {
            return Status::invalid_argument;
        }
        if (static_cast<std::size_t>(c.args[3]) < statsCells) {
            return Status::capacity;
        }
        const auto handle = c.handle();
        auto out = c.output(2, statsCells);
        if (handle.empty() || out.empty() || overlap(handle, out)) {
            return Status::invalid_argument;
        }
        RegistryStats data;
        const auto status = c.manager.stats(c.owner, decode(handle), data);
        if (status != Status::ok) {
            return status;
        }
        const bool groups = data.kind == RegistryKind::groups;
        if (groups) {
            if (static_cast<std::size_t>(c.args[3]) < groupStatsCells) {
                return Status::capacity;
            }
            out = c.output(2, groupStatsCells);
            if (out.empty() || overlap(handle, out)) {
                return Status::invalid_argument;
            }
        }
        if (!representable(data.count) || !representable(data.firstSlots) ||
            !representable(data.secondSlots) || !representable(data.groupCount)) {
            return Status::internal;
        }
        out[0] = groups ? 2 : 1;
        out[1] = static_cast<cell>(data.kind);
        out[2] = static_cast<cell>(data.count);
        out[3] = static_cast<cell>(data.firstSlots);
        out[4] = static_cast<cell>(data.secondSlots);
        write_words(out.subspan(5, 2), data.requestedBytes);
        if (groups) {
            out[7] = static_cast<cell>(data.groupCount);
        }
        return Status::ok;
    });
}

cell AMX_NATIVE_CALL version(AMX* amx, const cell* p) {
    return invoke<1, false>(amx, p, [](const Context& c) {
        const auto out = c.output(1, versionCells);
        if (out.empty()) {
            return Status::invalid_argument;
        }
        out[0] = OMP_INDEX_VERSION_MAJOR;
        out[1] = OMP_INDEX_VERSION_MINOR;
        out[2] = OMP_INDEX_VERSION_PATCH;
        return Status::ok;
    });
}

constexpr AMX_NATIVE_INFO natives[] = {
    {"idx_create", create<false>},
    {"idx_destroy", handle_op<&Manager::destroy>},
    {"idx_clear", handle_op<&Manager::clear>},
    {"idx_reserve", reserve},
    {"idx_shrink", handle_op<&Manager::shrink>},
    {"idx_count", count},
    {"idx_swap", swap},
    {"idx_set", set},
    {"idx_get", get<false>},
    {"idx_get_id", get<true>},
    {"idx_remove", remove<false>},
    {"idx_remove_index", remove<true>},
    {"idx_remove_if", mutate_if<false>},
    {"idx_compare_exchange", mutate_if<true>},
    {"idx_set_many", mutate_many<true>},
    {"idx_get_many", get_many<false>},
    {"idx_get_ids_many", get_many<true>},
    {"idx_remove_many", mutate_many<false>},
    {"idx_get_stats", stats},
    {"idx_get_version", version},
    {"idx_group_create", create<true>},
    {"idx_group_set", group_set},
    {"idx_group_get_key", group_get_key},
    {"idx_group_read", group_read},
    {nullptr, nullptr}
};

} // namespace

Bridge::Bridge(Manager& manager) : manager_(manager) {
    if (active) {
        throw std::logic_error("omp-index: a Pawn bridge is already open");
    }
    active = &manager_;
}

Bridge::~Bridge() {
    close();
}

void Bridge::close() noexcept {
    if (open_) {
        active = nullptr;
        open_ = false;
    }
}

const AMX_NATIVE_INFO* native_table() noexcept {
    return natives;
}

int native_count() noexcept {
    return static_cast<int>(std::size(natives) - 1);
}

} // namespace omp_index::pawn
