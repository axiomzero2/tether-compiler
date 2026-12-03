// CEP:FILE: include/tether/sema/types.hpp
// CEP:WHAT: Canonical type representations for the Tether type system (TTH-003).
// CEP:WHY: Type identity must be nominal, variance fixed invariant, and every conversion explicit; analysis never invents missing types.
// CEP:CLASS: CC
// CEP:STATUS: complete
// CEP:FAILURE: none; value types only.
// CEP:ASSUMES: type objects live in a BumpArena owned by the type checker.
// CEP:COST: one arena allocation per canonical type; identity by pointer.
// CEP:EVIDENCE: unit tests tests/unit/sema/types_test.cpp.

#pragma once

#include <cstdint>

#include "tether/ast/ast.hpp"
#include "tether/core/arena.hpp"

namespace tether::sema {

enum class TypeKind : std::uint8_t {
    unit = 0,
    never,
    bool_,
    char_,
    i8, i16, i32, i64, isize,
    u8, u16, u32, u64, usize,
    f32, f64,
    slice, array,
    tuple, struct_, enum_, union_,
    ref_shared, ref_mut,
    raw_ptr,
    fn_ptr,
    trait_object,
    generic_param,
    const_param,
    alias,
    error,
};

enum class StorageClass : std::uint8_t {
    by_value = 0,
    static_storage,
    stack_storage,
    region_storage,
    heap_storage,
    hardware_storage,
};

struct Type {
    TypeKind kind = TypeKind::unit;
    std::uint32_t name_id = 0;
    Type* element = nullptr;
    Type** args = nullptr;
    std::uint32_t arg_count = 0;
    std::uint64_t const_value = 0;
    std::uint32_t lifetime_id = 0;
    std::uint64_t array_length = 0;
    StorageClass storage = StorageClass::by_value;
    std::uint32_t decl_index = 0;
    bool is_mut = false;
};

[[nodiscard]] auto bit_width(TypeKind kind) noexcept -> std::uint8_t;
[[nodiscard]] auto is_signed_integer(TypeKind kind) noexcept -> bool;
[[nodiscard]] auto is_integer(TypeKind kind) noexcept -> bool;
[[nodiscard]] auto is_floating(TypeKind kind) noexcept -> bool;
[[nodiscard]] auto is_trivially_copyable(TypeKind kind) noexcept -> bool;

}

// CEP:ID: SEMA-007
