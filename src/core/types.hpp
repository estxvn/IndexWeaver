#pragma once

#include <cstdint>
#include <exception>
#include <new>

namespace omp_index {

enum class Status : std::int32_t {
    ok = 0,
    invalid_argument = -1,
    invalid_handle = -2,
    wrong_owner = -3,
    not_found = -4,
    duplicate_id = -5,
    occupied_index = -6,
    mode = -7,
    conflict = -8,
    allocation = -9,
    capacity = -10,
    internal = -11,
};

enum class Mode : std::int32_t { direct = 0, bidirectional = 1 };
enum class WriteMode : std::int32_t { upsert = 0, insert_only = 1, update_only = 2 };

struct CapacityError final : std::exception {
    const char* what() const noexcept override { return "omp-index capacity exceeded"; }
};

namespace detail {

inline Status allocationStatus() noexcept {
    try {
        throw;
    } catch (const CapacityError&) {
        return Status::capacity;
    } catch (const std::bad_alloc&) {
        return Status::allocation;
    } catch (...) {
        return Status::internal;
    }
}

inline bool validWriteMode(WriteMode mode) noexcept {
    return mode == WriteMode::upsert || mode == WriteMode::insert_only || mode == WriteMode::update_only;
}

inline Status validateWrite(bool exists, WriteMode mode) noexcept {
    if (exists && mode == WriteMode::insert_only) {
        return Status::duplicate_id;
    }
    if (!exists && mode == WriteMode::update_only) {
        return Status::not_found;
    }
    return Status::ok;
}

}
}
