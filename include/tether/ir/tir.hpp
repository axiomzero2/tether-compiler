// CEP:FILE: include/tether/ir/tir.hpp
// CEP:WHAT: Tether intermediate representation: the frontend representation for lowering (TTH-005 section 32 amendment to TTH-001).
// CEP:WHY: The TIR is a frontend representation used for semantic-analysis-driven lowering into LLVM IR; it is not a competing optimizer.
// CEP:CLASS: CC
// CEP:STATUS: complete
// CEP:FAILURE: none; construction reports arena exhaustion to the caller.
// CEP:ASSUMES: the type checker and borrow checker accepted the program; TIR modules are single-crate.
// CEP:COST: one arena allocation per instruction; no hidden temporaries.
// CEP:EVIDENCE: unit tests tests/unit/ir/tir_test.cpp; IR determinism test tests/golden/.

#pragma once

#include <cstdint>

#include "tether/core/arena.hpp"
#include "tether/core/diag.hpp"
#include "tether/sema/types.hpp"

namespace tether::ir {

enum class TirOpcode : std::uint8_t {
    const_int = 0, const_float, const_bool, const_char,
    load, store, alloca_stack, alloca_static,
    add, sub, mul, checked_add, checked_sub, checked_mul,
    checked_div, checked_rem, checked_shl, checked_shr,
    wrapping_add, wrapping_sub, wrapping_mul, wrapping_shl, wrapping_shr,
    bit_and, bit_or, bit_xor, shift_left, shift_right,
    cmp_eq, cmp_ne, cmp_lt, cmp_le, cmp_gt, cmp_ge,
    logical_and, logical_or, logical_not, bit_not, neg,
    select,
    branch, cond_branch, unreachable,
    call_direct, call_indirect, call_extern,
    ret,
    cast_bitcast, cast_trunc, cast_extend, cast_inttoptr, cast_ptrtoint,
    atomic_load, atomic_store, atomic_rmw, fence,
    volatile_load, volatile_store,
    drop_owned, copy_value, move_value,
};

struct TirType {
    sema::TypeKind kind = sema::TypeKind::unit;
    std::uint32_t name_id = 0;
    std::uint64_t array_length = 0;
};

struct TirValue {
    std::uint32_t id = 0;
    TirType type{};
};

struct TirInstruction {
    TirOpcode opcode = TirOpcode::unreachable;
    TirValue result{};
    TirValue lhs{};
    TirValue rhs{};
    std::uint32_t target_block = 0;
    std::uint32_t callee_id = 0;
    std::uint64_t const_bits = 0;
    std::uint8_t atomic_ordering = 0;
    std::uint32_t flags = 0;
};

struct TirBlock {
    std::uint32_t id = 0;
    TirInstruction** instructions = nullptr;
    std::uint32_t instruction_count = 0;
};

struct TirParam {
    std::uint32_t name_id = 0;
    TirValue value{};
};

struct TirFunction {
    std::uint32_t name_id = 0;
    TirParam** params = nullptr;
    std::uint32_t param_count = 0;
    TirType return_type{};
    TirBlock** blocks = nullptr;
    std::uint32_t block_count = 0;
    std::uint32_t effects_mask = 0;
    bool is_extern = false;
    bool is_exported = false;
};

struct TirStruct {
    std::uint32_t name_id = 0;
    TirType* field_types = nullptr;
    std::uint32_t field_count = 0;
    std::uint64_t size_bytes = 0;
    std::uint32_t alignment = 0;
    std::uint8_t repr = 0;
};

struct TirModule {
    TirFunction** functions = nullptr;
    std::uint32_t function_count = 0;
    TirStruct** structs = nullptr;
    std::uint32_t struct_count = 0;
};

class TirBuilder {
public:
    TirBuilder(tether::core::BumpArena& arena, tether::core::DiagSink& sink) noexcept;

    [[nodiscard]] auto build(const sema::CheckedProgram& program) noexcept -> bool;

    [[nodiscard]] auto result() const noexcept -> const TirModule&;
    [[nodiscard]] auto error_count() const noexcept -> std::uint32_t;

private:
    auto lower_function(const sema::FunctionModel& function) noexcept -> void;
    auto emit(tether::core::DiagId id) noexcept -> void;

    tether::core::BumpArena* arena_ = nullptr;
    tether::core::DiagSink* sink_ = nullptr;
    TirModule module_{};
    std::uint32_t errors_ = 0;
    std::uint32_t next_value_id_ = 1;
};

}

// CEP:ID: TIR-010
