// CEP:FILE: include/tether/ir/tir.hpp
// CEP:WHAT: Tether intermediate representation: the frontend representation for lowering (TTH-005 section 32 amendment to TTH-001), plus the shared TirBuilder lowering state used by the five lowering translation units.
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
#include <utility>
#include <vector>

#include "tether/ast/ast.hpp"
#include "tether/core/arena.hpp"
#include "tether/core/diag.hpp"
#include "tether/sema/typecheck.hpp"
#include "tether/sema/types.hpp"

namespace tether::ir {

enum class TirOpcode : std::uint8_t {
    const_int = 0, const_float, const_bool, const_char,
    load, store, alloca_stack, alloca_static,
    add, sub, mul, div, rem,
    checked_add, checked_sub, checked_mul,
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

// Instruction flag bits shared by TIR construction (tir_build*.cpp) and emission
// (llvm_emit.cpp). They encode the control-flow join protocol: an alloca_stack
// marked k_flag_result_cell receives exactly one k_flag_result_store store on
// every edge into its merge block, and the merge block opens with a single load
// of that cell, which emission lowers to a phi node. Join cells are hoisted to
// the entry block so the cell pointer dominates every edge store.
inline constexpr std::uint32_t k_flag_result_cell = 1U << 0;
inline constexpr std::uint32_t k_flag_result_store = 1U << 1;

// atomic_rmw carries the llvm::AtomicRMWInst::BinOp value in flags bits 8..15.
inline constexpr std::uint32_t k_atomic_op_shift = 8;
inline constexpr std::uint32_t k_atomic_op_mask = 0xFFU << k_atomic_op_shift;

// Panic reasons passed as the i32 argument of tether_panic (TTH-009 abort policy).
inline constexpr std::uint64_t k_panic_overflow = 1;
inline constexpr std::uint64_t k_panic_divide_by_zero = 2;
inline constexpr std::uint64_t k_panic_shift_excess = 3;
// One shared panic block per panic reason is reserved per lowered function.
inline constexpr std::uint32_t k_panic_reason_count = 3U;

// Callee-id protocol for external calls (call_extern), honored by emission:
//   callee_id == 0            the reserved tether_panic(i32 reason) function;
//   callee_id == k >= 1       the k-th extern "C" declaration of the module,
//                             counted in function declaration order.
// call_direct.callee_id is the index of the callee in TirModule.functions.
// Each checked_* site branches on its trap flag into a per-function panic
// block holding const_int(reason) -> call_extern(0) -> unreachable.
inline constexpr std::uint32_t k_callee_tether_panic = 0;

// Checked-arithmetic protocol (emission must honor it): a checked_add/sub/mul
// produces result = wrapped-or-exact arithmetic value and aux = overflow flag
// (i1); checked_div/checked_rem produce result = quotient/remainder and
// aux = divisor-is-zero flag; checked_shl/checked_shr produce result = shifted
// value and aux = shift-excess flag. Plain add/sub/mul/div/rem (floats only)
// and all wrapping_* opcodes carry no flag (aux.id == 0) and no panic edge.
// cond_branch encodes lhs = condition, target_block = true edge, rhs.id =
// false edge. ret carries a return value, when present, in args/arg_count.
// load/store carry the byte offset in const_bits; alloca_stack carries the
// byte size in const_bits; copy_value/move_value/drop_owned carry the single
// operand in lhs.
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
    // Secondary result of checked_* arithmetic: the trap/overflow flag (bool).
    // id 0 for every other opcode.
    TirValue aux{};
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

// Struct representation byte: 0 = natural C layout, 1 = packed (offsets are
// sequential, alignment forced to the explicit-align floor); an explicit
// #[repr(align(N))] raises TirStruct::alignment to N.
inline constexpr std::uint8_t k_struct_repr_natural = 0;
inline constexpr std::uint8_t k_struct_repr_packed = 1;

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

// ---------------------------------------------------------------------------
// Internal lowering state. Defined here (not in a private header) because the
// lowering is split over tir_build.cpp, tir_build_expr.cpp, and
// tir_build_control.cpp, and those translation units define FunctionState
// member functions out of line. Not part of the public emitter contract.
// ---------------------------------------------------------------------------

struct StructEntry {
    std::uint32_t name_id = 0;
    std::uint64_t size_bytes = 0;
    std::uint32_t alignment = 1;
    std::uint8_t repr = 0;
    std::vector<std::uint32_t> field_name_ids;
    std::vector<std::uint32_t> field_offsets;
    std::vector<TirType> field_types;
};

struct EnumVariantEntry {
    std::uint32_t name_id = 0;
    std::uint64_t discriminant = 0;
};

struct EnumEntry {
    std::uint32_t name_id = 0;
    std::vector<EnumVariantEntry> variants;
};

// ---------------------------------------------------------------------------
// Internal layout and classification helpers shared by the three lowering
// translation units. Not part of the public emitter contract.
// ---------------------------------------------------------------------------

// CEP:WHAT: Reports whether a TypeKind is a fixed-width scalar: bool, char, integer, or float.
// CEP:WHY: Layout and lowering branch on scalar-ness; aggregates and references must be excluded.
// CEP:STATUS: complete
// CEP:FAILURE: none; returns false for every kind outside the listed set.
// CEP:ASSUMES: the sema::TypeKind enumeration is closed.
// CEP:COST: O(1).
// CEP:EVIDENCE: exercised by struct layout and size_of cases in tests/unit/ir/tir_test.cpp.
// CEP:ID: TIR-101
[[nodiscard]] inline auto kind_is_scalar(sema::TypeKind kind) noexcept -> bool {
    switch (kind) {
    case sema::TypeKind::bool_:
    case sema::TypeKind::char_:
    case sema::TypeKind::i8:
    case sema::TypeKind::i16:
    case sema::TypeKind::i32:
    case sema::TypeKind::i64:
    case sema::TypeKind::isize:
    case sema::TypeKind::u8:
    case sema::TypeKind::u16:
    case sema::TypeKind::u32:
    case sema::TypeKind::u64:
    case sema::TypeKind::usize:
    case sema::TypeKind::f32:
    case sema::TypeKind::f64:
        return true;
    default:
        return false;
    }
}

// CEP:WHAT: Byte size of a Tether type under the 0.1 LP64 layout model, recursing through declared structs and arrays.
// CEP:WHY: Struct layout and the size_of intrinsic must be computed deterministically in the frontend before emission (TTH-003 section 17); pointers are pinned to 8 bytes and validated against the LLVM DataLayout at emission time.
// CEP:STATUS: complete
// CEP:FAILURE: returns 0 for unknown or over-deep aggregates; callers diagnose where a size is required.
// CEP:ASSUMES: 64-bit target; nested structs are already laid out; recursion bounded by kMaxStructLayoutDepth = 64.
// CEP:COST: O(fields) for aggregates, O(1) for scalars.
// CEP:EVIDENCE: tests/unit/ir/tir_test.cpp struct layout cases.
// CEP:ID: TIR-104
inline constexpr std::uint32_t kMaxStructLayoutDepth = 64;
inline constexpr std::uint64_t k_pointer_size_bytes = 8;
inline constexpr std::uint64_t k_enum_default_size_bytes = 4;
inline constexpr std::uint64_t k_char_f32_size_bytes = 4;
inline constexpr std::uint64_t k_f64_size_bytes = 8;
inline constexpr std::uint32_t k_bits_per_byte = 8U;
// Natural alignment tiers of the LP64 scalar layout: the smallest tier whose
// width covers the scalar's byte size applies, with 1 byte as the fallback.
inline constexpr std::uint32_t k_scalar_align_8_bytes = 8U;
inline constexpr std::uint32_t k_scalar_align_4_bytes = 4U;
inline constexpr std::uint32_t k_scalar_align_2_bytes = 2U;

// CEP:WHAT: Rounds a byte count up to the next multiple of the given alignment.
// CEP:WHY: Struct offsets and total sizes must respect natural alignment (TTH-003 section 17).
// CEP:STATUS: complete
// CEP:FAILURE: none; alignment 0 or 1 returns the value unchanged.
// CEP:ASSUMES: alignments are small powers of two and byte counts stay far from overflow.
// CEP:COST: O(1).
// CEP:EVIDENCE: exercised through struct layout cases in tests/unit/ir/tir_test.cpp.
[[nodiscard]] inline auto round_up_to(std::uint64_t value, std::uint32_t alignment) noexcept
    -> std::uint64_t {
    if (alignment <= 1U) {
        return value;
    }
    return (value + static_cast<std::uint64_t>(alignment) - 1U)
           / static_cast<std::uint64_t>(alignment)
           * static_cast<std::uint64_t>(alignment);
}

// CEP:WHAT: Byte size of a primitive, reference-like, or enum kind under the LP64 layout model.
// CEP:WHY: Scalar sizes feed tir_type_size and struct layout; pointers stay pinned to 8 bytes.
// CEP:STATUS: complete
// CEP:FAILURE: returns 0 for unknown kinds; callers diagnose where a size is required.
// CEP:ASSUMES: sema::bit_width covers the integer kinds; 64-bit target with 8-byte pointers.
// CEP:COST: O(1).
// CEP:EVIDENCE: exercised through struct layout and size_of cases in tests/unit/ir/tir_test.cpp.
// CEP:ID: TIR-102
[[nodiscard]] inline auto scalar_size_bytes(sema::TypeKind kind) noexcept -> std::uint64_t {
    const std::uint64_t width = static_cast<std::uint64_t>(sema::bit_width(kind));
    switch (kind) {
    case sema::TypeKind::bool_:
        return 1;
    case sema::TypeKind::char_:
    case sema::TypeKind::f32:
        return k_char_f32_size_bytes;
    case sema::TypeKind::f64:
        return k_f64_size_bytes;
    case sema::TypeKind::isize:
    case sema::TypeKind::usize:
    case sema::TypeKind::ref_shared:
    case sema::TypeKind::ref_mut:
    case sema::TypeKind::raw_ptr:
    case sema::TypeKind::slice:
    case sema::TypeKind::fn_ptr:
    case sema::TypeKind::trait_object:
        return k_pointer_size_bytes;
    case sema::TypeKind::enum_:
        return k_enum_default_size_bytes;
    case sema::TypeKind::i8:
    case sema::TypeKind::i16:
    case sema::TypeKind::i32:
    case sema::TypeKind::i64:
    case sema::TypeKind::u8:
    case sema::TypeKind::u16:
    case sema::TypeKind::u32:
    case sema::TypeKind::u64:
        return width / k_bits_per_byte;
    default:
        return 0;
    }
}

// CEP:WHAT: Natural alignment of a scalar kind: smallest of 1, 2, 4, 8 covering its byte size.
// CEP:WHY: Field placement and allocas need a deterministic alignment rule with no ABI queries.
// CEP:STATUS: complete
// CEP:FAILURE: returns 1 for unknown or zero-sized kinds.
// CEP:ASSUMES: scalar_size_bytes already returned the declared byte size for the kind.
// CEP:COST: O(1).
// CEP:EVIDENCE: the align_of case in tests/unit/ir/tir_test.cpp and llvm_emit.cpp queries.
[[nodiscard]] inline auto scalar_align_bytes(sema::TypeKind kind) noexcept -> std::uint32_t {
    const std::uint64_t size = scalar_size_bytes(kind);
    if (size >= k_scalar_align_8_bytes) {
        return k_scalar_align_8_bytes;
    }
    if (size >= k_scalar_align_4_bytes) {
        return k_scalar_align_4_bytes;
    }
    if (size >= k_scalar_align_2_bytes) {
        return k_scalar_align_2_bytes;
    }
    return 1;
}

// Primitive type spellings shared by the lowering units; resolution goes through
// the name-text hook because interner ids are source-dependent.
struct PrimitiveMapping {
    const char* text;
    sema::TypeKind kind;
};

inline constexpr PrimitiveMapping k_primitive_names[] = {
    {"bool", sema::TypeKind::bool_},   {"char", sema::TypeKind::char_},
    {"i8", sema::TypeKind::i8},        {"i16", sema::TypeKind::i16},
    {"i32", sema::TypeKind::i32},      {"i64", sema::TypeKind::i64},
    {"isize", sema::TypeKind::isize},  {"u8", sema::TypeKind::u8},
    {"u16", sema::TypeKind::u16},      {"u32", sema::TypeKind::u32},
    {"u64", sema::TypeKind::u64},      {"usize", sema::TypeKind::usize},
    {"f32", sema::TypeKind::f32},      {"f64", sema::TypeKind::f64},
};

// CEP:WHAT: Linear lookup of a declared struct entry by name id.
// CEP:WHY: Layout records live in one vector shared by the lowering units; lookup is read-only.
// CEP:STATUS: complete
// CEP:FAILURE: returns nullptr when no entry matches; callers emit a diagnostic.
// CEP:ASSUMES: name ids are unique among declared structs.
// CEP:COST: O(structs) per lookup.
// CEP:EVIDENCE: exercised through struct layout cases in tests/unit/ir/tir_test.cpp.
[[nodiscard]] inline auto find_struct(const std::vector<StructEntry>& structs,
                                      std::uint32_t name_id) noexcept -> const StructEntry* {
    for (const StructEntry& entry : structs) {
        if (entry.name_id == name_id) {
            return &entry;
        }
    }
    return nullptr;
}

// CEP:WHAT: Resolves the byte offset of a named struct field.
// CEP:WHY: Field access lowering needs the C-layout offset to attach to load/store instructions.
// CEP:STATUS: complete
// CEP:FAILURE: returns -1 as an unsigned sentinel when the struct or field is unknown; callers emit a diagnostic.
// CEP:ASSUMES: struct entries carry resolved field name ids.
// CEP:COST: O(fields) per lookup.
// CEP:EVIDENCE: tests/unit/ir/tir_test.cpp field access case.
// CEP:ID: TIR-103
[[nodiscard]] inline auto struct_field_offset(const std::vector<StructEntry>& structs,
                                              std::uint32_t struct_name_id,
                                              std::uint32_t field_name_id,
                                              std::uint32_t* field_index) noexcept
    -> std::int64_t {
    const StructEntry* entry = find_struct(structs, struct_name_id);
    if (entry == nullptr) {
        return -1;
    }
    for (std::size_t index = 0; index < entry->field_name_ids.size(); ++index) {
        if (entry->field_name_ids[index] == field_name_id) {
            if (field_index != nullptr) {
                *field_index = static_cast<std::uint32_t>(index);
            }
            return static_cast<std::int64_t>(entry->field_offsets[index]);
        }
    }
    return -1;
}

// CEP:WHAT: Byte size of a TIR type, recursing through arrays and laid-out struct entries.
// CEP:WHY: The size_of intrinsic and struct layout need one authoritative frontend size.
// CEP:STATUS: complete
// CEP:FAILURE: returns 0 for over-deep recursion, unknown structs, or unknown kinds.
// CEP:ASSUMES: nested structs are laid out already; depth is bounded by kMaxStructLayoutDepth.
// CEP:COST: O(depth) for nested arrays, O(1) for scalars and structs.
// CEP:EVIDENCE: exercised through struct layout cases in tests/unit/ir/tir_test.cpp.
[[nodiscard]] inline auto tir_type_size(const TirType& type,
                                        const std::vector<StructEntry>& structs,
                                        std::uint32_t depth) noexcept -> std::uint64_t {
    if (depth > kMaxStructLayoutDepth) {
        return 0;
    }
    if (type.kind == sema::TypeKind::array) {
        const std::uint64_t element_size =
            type.element != nullptr ? tir_type_size(*type.element, structs, depth + 1) : 0;
        return element_size * type.array_length;
    }
    if (type.kind == sema::TypeKind::struct_) {
        const StructEntry* entry = find_struct(structs, type.name_id);
        return entry != nullptr ? entry->size_bytes : 0;
    }
    return scalar_size_bytes(type.kind);
}

// CEP:WHAT: Natural byte alignment of a TIR type, recursing through declared aggregates.
// CEP:WHY: Struct field placement and the align_of intrinsic need deterministic alignment constants.
// CEP:STATUS: complete
// CEP:FAILURE: returns 1 for unknown kinds; zero-sized members never raise alignment.
// CEP:ASSUMES: nested structs are already laid out when consulted.
// CEP:COST: O(fields) per aggregate.
// CEP:EVIDENCE: tests/unit/ir/tir_test.cpp align_of case.
// CEP:ID: TIR-105
[[nodiscard]] inline auto tir_type_align(const TirType& type,
                                         const std::vector<StructEntry>& structs,
                                         std::uint32_t depth) noexcept -> std::uint32_t {
    if (depth > kMaxStructLayoutDepth) {
        return 1;
    }
    if (type.kind == sema::TypeKind::array) {
        return type.element != nullptr ? tir_type_align(*type.element, structs, depth + 1) : 1;
    }
    if (type.kind == sema::TypeKind::struct_) {
        const StructEntry* entry = find_struct(structs, type.name_id);
        return entry != nullptr ? entry->alignment : 1;
    }
    return scalar_align_bytes(type.kind);
}

class TirBuilder {
public:
    TirBuilder(tether::core::BumpArena& arena, tether::core::DiagSink& sink) noexcept;
    ~TirBuilder();

    TirBuilder(const TirBuilder&) = delete;
    TirBuilder& operator=(const TirBuilder&) = delete;

    [[nodiscard]] auto build(const sema::CheckedProgram& program) noexcept -> bool;

    // Installs the name-text hook used to resolve primitive type names, method
    // names, enum variant names, and repr attribute arguments. Without it only
    // identifier-id keyed lookups (locals, functions, structs, fields) are
    // available.
    auto set_name_text_resolver(void* resolver_context, NameTextResolver resolver) noexcept -> void;

    [[nodiscard]] auto result() const noexcept -> const TirModule&;
    [[nodiscard]] auto error_count() const noexcept -> std::uint32_t;

private:
    struct FunctionState;

    auto emit(tether::core::DiagId id) noexcept -> void;
    auto populate_module_structs() noexcept -> void;

    tether::core::BumpArena* arena_ = nullptr;
    tether::core::DiagSink* sink_ = nullptr;
    std::unique_ptr<FunctionState> state_;
    void* resolver_context_ = nullptr;
    NameTextResolver resolver_ = nullptr;
    TirModule module_{};
    std::uint32_t errors_ = 0;
    std::uint32_t next_value_id_ = 1;
};

struct TirBuilder::FunctionState {
    // Wiring to the owning builder.
    TirBuilder* owner = nullptr;
    std::uint32_t* errors = nullptr;
    core::BumpArena* arena = nullptr;
    core::DiagSink* sink = nullptr;
    void* resolver_context = nullptr;
    NameTextResolver resolver = nullptr;
    std::uint32_t* next_value_id = nullptr;

    // Module-level tables (declaration order; deterministic).
    std::vector<StructEntry> structs;
    std::vector<EnumEntry> enums;
    std::vector<std::uint32_t> enum_ids;
    std::vector<std::uint32_t> union_ids;
    std::vector<std::pair<std::uint32_t, sema::TypeKind>> learned_kinds;
    std::vector<std::uint32_t> extern_order;

    struct FunctionEntry {
        std::uint32_t name_id = 0;
        const ast::FnDecl* decl = nullptr;
        TirType return_type{};
        std::vector<TirType> param_types;
        bool is_extern = false;
        std::uint32_t extern_callee_id = 0;
        std::uint32_t index = 0;
    };
    std::vector<FunctionEntry> functions;

    struct Binding {
        std::uint32_t name_id = 0;
        TirType type{};
        bool direct = false;
        TirValue value{};
    };
    struct Scope {
        std::vector<Binding> bindings;
        std::size_t defer_base = 0;
    };
    struct DeferItem {
        const ast::Expr* action = nullptr;
        std::vector<Scope> snapshot;
        bool spent = false;
    };
    struct LoopContext {
        std::uint32_t break_block = 0;
        std::uint32_t continue_block = 0;
        std::uint32_t label_id = 0;
        std::size_t defer_depth = 0;
        bool has_cell = false;
        TirValue cell{};
        TirType cell_type{};
    };
    struct ExprResult {
        TirValue value{};
        TirType type{};
        bool is_void = true;
        bool terminated = false;
    };

    // Per-function lowering state.
    const ast::FnDecl* decl = nullptr;
    TirFunction* function = nullptr;
    bool arena_failed = false;
    std::vector<TirInstruction*> entry_allocas;
    std::vector<std::vector<TirInstruction*>> pending;
    std::uint32_t current_block = 0;
    bool current_terminated = false;
    std::vector<Scope> scopes;
    std::vector<DeferItem> defers;
    std::vector<LoopContext> loops;
    std::uint32_t panic_block_ids[k_panic_reason_count] = {0, 0, 0};
    bool panic_block_used[k_panic_reason_count] = {false, false, false};

    // --- diagnostics and value/block plumbing (tir_build.cpp).
    auto fail(core::DiagId id, const core::SourceRange& range) noexcept -> void;
    [[nodiscard]] auto fresh_value(TirType type) noexcept -> TirValue;
    [[nodiscard]] auto make_instr() noexcept -> TirInstruction*;
    [[nodiscard]] auto new_block() noexcept -> std::uint32_t;
    auto switch_to(std::uint32_t block) noexcept -> void;
    auto append(TirInstruction* instruction) noexcept -> void;
    auto append_to(std::uint32_t block, TirInstruction* instruction) noexcept -> void;

    // --- instruction emitters (tir_build.cpp).
    [[nodiscard]] auto emit_alloca(TirType type, std::uint32_t flags) noexcept -> TirValue;
    [[nodiscard]] auto emit_binary(TirOpcode opcode, TirValue lhs, TirValue rhs,
                                   TirType result_type) noexcept -> TirValue;
    [[nodiscard]] auto emit_const_int(std::uint64_t bits, TirType type) noexcept -> TirValue;
    [[nodiscard]] auto emit_const_bool(bool value) noexcept -> TirValue;
    [[nodiscard]] auto emit_load(TirValue pointer, TirType loaded_type,
                                 std::uint64_t byte_offset) noexcept -> TirValue;
    auto emit_store(TirValue pointer, TirValue value, std::uint64_t byte_offset,
                    std::uint32_t flags) noexcept -> void;
    auto emit_br(std::uint32_t target) noexcept -> void;
    auto emit_cond_branch(TirValue condition, std::uint32_t true_block,
                          std::uint32_t false_block) noexcept -> void;
    auto emit_return(TirValue value, bool has_value) noexcept -> void;
    auto emit_unreachable() noexcept -> void;
    [[nodiscard]] auto emit_call_direct(std::uint32_t callee_id,
                                        const TirValue* args, std::uint32_t arg_count,
                                        TirType result_type) noexcept -> TirValue;
    [[nodiscard]] auto emit_call_extern(std::uint32_t callee_id,
                                        const TirValue* args, std::uint32_t arg_count,
                                        TirType result_type) noexcept -> TirValue;
    [[nodiscard]] auto emit_call_shape(TirOpcode opcode, std::uint32_t callee_id,
                                       const TirValue* args, std::uint32_t arg_count,
                                       TirType result_type) noexcept -> TirValue;
    [[nodiscard]] auto panic_block_for(std::uint64_t reason) noexcept -> std::uint32_t;
    auto append_panic_epilogues() noexcept -> void;
    [[nodiscard]] auto emit_checked_site(TirOpcode opcode, TirValue lhs, TirValue rhs,
                                         TirType type, std::uint64_t reason) noexcept -> TirValue;
    [[nodiscard]] auto emit_arith_site(ast::BinaryOp op, TirValue lhs, TirValue rhs,
                                       TirType type) noexcept -> TirValue;

    // --- names, types, scopes, defers (tir_build.cpp).
    [[nodiscard]] auto resolve_text(std::uint32_t id) const noexcept -> std::string_view;
    [[nodiscard]] auto resolve_named(std::uint32_t name_id,
                                     const core::SourceRange& range) noexcept -> TirType;
    [[nodiscard]] auto resolve_type(const ast::TypeExpr* type_expr) noexcept -> TirType;
    [[nodiscard]] auto find_binding(std::uint32_t name_id) noexcept -> Binding*;
    [[nodiscard]] auto snapshot_scopes() noexcept -> std::vector<Scope>;
    auto run_defers_to(std::size_t depth) noexcept -> void;
    auto push_scope() noexcept -> void;
    auto pop_scope() noexcept -> void;
    [[nodiscard]] auto tir_type_from_sema(const sema::Type& type) noexcept -> TirType;
    [[nodiscard]] auto bool_type() const noexcept -> TirType;
    [[nodiscard]] auto enum_success_discriminant(std::uint32_t enum_name_id) noexcept -> std::uint64_t;

    // --- statements and blocks (tir_build.cpp).
    auto lower_statement(const ast::Node& node) noexcept -> void;
    auto lower_var_decl(const ast::VarDecl& var) noexcept -> void;
    auto lower_defer(const ast::DeferStmt& defer) noexcept -> void;
    [[nodiscard]] auto lower_block_value(const ast::Block& block) noexcept -> ExprResult;

    // --- result-cell join protocol (tir_build.cpp).
    auto store_join_value(ExprResult& result, TirValue& cell, bool& has_cell,
                          TirType& cell_type, bool& has_type,
                          const core::SourceRange& range) noexcept -> void;
    [[nodiscard]] auto load_join_value(TirValue cell, bool has_cell, TirType cell_type) noexcept
        -> ExprResult;

    // --- expression lowering (tir_build_expr.cpp).
    [[nodiscard]] auto lower_expr(const ast::Expr& expr, const TirType& expected) noexcept
        -> ExprResult;
    [[nodiscard]] auto lower_expr_at(const ast::Expr& expr, const TirType& expected) noexcept
        -> ExprResult;
    [[nodiscard]] auto lower_unsupported(const ast::Expr& expr) noexcept -> ExprResult;
    [[nodiscard]] auto lower_literal(const ast::Expr& expr, const TirType& expected) noexcept
        -> ExprResult;
    [[nodiscard]] auto lower_ident(const ast::Expr& expr) noexcept -> ExprResult;
    [[nodiscard]] auto lower_binary(const ast::Expr& expr, const TirType& expected) noexcept
        -> ExprResult;
    [[nodiscard]] auto lower_unary(const ast::Expr& expr) noexcept -> ExprResult;
    [[nodiscard]] auto lower_assign(const ast::Expr& expr) noexcept -> ExprResult;
    [[nodiscard]] auto lower_field(const ast::Expr& expr) noexcept -> ExprResult;
    [[nodiscard]] auto lower_call(const ast::Expr& expr) noexcept -> ExprResult;
    [[nodiscard]] auto lower_method_call(const ast::Expr& expr) noexcept -> ExprResult;
    [[nodiscard]] auto lower_cast(const ast::Expr& expr) noexcept -> ExprResult;
    [[nodiscard]] auto find_function(std::uint32_t name_id) const noexcept
        -> const FunctionEntry*;
    [[nodiscard]] auto lower_assign_into(TirValue cell, const TirType& struct_type,
                                         std::uint64_t offset,
                                         const ast::Expr& expr) noexcept -> ExprResult;
    [[nodiscard]] auto lower_panic_arg(const ast::Expr& expr) noexcept -> ExprResult;
    [[nodiscard]] auto lower_intrinsic_call(const ast::Expr& expr,
                                            std::string_view callee_text) noexcept -> ExprResult;

    // --- control-flow lowering (tir_build_control.cpp).
    [[nodiscard]] auto lower_short_circuit(const ast::Expr& expr, ast::BinaryOp op) noexcept
        -> ExprResult;
    [[nodiscard]] auto lower_if(const ast::Expr& expr) noexcept -> ExprResult;
    [[nodiscard]] auto lower_match(const ast::Expr& expr) noexcept -> ExprResult;
    [[nodiscard]] auto match_pattern_constant(const ast::Pattern& pattern,
                                              const TirType& scrutinee) noexcept -> TirValue;
    [[nodiscard]] auto lower_loop_expr(const ast::Expr& expr) noexcept -> ExprResult;
    [[nodiscard]] auto lower_break(const ast::Expr& expr) noexcept -> ExprResult;
    [[nodiscard]] auto lower_continue(const ast::Expr& expr) noexcept -> ExprResult;
    [[nodiscard]] auto lower_return(const ast::Expr& expr) noexcept -> ExprResult;
    [[nodiscard]] auto lower_question(const ast::Expr& expr) noexcept -> ExprResult;

    // --- function assembly (tir_build.cpp).
    [[nodiscard]] auto lower_function(const sema::FunctionModel& model) noexcept
        -> TirFunction*;
    auto collect_struct(const ast::StructDecl& struct_decl) noexcept -> void;
    auto collect_enum(const ast::EnumDecl& enum_decl) noexcept -> void;
    auto layout_registered_struct(const ast::StructDecl& struct_decl) noexcept -> void;
};

}

// CEP:ID: TIR-010
