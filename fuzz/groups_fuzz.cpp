#include "core/groups.hpp"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <limits>
#include <memory_resource>
#include <optional>

namespace {

using std::int32_t;
using omp_index::GroupIndex;
using omp_index::Status;
using omp_index::WriteMode;

constexpr int32_t low = std::numeric_limits<int32_t>::min();
constexpr int32_t high = std::numeric_limits<int32_t>::max();
constexpr std::size_t domain = 16;
constexpr std::size_t limit = 12;
constexpr int32_t marker = -999;
constexpr std::array<int32_t, 7> keys = {low, high, -17, -1, 0, 1, 18};
using Model = std::array<std::optional<int32_t>, domain>;

void require(bool result) {
    if (!result) {
        std::abort();
    }
}

int32_t memberOf(std::size_t slot) {
    if (slot == 0) {
        return low;
    }
    if (slot + 1 == domain) {
        return high;
    }
    return static_cast<int32_t>(slot) - 7;
}

std::size_t count(const Model& model) {
    return static_cast<std::size_t>(std::ranges::count_if(model,
        [](const auto& value) { return value.has_value(); }));
}

void verify(const GroupIndex& index, const Model& model) {
    require(index.count() == count(model));
    for (std::size_t slot = 0; slot < domain; ++slot) {
        int32_t key = marker;
        const auto status = index.getKey(memberOf(slot), key);
        if (model[slot].has_value()) {
            require(status == Status::ok && key == model[slot].value());
        } else {
            require(status == Status::not_found && key == marker);
        }
    }
}

void verifyPages(const GroupIndex& index, const Model& model, int32_t key, std::size_t size) {
    std::array<int32_t, domain> expected{};
    std::array<int32_t, domain> visited{};
    std::size_t entries = 0;
    for (std::size_t slot = 0; slot < domain; ++slot) {
        if (model[slot].has_value() && model[slot].value() == key) {
            expected[entries++] = memberOf(slot);
        }
    }
    std::size_t total = 0;
    std::size_t written = 999;
    require(index.read(key, std::numeric_limits<std::size_t>::max(), {}, written, total) == Status::ok);
    require(written == 0 && total == entries);
    std::size_t offset = 0;
    while (offset < entries) {
        std::array<int32_t, domain> page;
        page.fill(marker);
        require(index.read(key, offset, std::span(page).first(size), written, total) == Status::ok);
        require(total == entries && written == std::min(size, entries - offset));
        require(std::ranges::all_of(std::span(page).subspan(written),
            [](auto member) { return member == marker; }));
        std::copy_n(page.begin(), written, visited.begin() + static_cast<std::ptrdiff_t>(offset));
        offset += written;
    }
    std::ranges::sort(std::span(visited).first(entries));
    require(std::ranges::equal(std::span(visited).first(entries), std::span(expected).first(entries)));
}

}

extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t* data, std::size_t size) {
    std::array<omp_index::GroupIndex, 2> indexes = {
        GroupIndex(std::pmr::new_delete_resource(), 51), GroupIndex(std::pmr::new_delete_resource(), 87)
    };
    std::array<Model, 2> models{};
    for (std::size_t byte = 0; size - byte >= 3; byte += 3) {
        const auto owner = static_cast<std::size_t>(data[byte] % 2);
        auto& index = indexes[owner];
        auto& model = models[owner];
        const auto slot = data[byte + 1] % domain;
        const auto member = memberOf(slot);
        const auto key = keys[data[byte + 2] % keys.size()];
        const auto operation = (data[byte] >> 1) % 11;
        switch (operation) {
            case 0:
            case 1:
            case 2:
            case 3:
            case 4: {
                const auto mode = static_cast<WriteMode>(operation % 3);
                auto expected = Status::ok;
                if (mode == WriteMode::insert_only && model[slot].has_value()) {
                    expected = Status::duplicate_id;
                } else if (mode == WriteMode::update_only && !model[slot].has_value()) {
                    expected = Status::not_found;
                } else if (!model[slot].has_value() && count(model) == limit) {
                    expected = Status::capacity;
                }
                require(index.set(member, key, mode, limit) == expected);
                if (expected == Status::ok) {
                    model[slot] = key;
                }
                break;
            }
            case 5:
            case 6: {
                const auto expected = model[slot].has_value() ? Status::ok : Status::not_found;
                require(index.remove(member) == expected);
                model[slot].reset();
                break;
            }
            case 7:
                require(index.shrink() == Status::ok);
                break;
            case 8:
                require(indexes[0].swap(indexes[1]) == Status::ok);
                models[0].swap(models[1]);
                break;
            case 9:
                require(index.clear() == Status::ok);
                model = {};
                break;
            case 10:
                verifyPages(index, model, key, (data[byte + 2] % domain) + 1);
                break;
        }
        verify(index, model);
        verifyPages(index, model, key, 4);
    }
    verify(indexes[0], models[0]);
    verify(indexes[1], models[1]);
    return 0;
}
