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
#include <memory>
#include <string_view>

#include "tether/core/arena.hpp"
#include "tether/core/diag.hpp"
#include "tether/sema/typecheck.hpp"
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

// Instruction flag bits shared by TIR construction (tir_build.cpp) and emission
// (llvm_emit.cpp). They encode the control-flow join protocol: an alloca_stack
// marked k_flag_result_cell receives exactly one k_flag_result_store store on
// every edge into its merge block, and the merge block opens with a single load
// of that cell, which emission lowers to a phi node.
inline constexpr std::uint32_t k_flag_result_cell = 1U << 0;
inline constexpr std::uint32_t k_flag_result_store = 1U << 1;

// atomic_rmw carries the llvm::AtomicRMWInst::BinOp value in flags bits 8..15.
inline constexpr std::uint32_t k_atomic_op_shift = 8;
inline constexpr std::uint32_t k_atomic_op_mask = 0xFFU << k_atomic_op_shift;

// Panic reasons passed as the i32 argument of tether_panic (TTH-009 abort policy).
inline constexpr std::uint64_t k_panic_overflow = 1;
inline constexpr std::uint64_t k_panic_divide_by_zero = 2;
inline constexpr std::uint64_t k_panic_shift_excess = 3;

// Reserved callee_id on call_extern for the external tether_panic function.
inline constexpr std::uint32_t k_callee_tether_panic = 0;

// Name-text resolver: maps an interned identifier id to its text. Returns false
// when the id is unknown. The parser owns the only interner instance; the driver
// bridges text to the lowering and emission stages through this hook.
using NameTextResolver = bool (*)(void* context, std::uint32_t id,
                                  std::string_view* text) noexcept;

struct TirType {
    sema::TypeKind kind = sema::TypeKind::unit;
    std::uint32_t name_id = 0;
    std::uint64_t array_length = 0;
    TirType* element = nullptr;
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
    // Operand list for call_direct, call_indirect, call_extern, and value-returning
    // ret; two slots (lhs/rhs) cannot express multi-argument calls.
    TirValue* args = nullptr;
    std::uint32_t arg_count = 0;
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
    ~TirBuilder();

    TirBuilder(const TirBuilder&) = delete;
    TirBuilder& operator=(const TirBuilder&) = delete;

    [[nodiscard]] auto build(const sema::CheckedProgram& program) noexcept -> bool;

    // Installs the name-text hook used to resolve primitive type names and
    // wrapping/checked arithmetic method names. Without it only identifier-id
    // keyed lookups (locals, functions, structs, fields) are available.
    auto set_name_text_resolver(void* resolver_context, NameTextResolver resolver) noexcept -> void;

    [[nodiscard]] auto result() const noexcept -> const TirModule&;
    [[nodiscard]] auto error_count() const noexcept -> std::uint32_t;

private:
    struct FunctionState;

    auto lower_function(const sema::FunctionModel& function) noexcept -> void;
    auto emit(tether::core::DiagId id) noexcept -> void;

    tether::core::BumpArena* arena_ = nullptr;
    tether::core::DiagSink* sink_ = nullptr;
    std::unique_ptr<FunctionState> state_;
    void* resolver_context_ = nullptr;
    NameTextResolver resolver_ = nullptr;
    TirModule module_{};
    std::uint32_t errors_ = 0;
    std::uint32_t next_value_id_ = 1;
};

}

// CEP:ID: TIR-010
