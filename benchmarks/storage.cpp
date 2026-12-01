#include "core/index.hpp"

#include <ankerl/unordered_dense.h>
#include <robin_hood.h>

#include <algorithm>
#include <array>
#include <bit>
#include <charconv>
#include <chrono>
#include <cstdio>
#include <cstdint>
#include <cstdlib>
#include <exception>
#include <iostream>
#include <limits>
#include <memory_resource>
#include <numeric>
#include <random>
#include <stdexcept>
#include <string_view>
#include <unordered_map>
#include <utility>
#include <vector>

#ifdef __linux__
#include <sys/resource.h>
#endif

namespace {

using Cell = std::int32_t;
using Backend = std::string_view;
using omp_index::Index;
using omp_index::Mode;
using omp_index::Status;
using omp_index::WriteMode;

constexpr std::array<Backend, 4> backends{"flat", "pmr", "robin", "dense"};

std::uint32_t mix(std::uint32_t value) noexcept {
    value = (value ^ (value >> 16)) * UINT32_C(0x7feb352d);
    value = (value ^ (value >> 15)) * UINT32_C(0x846ca68b);
    return value ^ (value >> 16);
}

struct HistoricalHash {
    std::size_t operator()(Cell key) const noexcept { return mix(static_cast<std::uint32_t>(key)); }
};

class TrackingMemory final : public std::pmr::memory_resource {
public:
    std::size_t live = 0;
    std::size_t peak = 0;
    std::size_t allocationsBeforeFailure = std::numeric_limits<std::size_t>::max();

private:
    void* do_allocate(std::size_t bytes, std::size_t alignment) override {
        if (allocationsBeforeFailure == 0) {
            throw std::bad_alloc{};
        }
        --allocationsBeforeFailure;
        auto* block = std::pmr::new_delete_resource()->allocate(bytes, alignment);
        live += bytes;
        peak = std::max(peak, live);
        return block;
    }

    void do_deallocate(void* block, std::size_t bytes, std::size_t alignment) noexcept override {
        live -= bytes;
        std::pmr::new_delete_resource()->deallocate(block, bytes, alignment);
    }

    bool do_is_equal(const std::pmr::memory_resource& other) const noexcept override {
        return this == &other;
    }
};

std::uint64_t peakProcessBytes() {
#ifdef __linux__
    rusage usage{};
    if (getrusage(RUSAGE_SELF, &usage) == 0) {
        return static_cast<std::uint64_t>(usage.ru_maxrss) * 1024;
    }
#endif
    return 0;
}

void require(bool condition) {
    if (!condition) {
        throw std::runtime_error("unexpected operation result");
    }
}

class Flat final {
public:
    explicit Flat(TrackingMemory& memory) : index_(Mode::direct, &memory) {}

    void reserve(std::size_t rows) { require(index_.reserve(rows) == Status::ok); }
    void upsert(Cell key, Cell value) { require(index_.set(key, value, WriteMode::upsert, maxRows) == Status::ok); }
    bool get(Cell key, Cell& value) const { return index_.get(key, value) == Status::ok; }
    bool erase(Cell key) { return index_.remove(key) == Status::ok; }
    static constexpr std::uint32_t maxRows = 2000000;

private:
    Index index_;
};

template<class Map>
class Existing final {
public:
    template<class... Args>
    explicit Existing(Args&&... args) : map_(std::forward<Args>(args)...) {}

    void reserve(std::size_t rows) { map_.reserve(rows); }
    void upsert(Cell key, Cell value) {
        auto existing = map_.find(key);
        if (existing == map_.end()) {
            map_.emplace(key, value);
        } else {
            existing->second = value;
        }
    }
    bool get(Cell key, Cell& value) const {
        const auto existing = map_.find(key);
        if (existing == map_.end()) {
            return false;
        }
        value = existing->second;
        return true;
    }
    bool erase(Cell key) { return map_.erase(key) != 0; }

private:
    Map map_;
};

struct Scenario {
    std::uint32_t rows = 10000;
    std::uint32_t seed = 2026;
    bool sparse = true;
    bool reserve = true;

    Cell key(std::uint32_t ordinal) const {
        return std::bit_cast<Cell>(sparse ? mix(ordinal) : ordinal);
    }
};

template<class Store>
void run(Backend backend, Store& store, const TrackingMemory* memory, const Scenario& config,
         const std::vector<std::uint32_t>& order) {
    using Clock = std::chrono::steady_clock;
    const auto measure = [&](std::string_view phase, std::uint32_t operations, auto&& work) {
        const auto blockRows = std::min(operations, config.rows < 10000 ? 16U : 256U);
        std::vector<double> samples;
        samples.reserve((operations + blockRows - 1) / blockRows);
        std::uint64_t checksum = 0;
        const auto start = Clock::now();
        for (std::uint32_t offset = 0; offset < operations; offset += blockRows) {
            const auto count = std::min(blockRows, operations - offset);
            const auto blockStart = Clock::now();
            checksum += work(offset, offset + count);
            const auto duration = std::chrono::duration_cast<std::chrono::nanoseconds>(Clock::now() - blockStart);
            samples.push_back(static_cast<double>(duration.count()) / count);
        }
        const auto elapsed = std::chrono::duration_cast<std::chrono::nanoseconds>(Clock::now() - start).count();
        std::sort(samples.begin(), samples.end());
        const auto percentile = [&](std::size_t quantile) {
            const auto rank = (samples.size() * quantile + 99) / 100;
            return samples[rank - 1];
        };
        std::cout << backend << ',' << config.rows << ',' << config.seed << ','
                  << (config.sparse ? "sparse" : "dense") << ',' << (config.reserve ? "reserve" : "grow")
                  << ',' << phase << ',' << operations << ',' << elapsed << ',' << checksum
                  << ',' << samples.size() << ',' << blockRows << ',' << percentile(50) << ','
                  << percentile(95) << ',' << percentile(99) << ',';
        if (memory != nullptr) {
            std::cout << memory->live << ',' << memory->peak << ',';
        } else {
            std::cout << "NA,NA,";
        }
        if (const auto rss = peakProcessBytes(); rss != 0) {
            std::cout << rss << '\n';
        } else {
            std::cout << "NA\n";
        }
        return checksum;
    };
    if (config.reserve) {
        measure("reserve", 1, [&](std::uint32_t, std::uint32_t) {
            store.reserve(config.rows);
            return std::uint64_t{0};
        });
    }
    measure("insert", config.rows, [&](std::uint32_t begin, std::uint32_t end) {
        for (auto position = begin; position < end; ++position) {
            const auto ordinal = order[position];
            store.upsert(config.key(ordinal), static_cast<Cell>(ordinal));
        }
        return static_cast<std::uint64_t>(end - begin);
    });
    const auto hits = measure("hit", config.rows, [&](std::uint32_t begin, std::uint32_t end) {
        std::uint64_t sum = 0;
        for (auto position = begin; position < end; ++position) {
            const auto ordinal = order[config.rows - 1 - position];
            Cell value;
            require(store.get(config.key(ordinal), value));
            sum += static_cast<std::uint64_t>(value);
        }
        return sum;
    });
    require(hits == static_cast<std::uint64_t>(config.rows) * (config.rows - 1U) / 2U);
    const auto misses = measure("miss", config.rows, [&](std::uint32_t begin, std::uint32_t end) {
        std::uint64_t countMisses = 0;
        for (auto position = begin; position < end; ++position) {
            const auto ordinal = order[position];
            Cell value;
            countMisses += !store.get(config.key(config.rows + ordinal), value);
        }
        return countMisses;
    });
    require(misses == config.rows);
    measure("update", config.rows, [&](std::uint32_t begin, std::uint32_t end) {
        for (auto position = begin; position < end; ++position) {
            const auto ordinal = order[position];
            store.upsert(config.key(ordinal), static_cast<Cell>(ordinal + 1));
        }
        return static_cast<std::uint64_t>(end - begin);
    });
    measure("erase", config.rows, [&](std::uint32_t begin, std::uint32_t end) {
        for (auto position = begin; position < end; ++position) {
            const auto ordinal = order[config.rows - 1 - position];
            require(store.erase(config.key(ordinal)));
        }
        return static_cast<std::uint64_t>(end - begin);
    });
}

using PmrMap = std::pmr::unordered_map<Cell, Cell, HistoricalHash>;
using DenseMap = ankerl::unordered_dense::pmr::map<Cell, Cell>;
using RobinMap = robin_hood::unordered_flat_map<Cell, Cell>;

void compare(Backend backend, const Scenario& config) {
    TrackingMemory memory;
    std::vector<std::uint32_t> order(config.rows);
    std::iota(order.begin(), order.end(), 0U);
    std::mt19937 random(config.seed);
    std::shuffle(order.begin(), order.end(), random);
    if (backend == "flat") {
        Flat store(memory);
        run(backend, store, &memory, config, order);
    } else if (backend == "pmr") {
        Existing<PmrMap> store(&memory);
        run(backend, store, &memory, config, order);
    } else if (backend == "dense") {
        Existing<DenseMap> store(&memory);
        run(backend, store, &memory, config, order);
    } else {
        Existing<RobinMap> store;
        run(backend, store, nullptr, config, order);
    }
    require(memory.live == 0);
}

template<class Map>
void allocationSweep(Backend backend) {
    std::size_t rejected = 0;
    std::size_t completed = 0;
    for (Cell existing = 0; existing < 512; ++existing) {
        for (const bool reserve : {false, true}) {
            for (std::size_t allowed = 0; allowed < 4; ++allowed) {
                TrackingMemory memory;
                {
                    Existing<Map> store(&memory);
                    for (Cell id = 0; id < existing; ++id) {
                        store.upsert(id, id);
                    }
                    memory.allocationsBeforeFailure = allowed;
                    bool failed = false;
                    try {
                        if (reserve) {
                            store.reserve(static_cast<std::size_t>(existing) * 3 + 20);
                        } else {
                            store.upsert(existing, existing);
                        }
                    } catch (const std::bad_alloc&) {
                        failed = true;
                    }
                    rejected += failed;
                    completed += !failed;
                    for (Cell id = 0; id < existing; ++id) {
                        Cell value;
                        require(store.get(id, value) && value == id);
                    }
                    Cell value = -91;
                    if (reserve || failed) {
                        require(!store.get(existing, value) && value == -91);
                    } else {
                        require(store.get(existing, value) && value == existing);
                    }
                }
                require(memory.live == 0);
            }
        }
    }
    require(rejected != 0 && completed != 0);
    std::cout << backend << " allocation sweep passed: " << rejected << " rejected, "
              << completed << " completed without logical state loss\n";
}

std::uint32_t number(std::string_view value) {
    std::uint32_t result = 0;
    const auto last = value.data() + value.size();
    const auto parsed = std::from_chars(value.data(), last, result);
    if (parsed.ec != std::errc{} || parsed.ptr != last) {
        throw std::invalid_argument("invalid unsigned integer");
    }
    return result;
}

void denseConstructorProbe(std::uint32_t allowed) {
    std::set_terminate([] {
        std::fputs("dense constructor terminated during allocation injection\n", stderr);
        std::fflush(stderr);
        std::_Exit(86);
    });
    TrackingMemory memory;
    memory.allocationsBeforeFailure = allowed;
    try {
        const Existing<DenseMap> empty(&memory);
        Cell value = 0;
        require(!empty.get(0, value));
        std::cout << "dense empty construction succeeded\n";
    } catch (const std::bad_alloc&) {
        std::cout << "dense allocation failure reached the caller\n";
    }
    require(memory.live == 0);
}

}

int main(int argc, char** argv) {
    try {
        if (argc == 3 && std::string_view(argv[1]) == "--probe-dense-ctor") {
            denseConstructorProbe(number(argv[2]));
            return EXIT_SUCCESS;
        }
        if (argc == 3 && std::string_view(argv[1]) == "--faults") {
            const Backend backend = argv[2];
            if (backend == "pmr") {
                allocationSweep<PmrMap>(backend);
            } else if (backend == "dense") {
                allocationSweep<DenseMap>(backend);
            } else {
                throw std::invalid_argument("candidate allocator sweeps accept pmr or dense");
            }
            return EXIT_SUCCESS;
        }
        Scenario config;
        if (argc != 1 && argc != 6) {
            throw std::invalid_argument(
                "usage: omp_index_storage_bench [flat|pmr|robin|dense rows seed dense|sparse reserve|grow]");
        }
        std::cout << "backend,rows,seed,key_distribution,capacity_policy,phase,operations,total_ns,"
                     "checksum,block_count,block_rows,p50_block_ns_per_op,p95_block_ns_per_op,"
                     "p99_block_ns_per_op,requested_live,requested_peak,process_peak_rss\n";
        if (argc == 1) {
            for (const auto backend : backends) {
                compare(backend, config);
            }
        } else {
            const Backend backend = argv[1];
            config.rows = number(argv[2]);
            config.seed = number(argv[3]);
            const std::string_view keys = argv[4];
            const std::string_view policy = argv[5];
            if (std::ranges::find(backends, backend) == backends.end() || config.rows == 0 ||
                config.rows > Flat::maxRows || (keys != "dense" && keys != "sparse") ||
                (policy != "reserve" && policy != "grow")) {
                throw std::invalid_argument("invalid benchmark scenario");
            }
            config.sparse = keys == "sparse";
            config.reserve = policy == "reserve";
            compare(backend, config);
        }
        return EXIT_SUCCESS;
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return EXIT_FAILURE;
    }
}
