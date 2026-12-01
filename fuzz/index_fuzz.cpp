#include "core/index.hpp"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <map>
#include <memory_resource>
#include <ranges>

using omp_index::Index;
using omp_index::Mode;
using omp_index::Status;
using omp_index::WriteMode;

namespace {
constexpr std::size_t capacity = 8;
constexpr std::int32_t missing = -101;
using Mapping = std::map<std::int32_t, std::int32_t>;

void require(bool condition) {
    if (!condition)
        std::abort();
}

Status set(Mapping& model, bool bidirectional, std::int32_t id, std::int32_t index, WriteMode mode) {
    const auto found = model.find(id);
    if (mode == WriteMode::insert_only && found != model.end())
        return Status::duplicate_id;
    if (mode == WriteMode::update_only && found == model.end())
        return Status::not_found;
    if (bidirectional && std::ranges::any_of(model, [&](const auto& pair) {
        return pair.first != id && pair.second == index;
    }))
        return Status::occupied_index;
    if (found == model.end() && model.size() == capacity)
        return Status::capacity;
    model[id] = index;
    return Status::ok;
}

void compare_all(const Index& engine, const Mapping& model, bool bidirectional) {
    require(engine.count() == model.size());
    for (std::int32_t i = -8; i < 8; ++i) {
        std::int32_t output = missing;
        const auto found = model.find(i);
        require(engine.get(i, output) == (found == model.end() ? Status::not_found : Status::ok));
        require(output == (found == model.end() ? missing : found->second));
    }
    for (std::int32_t i = 0; i < 8; ++i) {
        std::int32_t output = missing;
        const auto found = std::ranges::find_if(model, [i](const auto& pair) { return pair.second == i; });
        const auto status = !bidirectional ? Status::mode : found == model.end() ? Status::not_found : Status::ok;
        require(engine.getId(i, output) == status);
        require(output == (status == Status::ok ? found->first : missing));
    }
}
}

extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t* input, std::size_t size) {
    if (size == 0)
        return 0;
    const auto bidirectional = (input[0] & 1U) != 0;
    Index engine(bidirectional ? Mode::bidirectional : Mode::direct,
                 std::pmr::new_delete_resource(), input[0]);
    Mapping model;
    for (std::size_t i = 1; i + 3 < size; i += 4) {
        const auto id = static_cast<std::int32_t>(input[i + 1] % 16) - 8;
        const auto index = static_cast<std::int32_t>(input[i + 2] % 8);
        const auto replacement = static_cast<std::int32_t>(input[i + 3] % 8);
        switch (input[i] % 10) {
        case 0:
        case 1:
        case 2: {
            const auto mode = static_cast<WriteMode>(input[i] % 10);
            const auto expected = set(model, bidirectional, id, index, mode);
            require(engine.set(id, index, mode, capacity) == expected);
            break;
        }
        case 3:
            require(engine.remove(id) == (model.erase(id) ? Status::ok : Status::not_found));
            break;
        case 4: {
            const auto found = model.find(id);
            auto expected = Status::not_found;
            if (found != model.end()) {
                expected = found->second == index ? Status::ok : Status::conflict;
                if (expected == Status::ok)
                    model.erase(found);
            }
            require(engine.removeIf(id, index) == expected);
            break;
        }
        case 5: {
            const auto found = model.find(id);
            auto expected = Status::not_found;
            if (found != model.end())
                expected = found->second == index ?
                    set(model, bidirectional, id, replacement, WriteMode::update_only) : Status::conflict;
            require(engine.compareExchange(id, index, replacement) == expected);
            break;
        }
        case 6: {
            const auto found = std::ranges::find_if(model, [index](const auto& pair) {
                return pair.second == index;
            });
            const auto expected = !bidirectional ? Status::mode : found == model.end() ? Status::not_found : Status::ok;
            if (expected == Status::ok)
                model.erase(found);
            require(engine.removeIndex(index) == expected);
            break;
        }
        case 7: {
            // Exercise atomic publication of two existing records, including swaps in a bijection.
            const auto second = id == 7 ? -8 : id + 1;
            const auto first_found = model.find(id);
            const auto second_found = model.find(second);
            if (first_found != model.end() && second_found != model.end()) {
                const std::array ids{id, second};
                const std::array indexes{second_found->second, first_found->second};
                std::int32_t failure = missing;
                require(engine.setMany(ids, indexes, WriteMode::update_only, failure, capacity) == Status::ok);
                require(failure == -1);
                first_found->second = indexes[0];
                second_found->second = indexes[1];
            }
            break;
        }
        case 8:
            require(engine.reserve(static_cast<std::size_t>(replacement) * 4) == Status::ok);
            require(engine.shrink() == Status::ok);
            break;
        case 9:
            require(engine.clear() == Status::ok);
            model.clear();
            break;
        }
        compare_all(engine, model, bidirectional);
    }
    return 0;
}
