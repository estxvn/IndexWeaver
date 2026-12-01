#pragma once

#include "core/index.hpp"

#include <limits>
#include <stdexcept>

// Adapts the new engine to the exact trace in the frozen historical benchmark.
class CurrentIndex {
public:
    explicit CurrentIndex(bool reverse)
        : index_(reverse ? omp_index::Mode::bidirectional : omp_index::Mode::direct,
              std::pmr::new_delete_resource()) {}

    void reserve(int rows) { require(index_.reserve(static_cast<std::size_t>(rows))); }
    void set(int id, int value) {
        require(index_.set(id, value, omp_index::WriteMode::upsert,
            static_cast<std::size_t>(std::numeric_limits<int>::max())));
    }
    int get(int id) {
        std::int32_t value = -1;
        const auto status = index_.get(id, value);
        if (status != omp_index::Status::not_found) {
            require(status);
        }
        return value;
    }
    int getID(int index) {
        std::int32_t value = -1;
        const auto status = index_.getId(index, value);
        if (status != omp_index::Status::not_found) {
            require(status);
        }
        return value;
    }
    void remove(int id) { require(index_.remove(id)); }
    std::size_t bytes() const { return index_.stats().requestedBytes; }

private:
    static void require(omp_index::Status status) {
        if (status != omp_index::Status::ok) {
            throw std::runtime_error("Unexpected omp-index benchmark status");
        }
    }

    omp_index::Index index_;
};
