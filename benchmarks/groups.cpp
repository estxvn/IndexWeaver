#include "core/groups.hpp"

#include <algorithm>
#include <array>
#include <bit>
#include <charconv>
#include <chrono>
#include <cstdint>
#include <iostream>
#include <memory_resource>
#include <random>
#include <span>
#include <stdexcept>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace {

using omp_index::GroupIndex;
using omp_index::Status;
using omp_index::WriteMode;
using Cell = std::int32_t;
using Clock = std::chrono::steady_clock;
constexpr std::size_t pageSize = 64;

class MemoryCounter final : public std::pmr::memory_resource {
public:
    std::size_t live = 0;
    std::size_t peak = 0;
    std::size_t allocations = 0;

private:
    void* do_allocate(std::size_t count, std::size_t alignment) override {
        auto* block = std::pmr::new_delete_resource()->allocate(count, alignment);
        live += count;
        peak = std::max(peak, live);
        ++allocations;
        return block;
    }

    void do_deallocate(void* block, std::size_t count, std::size_t alignment) override {
        std::pmr::new_delete_resource()->deallocate(block, count, alignment);
        live -= count;
    }

    bool do_is_equal(const std::pmr::memory_resource& other) const noexcept override {
        return this == &other;
    }
};

// The controls share the table type and member-position update path. Their
// bucket policies differ in how they store the first two members.
class HeapBucket {
public:
    explicit HeapBucket(std::pmr::memory_resource* resource) : heap_(resource) {}
    std::span<const Cell> rows() const noexcept { return heap_; }
    void append(Cell id) { heap_.push_back(id); }
    Cell removeAt(std::size_t position) noexcept {
        const auto moved = heap_.back();
        heap_[position] = moved;
        heap_.pop_back();
        return moved;
    }

private:
    std::pmr::vector<Cell> heap_;
};

class InlineBucket {
public:
    explicit InlineBucket(std::pmr::memory_resource* resource) : heap_(resource) {}

    std::span<const Cell> rows() const noexcept {
        return size_ == 0 ? heap_.rows() : std::span{small_}.first(size_);
    }

    void append(Cell id) {
        if (!heap_.rows().empty()) {
            heap_.append(id);
        } else if (size_ < small_.size()) {
            small_[size_++] = id;
        } else {
            promote(id);
        }
    }

    Cell removeAt(std::size_t position) noexcept {
        if (size_ == 0) {
            return heap_.removeAt(position);
        }
        const auto moved = small_[--size_];
        small_[position] = moved;
        return moved;
    }

private:
    void promote(Cell id) {
        try {
            for (const auto member : small_) {
                heap_.append(member);
            }
            heap_.append(id);
        } catch (...) {
            while (!heap_.rows().empty()) {
                heap_.removeAt(heap_.rows().size() - 1);
            }
            throw;
        }
        size_ = 0;
    }

    HeapBucket heap_;
    std::array<Cell, 2> small_{};
    std::uint8_t size_ = 0;
};

template<class Bucket>
class NodeGroups {
public:
    explicit NodeGroups(std::pmr::memory_resource* resource, std::uint32_t)
        : members_(resource), groups_(resource), resource_(resource) {}

    std::size_t count() const noexcept { return members_.size(); }

    Status set(Cell member, Cell key, WriteMode mode, std::size_t limit) {
        const auto previous = members_.find(member);
        const auto exists = previous != members_.end();
        if (exists && mode == WriteMode::insert_only) {
            return Status::duplicate_id;
        }
        if (!exists && mode == WriteMode::update_only) {
            return Status::not_found;
        }
        if (exists && previous->second.key == key) {
            return Status::ok;
        }
        if (!exists && count() == limit) {
            return Status::capacity;
        }
        auto [group, created] = groups_.try_emplace(key, resource_);
        const auto destination = group->second.rows().size();
        try {
            group->second.append(member);
            if (!exists) {
                members_.emplace(member, Position{key, destination});
            }
        } catch (...) {
            if (group->second.rows().size() > destination) {
                group->second.removeAt(destination);
            }
            if (created) {
                groups_.erase(group);
            }
            throw;
        }
        if (exists) {
            erasePosition(previous->second);
            previous->second = {key, destination};
        }
        return Status::ok;
    }

    Status getKey(Cell member, Cell& key) const noexcept {
        const auto row = members_.find(member);
        if (row == members_.end()) {
            return Status::not_found;
        }
        key = row->second.key;
        return Status::ok;
    }

    Status read(Cell key, std::size_t offset, std::span<Cell> output,
        std::size_t& written, std::size_t& total) const noexcept {
        const auto group = groups_.find(key);
        total = group == groups_.end() ? 0 : group->second.rows().size();
        written = 0;
        if (offset < total) {
            written = std::min(total - offset, output.size());
            std::ranges::copy(group->second.rows().subspan(offset, written), output.begin());
        }
        return Status::ok;
    }

    Status remove(Cell member) noexcept {
        const auto row = members_.find(member);
        if (row == members_.end()) {
            return Status::not_found;
        }
        erasePosition(row->second);
        members_.erase(row);
        return Status::ok;
    }

private:
    struct Position { Cell key; std::size_t offset; };

    void erasePosition(Position position) noexcept {
        const auto group = groups_.find(position.key);
        const auto moved = group->second.removeAt(position.offset);
        const auto remaining = group->second.rows().size();
        if (remaining == 0) {
            groups_.erase(group);
        } else if (position.offset < remaining) {
            members_.find(moved)->second.offset = position.offset;
        }
    }

    std::pmr::unordered_map<Cell, Position> members_;
    std::pmr::unordered_map<Cell, Bucket> groups_;
    std::pmr::memory_resource* resource_;
};

struct Row { Cell member; Cell key; };

std::uint32_t parseNumber(std::string_view text) {
    std::uint32_t value = 0;
    const auto result = std::from_chars(text.data(), text.data() + text.size(), value);
    if (result.ec != std::errc{} || result.ptr != text.data() + text.size()) {
        throw std::invalid_argument("Invalid numeric argument");
    }
    return value;
}

std::uint32_t groupNumber(std::string_view shape, std::uint32_t i) {
    if (shape == "singleton") {
        return i;
    }
    if (shape == "pairs") {
        return i / 2;
    }
    if (shape == "hot") {
        return 0;
    }
    if (shape == "skewed") {
        return i % 8 == 0 ? i / 8 + 1 : 0;
    }
    throw std::invalid_argument("Unknown group shape");
}

void require(bool valid) {
    if (!valid) {
        throw std::runtime_error("Group benchmark contract failed");
    }
}

Cell memberAt(std::uint32_t position, std::uint32_t seed) noexcept {
    return std::bit_cast<Cell>(position * 2654435761U + seed);
}

Cell destinationKey(Cell initial) noexcept {
    return std::bit_cast<Cell>(std::bit_cast<std::uint32_t>(initial) ^ 0x40000000U);
}

template<class Groups>
void validate(const Groups& groups, std::span<const Row> rows, bool moved) {
    require(groups.count() == rows.size());
    std::unordered_map<Cell, std::vector<Cell>> expected;
    for (const auto& row : rows) {
        const auto key = moved ? destinationKey(row.key) : row.key;
        Cell indexed{};
        require(groups.getKey(row.member, indexed) == Status::ok && indexed == key);
        expected[key].push_back(row.member);
    }
    std::array<Cell, pageSize> buffer{};
    std::vector<Cell> members;
    for (auto& [key, ids] : expected) {
        members.clear();
        for (std::size_t offset = 0; offset < ids.size();) {
            std::size_t written{}, total{};
            require(groups.read(key, offset, buffer, written, total) == Status::ok);
            require(total == ids.size() && written == std::min(ids.size() - offset, buffer.size()));
            const auto page = std::span{buffer}.first(written);
            members.insert(members.end(), page.begin(), page.end());
            offset += written;
        }
        std::ranges::sort(members);
        std::ranges::sort(ids);
        require(members == ids);
    }
}

template<class Groups>
void measure(std::string_view implementation, std::string_view shape, std::uint32_t seed, std::span<const Row> rows) {
    MemoryCounter memory;
    {
        Groups groups{&memory, seed};
        std::array<Cell, pageSize> page{};
        const auto phase = [&](std::string_view name, auto operation) {
            memory.peak = memory.live;
            const auto previousAllocations = memory.allocations;
            std::uint64_t checksum = 0;
            std::size_t outputRows = 0;
            const auto started = Clock::now();
            for (const auto& row : rows) {
                operation(row, checksum, outputRows);
            }
            const auto elapsed = std::chrono::duration_cast<std::chrono::nanoseconds>(Clock::now() - started).count();
            std::cout << implementation << ',' << shape << ',' << rows.size() << ',' << seed << ',' << name
                      << ',' << elapsed << ',' << checksum << ',' << outputRows << ',' << memory.live
                      << ',' << memory.peak << ',' << memory.allocations - previousAllocations << '\n';
        };

        phase("insert", [&](auto row, auto&, auto&) {
            require(groups.set(row.member, row.key, WriteMode::insert_only, rows.size()) == Status::ok);
        });
        validate(groups, rows, false);
        phase("find_member", [&](auto row, auto& checksum, auto&) {
            Cell key{};
            require(groups.getKey(row.member, key) == Status::ok && key == row.key);
            checksum += std::bit_cast<std::uint32_t>(key);
        });
        phase("read_page", [&](auto row, auto& checksum, auto& outputRows) {
            std::size_t written{}, total{};
            require(groups.read(row.key, std::bit_cast<std::uint32_t>(row.member) % 3U, page, written, total)
                == Status::ok);
            checksum += total;
            for (const auto id : std::span{page}.first(written)) {
                checksum += std::bit_cast<std::uint32_t>(id);
            }
            outputRows += written;
        });
        phase("move", [&](auto row, auto&, auto&) {
            require(groups.set(row.member, destinationKey(row.key), WriteMode::update_only, rows.size()) == Status::ok);
        });
        validate(groups, rows, true);
        phase("erase", [&](auto row, auto&, auto&) {
            require(groups.remove(row.member) == Status::ok);
        });
        require(groups.count() == 0);
    }
    require(memory.live == 0);
}

void measureShrink(std::uint32_t rows, std::uint32_t survivors, std::uint32_t seed) {
    if (survivors == 0 || survivors >= rows || rows > 1048576) {
        throw std::invalid_argument("The shrink workload requires 0 < SURVIVORS < ROWS <= 1048576");
    }
    MemoryCounter memory;
    GroupIndex groups{&memory, seed};
    constexpr Cell key = -239;
    for (std::uint32_t i = 0; i < rows; ++i) {
        require(groups.set(memberAt(i, seed), key, WriteMode::insert_only, rows) == Status::ok);
    }
    const auto loaded = memory.live;
    for (std::uint32_t i = 0; i < rows - survivors; ++i) {
        require(groups.remove(memberAt(i, seed)) == Status::ok);
    }
    const auto retained = memory.live;
    memory.peak = retained;
    const auto begin = Clock::now();
    require(groups.shrink() == Status::ok);
    const auto elapsed = std::chrono::duration_cast<std::chrono::nanoseconds>(Clock::now() - begin).count();
    std::vector<Row> expected;
    for (auto i = rows - survivors; i < rows; ++i) {
        expected.push_back({memberAt(i, seed), key});
    }
    validate(groups, expected, false);
    require(memory.live == groups.stats().requestedBytes);
    std::cout << "rows,survivors,seed,loaded_bytes,retained_bytes,compacted_bytes,shrink_peak_bytes,shrink_ns\n"
              << rows << ',' << survivors << ',' << seed << ',' << loaded << ',' << retained << ','
              << memory.live << ',' << memory.peak << ',' << elapsed << '\n';
}

}

int main(int argc, char** argv) {
    try {
        if (argc != 5) {
            throw std::invalid_argument("Usage: omp_index_groups_bench flat|heap|inline singleton|pairs|hot|skewed ROWS SEED"
                " or omp_index_groups_bench --shrink ROWS SURVIVORS SEED");
        }
        if (std::string_view{argv[1]} == "--shrink") {
            measureShrink(parseNumber(argv[2]), parseNumber(argv[3]), parseNumber(argv[4]));
            return 0;
        }
        const std::string_view implementation{argv[1]}, shape{argv[2]};
        const auto count = parseNumber(argv[3]), seed = parseNumber(argv[4]);
        if (count == 0 || count > 1048576) {
            throw std::invalid_argument("Choose 1..1048576 rows");
        }
        std::vector<Row> rows;
        rows.reserve(count);
        for (std::uint32_t i = 0; i < count; ++i) {
            const auto member = memberAt(i, seed);
            const auto key = std::bit_cast<Cell>(groupNumber(shape, i) * 38921U + 0x80000000U);
            rows.push_back({member, key});
        }
        std::mt19937 rng{seed};
        std::shuffle(rows.begin(), rows.end(), rng);
        std::cout << "implementation,shape,rows,seed,phase,elapsed_ns,checksum,page_output_rows,"
                     "requested_live_bytes,requested_peak_bytes,allocation_calls\n";
        if (implementation == "flat") {
            measure<GroupIndex>(implementation, shape, seed, rows);
        } else if (implementation == "heap") {
            measure<NodeGroups<HeapBucket>>(implementation, shape, seed, rows);
        } else if (implementation == "inline") {
            measure<NodeGroups<InlineBucket>>(implementation, shape, seed, rows);
        } else {
            throw std::invalid_argument("Unknown group implementation");
        }
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
