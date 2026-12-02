#pragma once

#include "core/types.hpp"
#include "test.hpp"

#include <cstddef>
#include <limits>
#include <memory_resource>
#include <new>

namespace omp_index::test {

class FaultMemory final : public std::pmr::memory_resource {
public:
    std::size_t remaining = std::numeric_limits<std::size_t>::max();
    std::size_t outstanding = 0;
    std::size_t attempts = 0;
    bool capacityFailure = false;

private:
    void* do_allocate(std::size_t bytes, std::size_t alignment) override {
        ++attempts;
        if (remaining == 0) {
            if (capacityFailure) {
                throw CapacityError{};
            }
            throw std::bad_alloc{};
        }
        --remaining;
        auto* memory = std::pmr::new_delete_resource()->allocate(bytes, alignment);
        outstanding += bytes;
        return memory;
    }

    void do_deallocate(void* memory, std::size_t bytes, std::size_t alignment) noexcept override {
        check(bytes <= outstanding, "bytes <= outstanding");
        outstanding -= bytes;
        std::pmr::new_delete_resource()->deallocate(memory, bytes, alignment);
    }

    bool do_is_equal(const std::pmr::memory_resource& other) const noexcept override {
        return this == &other;
    }
};

}
