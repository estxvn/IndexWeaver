#pragma once

#include "core/registry.hpp"

#include <amx/amx.h>

namespace omp_index::pawn {

// open.mp executes component dispatch and lifetime events on the server thread.
class Bridge final {
public:
    explicit Bridge(Manager& manager);
    ~Bridge();
    Bridge(const Bridge&) = delete;
    Bridge& operator=(const Bridge&) = delete;

    void close() noexcept;

private:
    Manager& manager_;
    bool open_ = true;
};

[[nodiscard]] const AMX_NATIVE_INFO* native_table() noexcept;
[[nodiscard]] int native_count() noexcept;

} // namespace omp_index::pawn
