// CEP:FILE: include/tether/core/arena.hpp
// CEP:WHAT: Bump allocation arena with fixed up-front capacity for hot-path compiler data.
// CEP:WHY: CEP-0 hot code forbids dynamic allocation after initialization; all node storage is reserved at construction and exhaustion is a hard error (TTH-RULE-001).
// CEP:CLASS: CC
// CEP:STATUS: complete
// CEP:FAILURE: allocation beyond reserved capacity returns null and the caller emits driver_capacity_exceeded; no hidden growth.
// CEP:ASSUMES: single-threaded use per arena instance; total reserved capacity is configured before parsing begins.
// CEP:COST: O(1) bump per allocation; one block reservation at construction; no per-object free.
// CEP:EVIDENCE: unit tests tests/unit/core/arena_test.cpp; bounded-property check tools/verify/verify_arena.py.

#pragma once

#include <cstddef>
#include <cstdint>
#include <new>
#include <span>

namespace tether::core {

class BumpArena {
public:
    BumpArena() noexcept = default;
    ~BumpArena() = default;
    BumpArena(const BumpArena&) = delete;
    BumpArena& operator=(const BumpArena&) = delete;
    BumpArena(BumpArena&&) = delete;
    BumpArena& operator=(BumpArena&&) = delete;

    auto reserve(std::span<std::byte> storage) noexcept -> void {
        base_ = storage.data();
        capacity_ = storage.size();
        used_ = 0;
    }

    [[nodiscard]] auto allocate(std::size_t size, std::size_t alignment) noexcept -> void* {
        if (base_ == nullptr || alignment == 0 || alignment > k_max_alignment) {
            return nullptr;
        }
        const std::uintptr_t current = reinterpret_cast<std::uintptr_t>(base_) + used_;
        const std::uintptr_t aligned = (current + (alignment - 1)) & ~(static_cast<std::uintptr_t>(alignment) - 1);
        const std::size_t padding = static_cast<std::size_t>(aligned - current);
        if (padding > capacity_ - used_ || size > capacity_ - used_ - padding) {
            return nullptr;
        }
        used_ += padding + size;
        return reinterpret_cast<void*>(aligned);
    }

    template <typename T>
    [[nodiscard]] auto make() noexcept -> T* {
        void* raw = allocate(sizeof(T), alignof(T));
        if (raw == nullptr) {
            return nullptr;
        }
        return new (raw) T{};
    }

    template <typename T, typename... Args>
    [[nodiscard]] auto make(Args&&... args) noexcept -> T* {
        void* raw = allocate(sizeof(T), alignof(T));
        if (raw == nullptr) {
            return nullptr;
        }
        return new (raw) T{static_cast<Args&&>(args)...};
    }

    [[nodiscard]] auto used_bytes() const noexcept -> std::size_t { return used_; }
    [[nodiscard]] auto capacity_bytes() const noexcept -> std::size_t { return capacity_; }
    [[nodiscard]] auto exhausted() const noexcept -> bool { return base_ != nullptr && used_ >= capacity_; }

    static constexpr std::size_t k_max_alignment = 64;

private:
    std::byte* base_ = nullptr;
    std::size_t capacity_ = 0;
    std::size_t used_ = 0;
};

}

// CEP:ID: CORE-003
