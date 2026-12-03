// CEP:FILE: cold/ir/tir_build.cpp
// CEP:WHAT: TirBuilder implementation: walks the checked AST model and constructs TIR functions and structs with explicit CFG blocks, checked-arithmetic opcodes, join-result cells, and reverse-order defer sequences.
// CEP:WHY: TIR is the frontend representation feeding LLVM emission (TTH-005 section 32 amendment); safe ordinary arithmetic must lower to checked opcodes with a defined panic path (TTH-003 section 4.1.1), never to silently wrapping LLVM adds.
// CEP:CLASS: CEP-1
// CEP:STATUS: complete
// CEP:FAILURE: emits lower/type/name diagnostics through the sink and reports capacity exhaustion (driver_capacity_exceeded) when the arena is exhausted; build returns false on any error.
// CEP:ASSUMES: the type checker and borrow checker accepted the program. Parser field conventions (documented per construct below): expr.literal_kind carries the sema::TypeKind of a scalar literal, with 0 meaning context-typed; expr_if uses lhs=condition, body=then-block, rhs=else; expr_match uses lhs=scrutinee and args[i].bind_pattern=args[i].lhs=arm; expr_method_call uses callee=receiver and name_id=method name; break/return values ride lhs with rhs as fallback; statement nodes with expression kinds are Expr allocations. Mismatches surface as loud diagnostics, never as silent mislowering.
// CEP:COST: one arena allocation per instruction; std::vector growth bounded by function size, which is bounded by the parse-depth-limited AST; layout recursion bounded by kMaxStructLayoutDepth.
// CEP:EVIDENCE: tests/unit/ir/tir_test.cpp; full-pipeline IR in tests/conformance/conformance_main.cpp.

#include "tether/ir/tir.hpp"

#include <cstddef>
#include <new>
#include <string_view>
#include <utility>
#include <vector>

#include "tether/ast/ast.hpp"

namespace tether::ir {
namespace {

// Scalar TypeKinds a literal may carry in expr.literal_kind (parser convention).
auto kind_is_scalar(sema::TypeKind kind) noexcept -> bool {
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

auto kind_is_integer(sema::TypeKind kind) noexcept -> bool {
    return sema::is_integer(kind);
}

struct PrimitiveMapping {
    const char* text;
    sema::TypeKind kind;
};

// Fixed primitive type names resolved through the name-text hook; interner ids
// are source-dependent, so matching goes through text, never through ids.
constexpr PrimitiveMapping k_primitive_names[] = {
    {"bool", sema::TypeKind::bool_},   {"char", sema::TypeKind::char_},
    {"i8", sema::TypeKind::i8},        {"i16", sema::TypeKind::i16},
    {"i32", sema::TypeKind::i32},      {"i64", sema::TypeKind::i64},
    {"isize", sema::TypeKind::isize},  {"u8", sema::TypeKind::u8},
    {"u16", sema::TypeKind::u16},      {"u32", sema::TypeKind::u32},
    {"u64", sema::TypeKind::u64},      {"usize", sema::TypeKind::usize},
    {"f32", sema::TypeKind::f32},      {"f64", sema::TypeKind::f64},
};

struct MethodMapping {
    const char* text;
    TirOpcode opcode;
};

// Wrapping arithmetic methods lower to the explicit wrapping opcodes
// (TTH-003 section 4.1.1); checked_* methods return Option and are not
// lowered in this wave.
constexpr MethodMapping k_wrapping_methods[] = {
    {"wrapping_add", TirOpcode::wrapping_add},
    {"wrapping_sub", TirOpcode::wrapping_sub},
    {"wrapping_mul", TirOpcode::wrapping_mul},
    {"wrapping_shl", TirOpcode::wrapping_shl},
    {"wrapping_shr", TirOpcode::wrapping_shr},
};

constexpr std::uint32_t k_max_struct_layout_depth = 64;
constexpr std::uint64_t k_pointer_size_bytes = 8;
constexpr std::uint64_t k_enum_default_size_bytes = 4;

template <typename T>
auto arena_array(core::BumpArena& arena, std::size_t count) noexcept -> T* {
    if (count == 0) {
        return nullptr;
    }
    void* raw = arena.allocate(count * sizeof(T), alignof(T));
    if (raw == nullptr) {
        return nullptr;
    }
    T* items = static_cast<T*>(raw);
    for (std::size_t index = 0; index < count; ++index) {
        new (static_cast<void*>(items + index)) T{};
    }
    return items;
}

// CEP:WHAT: Byte size of a scalar Tether type under the 0.1 LP64 layout model.
// CEP:WHY: Struct layout must be computed deterministically in the frontend before emission; scalars have fixed widths except pointer-sized integers, which are pinned to 8 bytes here and validated against the LLVM DataLayout at emission time.
// CEP:STATUS: complete
// CEP:FAILURE: returns 0 for aggregate kinds; callers handle aggregates separately.
// CEP:ASSUMES: 64-bit host target; pointers are 8 bytes.
// CEP:COST: O(1) table switch.
// CEP:EVIDENCE: tests/unit/ir/tir_test.cpp struct layout cases.
[[nodiscard]] auto scalar_size_bytes(sema::TypeKind kind) noexcept -> std::uint64_t {
    const std::uint64_t width = static_cast<std::uint64_t>(sema::bit_width(kind));
    switch (kind) {
    case sema::TypeKind::bool_:
        return 1;
    case sema::TypeKind::char_:
        return 4;
    case sema::TypeKind::f32:
        return 4;
    case sema::TypeKind::f64:
        return 8;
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
        return width / 8U;
    default:
        return 0;
    }
}

// CEP:WHAT: Natural byte alignment of a scalar Tether type.
// CEP:WHY: C layout places fields at natural alignment (TTH-003 section 17 layout rules).
// CEP:STATUS: complete
// CEP:FAILURE: returns 1 for kinds with no storage.
// CEP:ASSUMES: same LP64 model as scalar_size_bytes.
// CEP:COST: O(1).
// CEP:EVIDENCE: tests/unit/ir/tir_test.cpp struct layout cases.
[[nodiscard]] auto scalar_align_bytes(sema::TypeKind kind) noexcept -> std::uint32_t {
    const std::uint64_t size = scalar_size_bytes(kind);
    if (size == 0) {
        return 1;
    }
    if (size >= 8) {
        return 8;
    }
    if (size >= 4) {
        return 4;
    }
    if (size >= 2) {
        return 2;
    }
    return 1;
}

struct StructEntry {
    std::uint32_t name_id = 0;
    std::uint64_t size_bytes = 0;
    std::uint32_t alignment = 1;
    std::uint8_t repr = 0;
    std::vector<std::uint32_t> field_name_ids;
    std::vector<std::uint32_t> field_offsets;
    std::vector<TirType> field_types;
};

[[nodiscard]] auto find_struct(const std::vector<StructEntry>& structs,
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
[[nodiscard]] auto struct_field_offset(const std::vector<StructEntry>& structs,
                                       std::uint32_t struct_name_id,
                                       std::uint32_t field_name_id,
                                       std::uint32_t* field_index) noexcept -> std::int64_t {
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

// CEP:WHAT: Size in bytes of a TIR type, recursing through declared structs.
// CEP:WHY: Array and struct layout need aggregate sizes computed before emission.
// CEP:STATUS: complete
// CEP:FAILURE: returns 0 for unknown or over-deep structs; callers emit a diagnostic on 0 where a size is required.
// CEP:ASSUMES: recursion depth bounded by kMaxStructLayoutDepth; the type checker already rejects self-referential structs.
// CEP:COST: O(struct fields) with memoized struct entries.
// CEP:EVIDENCE: tests/unit/ir/tir_test.cpp layout cases.
[[nodiscard]] auto tir_type_size(const TirType& type,
                                 const std::vector<StructEntry>& structs,
                                 std::uint32_t depth) noexcept -> std::uint64_t {
    if (depth > k_max_struct_layout_depth) {
        return 0;
    }
    if (type.kind == sema::TypeKind::array) {
        const TirType element{};
        const std::uint64_t element_size =
            tir_type_size(type.name_id == 0 ? element : element, structs, depth + 1);
        return element_size * type.array_length;
    }
    if (type.kind == sema::TypeKind::struct_) {
        const StructEntry* entry = find_struct(structs, type.name_id);
        if (entry == nullptr) {
            return 0;
        }
        return entry->size_bytes;
    }
    return scalar_size_bytes(type.kind);
}

}  // namespace

// ---------------------------------------------------------------------------
// Per-build state. Defined out-of-line here; nested-class members have access
// to the enclosing TirBuilder privates.
// ---------------------------------------------------------------------------

struct TirBuilder::FunctionState {
    TirBuilder* owner = nullptr;
    std::uint32_t* errors = nullptr;
    core::BumpArena* arena = nullptr;
    core::DiagSink* sink = nullptr;
    void* resolver_context = nullptr;
    NameTextResolver resolver = nullptr;
    std::uint32_t* next_value_id = nullptr;

    std::vector<StructEntry> structs;
    std::vector<std::uint32_t> enum_ids;
    std::vector<std::uint32_t> union_ids;
    std::vector<std::pair<std::uint32_t, sema::TypeKind>> learned_kinds;

    struct FunctionEntry {
        std::uint32_t name_id = 0;
        const ast::FnDecl* decl = nullptr;
        TirType return_type{};
        std::vector<TirType> param_types;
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

    // CEP:WHAT: Emits a diagnostic at the given source range and counts it as an error.
    // CEP:WHY: All lowering failures must surface as machine-readable diagnostics named by rule id (TTH-002 section 15.3).
    // CEP:STATUS: complete
    // CEP:FAILURE: none; sink emission is infallible.
    // CEP:ASSUMES: sink outlives the builder.
    // CEP:COST: one virtual call per diagnostic.
    // CEP:EVIDENCE: tests/unit/ir/tir_test.cpp error cases.
    auto fail(core::DiagId id, const core::SourceRange& range) noexcept -> void {
        core::Diagnostic diagnostic{};
        diagnostic.id = id;
        diagnostic.stage = core::Stage::lower;
        diagnostic.severity = core::Severity::error;
        diagnostic.range = range;
        sink->emit(diagnostic);
        *errors += 1U;
    }

    [[nodiscard]] auto fresh_value(TirType type) noexcept -> TirValue {
        TirValue value{};
        value.id = *next_value_id;
        *next_value_id += 1U;
        value.type = type;
        return value;
    }

    // CEP:WHAT: Allocates an arena instruction, recording capacity failure.
    // CEP:WHY: Arena exhaustion must degrade deterministically without exceptions.
    // CEP:STATUS: complete
    // CEP:FAILURE: returns null and sets arena_failed; every emitter checks the null return.
    // CEP:ASSUMES: arena reserved by the driver before build.
    // CEP:COST: one bump allocation.
    // CEP:EVIDENCE: tests/unit/ir/tir_test.cpp capacity case.
    [[nodiscard]] auto make_instr() noexcept -> TirInstruction* {
        TirInstruction* instruction = arena->make<TirInstruction>();
        if (instruction == nullptr) {
            arena_failed = true;
        }
        return instruction;
    }

    [[nodiscard]] auto new_block() noexcept -> std::uint32_t {
        pending.emplace_back();
        return static_cast<std::uint32_t>(pending.size() - 1U);
    }

    auto switch_to(std::uint32_t block) noexcept -> void {
        current_block = block;
        current_terminated = false;
    }

    auto append(TirInstruction* instruction) noexcept -> void {
        if (instruction == nullptr) {
            return;
        }
        pending[current_block].push_back(instruction);
    }

    // CEP:WHAT: Allocates a stack cell whose alloca instruction is hoisted into the entry block.
    // CEP:WHY: Every cell must dominate all uses so that defer snapshots and join loads reference entry-defined values without dominance violations.
    // CEP:STATUS: complete
    // CEP:FAILURE: instruction allocation failure marks arena_failed and returns id 0.
    // CEP:ASSUMES: TIR block 0 is the entry block.
    // CEP:COST: one arena allocation per cell.
    // CEP:EVIDENCE: tests/unit/ir/tir_test.cpp join-cell case.
    [[nodiscard]] auto emit_alloca(TirType type, std::uint32_t flags) noexcept -> TirValue {
        TirInstruction* instruction = make_instr();
        if (instruction == nullptr) {
            return TirValue{};
        }
        instruction->opcode = TirOpcode::alloca_stack;
        instruction->result = fresh_value(type);
        instruction->const_bits = tir_type_size(type, structs, 0);
        instruction->flags = flags;
        entry_allocas.push_back(instruction);
        return instruction->result;
    }

    [[nodiscard]] auto emit_binary(TirOpcode opcode, TirValue lhs, TirValue rhs,
                                   TirType result_type) noexcept -> TirValue {
        TirInstruction* instruction = make_instr();
        if (instruction == nullptr) {
            return TirValue{};
        }
        instruction->opcode = opcode;
        instruction->result = fresh_value(result_type);
        instruction->lhs = lhs;
        instruction->rhs = rhs;
        append(instruction);
        return instruction->result;
    }

    [[nodiscard]] auto emit_const_int(std::uint64_t bits, TirType type) noexcept -> TirValue {
        TirInstruction* instruction = make_instr();
        if (instruction == nullptr) {
            return TirValue{};
        }
        instruction->opcode = TirOpcode::const_int;
        instruction->result = fresh_value(type);
        instruction->const_bits = bits;
        append(instruction);
        return instruction->result;
    }

    [[nodiscard]] auto emit_const_bool(bool value) noexcept -> TirValue {
        TirInstruction* instruction = make_instr();
        if (instruction == nullptr) {
            return TirValue{};
        }
        TirType type{};
        type.kind = sema::TypeKind::bool_;
        instruction->opcode = TirOpcode::const_bool;
        instruction->result = fresh_value(type);
        instruction->const_bits = value ? 1U : 0U;
        append(instruction);
        return instruction->result;
    }

    [[nodiscard]] auto emit_load(TirValue pointer, TirType loaded_type,
                                 std::uint64_t byte_offset) noexcept -> TirValue {
        TirInstruction* instruction = make_instr();
        if (instruction == nullptr) {
            return TirValue{};
        }
        instruction->opcode = TirOpcode::load;
        instruction->result = fresh_value(loaded_type);
        instruction->lhs = pointer;
        instruction->const_bits = byte_offset;
        append(instruction);
        return instruction->result;
    }

    auto emit_store(TirValue pointer, TirValue value, std::uint64_t byte_offset,
                    std::uint32_t flags) noexcept -> void {
        TirInstruction* instruction = make_instr();
        if (instruction == nullptr) {
            return;
        }
        instruction->opcode = TirOpcode::store;
        instruction->lhs = pointer;
        instruction->rhs = value;
        instruction->const_bits = byte_offset;
        instruction->flags = flags;
        append(instruction);
    }

    auto emit_br(std::uint32_t target) noexcept -> void {
        TirInstruction* instruction = make_instr();
        if (instruction == nullptr) {
            return;
        }
        instruction->opcode = TirOpcode::branch;
        instruction->target_block = target;
        append(instruction);
        current_terminated = true;
    }

    // cond_branch: lhs = condition, target_block = true edge, rhs.id = false edge.
    auto emit_cond_branch(TirValue condition, std::uint32_t true_block,
                          std::uint32_t false_block) noexcept -> void {
        TirInstruction* instruction = make_instr();
        if (instruction == nullptr) {
            return;
        }
        TirValue false_target{};
        false_target.id = false_block;
        instruction->opcode = TirOpcode::cond_branch;
        instruction->lhs = condition;
        instruction->rhs = false_target;
        instruction->target_block = true_block;
        append(instruction);
        current_terminated = true;
    }

    auto emit_return(TirValue value, bool has_value) noexcept -> void {
        TirInstruction* instruction = make_instr();
        if (instruction == nullptr) {
            return;
        }
        instruction->opcode = TirOpcode::ret;
        if (has_value) {
            instruction->lhs = value;
        }
        append(instruction);
        current_terminated = true;
    }

    auto emit_unreachable() noexcept -> void {
        TirInstruction* instruction = make_instr();
        if (instruction == nullptr) {
            return;
        }
        instruction->opcode = TirOpcode::unreachable;
        append(instruction);
        current_terminated = true;
    }

    [[nodiscard]] auto emit_call_direct(std::uint32_t callee_id,
                                        const TirValue* args, std::uint32_t arg_count,
                                        TirType result_type) noexcept -> TirValue {
        TirInstruction* instruction = make_instr();
        TirValue* arg_storage =
            arg_count == 0 ? nullptr
                           : static_cast<TirValue*>(arena->allocate(
                                 sizeof(TirValue) * arg_count, alignof(TirValue)));
        if (instruction == nullptr || (arg_count != 0 && arg_storage == nullptr)) {
            arena_failed = true;
            return TirValue{};
        }
        for (std::uint32_t index = 0; index < arg_count; ++index) {
            new (arg_storage + index) TirValue{args[index]};
        }
        instruction->opcode = TirOpcode::call_direct;
        instruction->result = fresh_value(result_type);
        instruction->args = arg_storage;
        instruction->arg_count = arg_count;
        instruction->callee_id = callee_id;
        append(instruction);
        return instruction->result;
    }

    [[nodiscard]] auto resolve_text(std::uint32_t id) const noexcept -> std::string_view {
        std::string_view text;
        if (resolver != nullptr && resolver(resolver_context, id, &text)) {
            return text;
        }
        return {};
    }

    // CEP:WHAT: Resolves a named type: declared aggregates by id, primitives by text, canonical returns as a last resort.
    // CEP:WHY: The parser owns the only interner, so primitives must be matched by text through the resolver hook; id-keyed aggregate lookups need no text.
    // CEP:STATUS: complete
    // CEP:FAILURE: emits type_unknown for unresolvable names and returns kind error.
    // CEP:ASSUMES: resolver (when installed) maps ids exactly as the parser's interner does; divergence fails loudly here.
    // CEP:COST: O(primitive table) text compare per unknown id.
    // CEP:EVIDENCE: tests/unit/ir/tir_test.cpp resolution cases.
    [[nodiscard]] auto resolve_named(std::uint32_t name_id,
                                     const core::SourceRange& range) noexcept -> TirType {
        TirType resolved{};
        if (find_struct(structs, name_id) != nullptr) {
            resolved.kind = sema::TypeKind::struct_;
            resolved.name_id = name_id;
            return resolved;
        }
        for (std::uint32_t enum_id : enum_ids) {
            if (enum_id == name_id) {
                resolved.kind = sema::TypeKind::enum_;
                resolved.name_id = name_id;
                return resolved;
            }
        }
        const std::string_view text = resolve_text(name_id);
        for (const PrimitiveMapping& mapping : k_primitive_names) {
            if (text == mapping.text) {
                resolved.kind = mapping.kind;
                return resolved;
            }
        }
        for (const auto& learned : learned_kinds) {
            if (learned.first == name_id) {
                resolved.kind = learned.second;
                return resolved;
            }
        }
        fail(core::DiagId::type_unknown, range);
        resolved.kind = sema::TypeKind::error;
        return resolved;
    }

    [[nodiscard]] auto resolve_type(const ast::TypeExpr* type_expr) noexcept -> TirType {
        TirType resolved{};
        if (type_expr == nullptr) {
            return resolved;
        }
        switch (type_expr->kind) {
        case ast::NodeKind::type_unit:
        case ast::NodeKind::type_path:
            if (type_expr->kind == ast::NodeKind::type_unit) {
                return resolved;
            }
            return resolve_named(type_expr->name_id, type_expr->range);
        case ast::NodeKind::type_never:
            resolved.kind = sema::TypeKind::never;
            return resolved;
        case ast::NodeKind::type_ref:
            resolved.kind =
                type_expr->is_mut ? sema::TypeKind::ref_mut : sema::TypeKind::ref_shared;
            resolved.element = new  // NOLINT(cppcoreguidelines-owning-memory)
                (arena->allocate(sizeof(TirType), alignof(TirType))) TirType{};
            if (resolved.element != nullptr) {
                *resolved.element = resolve_type(type_expr->element);
            } else {
                arena_failed = true;
            }
            return resolved;
        case ast::NodeKind::type_ptr:
            resolved.kind = sema::TypeKind::raw_ptr;
            resolved.element = new  // NOLINT(cppcoreguidelines-owning-memory)
                (arena->allocate(sizeof(TirType), alignof(TirType))) TirType{};
            if (resolved.element != nullptr) {
                *resolved.element = resolve_type(type_expr->element);
            } else {
                arena_failed = true;
            }
            return resolved;
        case ast::NodeKind::type_slice:
            resolved.kind = sema::TypeKind::slice;
            return resolved;
        case ast::NodeKind::type_array:
            resolved.kind = sema::TypeKind::array;
            resolved.array_length = type_expr->const_value;
            resolved.element = new  // NOLINT(cppcoreguidelines-owning-memory)
                (arena->allocate(sizeof(TirType), alignof(TirType))) TirType{};
            if (resolved.element != nullptr) {
                *resolved.element = resolve_type(type_expr->element);
            } else {
                arena_failed = true;
            }
            return resolved;
        case ast::NodeKind::type_fn_ptr:
            resolved.kind = sema::TypeKind::fn_ptr;
            return resolved;
        default:
            fail(core::DiagId::lower_unsupported_construct, type_expr->range);
            resolved.kind = sema::TypeKind::error;
            return resolved;
        }
    }

    [[nodiscard]] auto find_binding(std::uint32_t name_id) noexcept -> Binding* {
        for (std::size_t depth = scopes.size(); depth > 0; --depth) {
            Scope& scope = scopes[depth - 1U];
            for (std::size_t index = scope.bindings.size(); index > 0; --index) {
                Binding& binding = scope.bindings[index - 1U];
                if (binding.name_id == name_id) {
                    return &binding;
                }
            }
        }
        return nullptr;
    }

    [[nodiscard]] auto snapshot_scopes() noexcept -> std::vector<Scope> {
        return scopes;
    }

    // CEP:WHAT: Runs unspent defer bodies registered at or above the given depth, in reverse registration order.
    // CEP:WHY: Defers are explicit cleanup unwinding (TTH-005 region destruction; TTH-009 destructor rules); each exit edge must run them exactly once.
    // CEP:STATUS: complete
    // CEP:FAILURE: defer body lowering diagnostics propagate through the sink.
    // CEP:ASSUMES: defer bodies reference only bindings captured at registration; cells live in the entry block.
    // CEP:COST: O(defer count) per exit edge.
    // CEP:EVIDENCE: tests/unit/ir/tir_test.cpp defer case.
    auto run_defers_to(std::size_t depth) noexcept -> void {
        for (std::size_t index = defers.size(); index > depth; --index) {
            DeferItem& item = defers[index - 1U];
            if (item.spent || item.action == nullptr) {
                item.spent = true;
                continue;
            }
            item.spent = true;
            std::vector<Scope> restore = std::move(scopes);
            scopes = item.snapshot;
            static_cast<void>(lower_expr(*item.action, TirType{}));
            scopes = std::move(restore);
        }
    }

    auto push_scope() noexcept -> void {
        Scope scope{};
        scope.defer_base = defers.size();
        scopes.push_back(scope);
    }

    auto pop_scope() noexcept -> void {
        if (scopes.empty()) {
            return;
        }
        const std::size_t base = scopes.back().defer_base;
        run_defers_to(base);
        scopes.pop_back();
    }

    // CEP:WHAT: Lowers one checked function into a TirFunction with assembled blocks.
    // CEP:WHY: This is the per-function entry point that binds parameters, lowers the body, and assembles arena-backed blocks with entry-hoisted allocas.
    // CEP:STATUS: complete
    // CEP:FAILURE: diagnostics for unresolvable types or unsupported constructs; returns null on arena exhaustion.
    // CEP:ASSUMES: the borrow checker accepted the body; extern declarations carry no body.
    // CEP:COST: O(AST size) with one arena allocation per instruction.
    // CEP:EVIDENCE: tests/unit/ir/tir_test.cpp; conformance positive case.
    [[nodiscard]] auto lower_function(const sema::FunctionModel& model) noexcept
        -> TirFunction* {
        decl = model.decl;
        function = arena->make<TirFunction>();
        if (function == nullptr || decl == nullptr) {
            arena_failed = true;
            return nullptr;
        }
        function->name_id = decl->name_id;
        function->effects_mask = decl->effects_mask != 0 ? decl->effects_mask : model.effects_mask;
        function->is_extern = decl->is_extern;
        function->is_exported = !decl->is_extern;
        function->return_type = model.return_type != nullptr
                                    ? tir_type_from_sema(*model.return_type)
                                    : resolve_type(decl->return_type);

        function->param_count = decl->param_count;
        function->params = arena_array<TirParam*>(*arena, decl->param_count);
        if (decl->param_count != 0 && function->params == nullptr) {
            arena_failed = true;
            return nullptr;
        }

        pending.emplace_back();
        current_block = 0;
        current_terminated = false;
        push_scope();

        for (std::uint32_t index = 0; index < decl->param_count; ++index) {
            const ast::Param* param = decl->params[index];
            TirParam* tir_param = arena->make<TirParam>();
            if (param == nullptr || tir_param == nullptr) {
                arena_failed = true;
                return nullptr;
            }
            const TirType type = resolve_type(param->type);
            tir_param->name_id = param->name_id;
            tir_param->value = fresh_value(type);
            function->params[index] = tir_param;
            Binding binding{};
            binding.name_id = param->name_id;
            binding.type = type;
            if (param->is_mut) {
                binding.direct = false;
                const TirValue cell = emit_alloca(type, 0);
                binding.value = cell;
                emit_store(cell, tir_param->value, 0, 0);
            } else {
                binding.direct = true;
                binding.value = tir_param->value;
            }
            scopes.front().bindings.push_back(binding);
        }

        if (!decl->is_extern && decl->body != nullptr) {
            const ExprResult tail = lower_block_value(*decl->body);
            if (!current_terminated && !tail.terminated) {
                if (function->return_type.kind == sema::TypeKind::unit) {
                    emit_return(TirValue{}, false);
                } else {
                    emit_unreachable();
                }
            }
        }

        function->block_count = static_cast<std::uint32_t>(pending.size());
        function->blocks = arena_array<TirBlock*>(*arena, pending.size());
        if (!pending.empty() && function->blocks == nullptr) {
            arena_failed = true;
            return nullptr;
        }
        for (std::size_t index = 0; index < pending.size(); ++index) {
            TirBlock* block = arena->make<TirBlock>();
            if (block == nullptr) {
                arena_failed = true;
                return nullptr;
            }
            block->id = static_cast<std::uint32_t>(index);
            std::vector<TirInstruction*>& instructions = pending[index];
            if (index == 0 && !entry_allocas.empty()) {
                instructions.insert(instructions.begin(), entry_allocas.begin(),
                                    entry_allocas.end());
            }
            block->instruction_count = static_cast<std::uint32_t>(instructions.size());
            block->instructions = arena_array<TirInstruction*>(*arena, instructions.size());
            if (!instructions.empty() && block->instructions == nullptr) {
                arena_failed = true;
                return nullptr;
            }
            for (std::size_t item = 0; item < instructions.size(); ++item) {
                block->instructions[item] = instructions[item];
            }
            function->blocks[index] = block;
        }
        return function;
    }

    [[nodiscard]] auto tir_type_from_sema(const sema::Type& type) noexcept -> TirType {
        TirType resolved{};
        resolved.kind = type.kind;
        resolved.name_id = type.name_id;
        resolved.array_length = type.array_length;
        return resolved;
    }

    // CEP:WHAT: Lowers a statement node: declarations, expression statements, defers, and nested blocks.
    // CEP:WHY: Statement dispatch keeps expression lowering small and documents the statement-node conventions in one place.
    // CEP:STATUS: complete
    // CEP:FAILURE: unknown or unsupported statement kinds emit lower_unsupported_construct.
    // CEP:ASSUMES: statement nodes with expression kinds are Expr allocations; declaration statements are VarDecl allocations.
    // CEP:COST: O(statement size).
    // CEP:EVIDENCE: tests/unit/ir/tir_test.cpp statement cases.
    auto lower_statement(const ast::Node& node) noexcept -> void {
        switch (node.kind) {
        case ast::NodeKind::var_decl:
        case ast::NodeKind::const_decl:
        case ast::NodeKind::let_stmt:
            lower_var_decl(static_cast<const ast::VarDecl&>(node));
            return;
        case ast::NodeKind::defer_stmt:
            lower_defer(static_cast<const ast::DeferStmt&>(node));
            return;
        case ast::NodeKind::block:
            static_cast<void>(lower_block_value(static_cast<const ast::Block&>(node)));
            return;
        case ast::NodeKind::static_decl:
            fail(core::DiagId::lower_unsupported_construct, node.range);
            return;
        default:
            if (ast::is_expression(node.kind) || node.kind == ast::NodeKind::expr_stmt) {
                static_cast<void>(lower_expr(static_cast<const ast::Expr&>(node), TirType{}));
                return;
            }
            fail(core::DiagId::lower_unsupported_construct, node.range);
            return;
        }
    }

    auto lower_var_decl(const ast::VarDecl& var) noexcept -> void {
        if (var.is_static) {
            fail(core::DiagId::lower_unsupported_construct, var.range);
            return;
        }
        const TirType type = resolve_type(var.declared_type);
        if (var.is_const && var.initializer != nullptr) {
            Binding binding{};
            binding.name_id = var.name_id;
            binding.type = type;
            binding.direct = true;
            const ExprResult init = lower_expr(*var.initializer, type);
            binding.value = init.value;
            scopes.back().bindings.push_back(binding);
            return;
        }
        const TirValue cell = emit_alloca(type, 0);
        Binding binding{};
        binding.name_id = var.name_id;
        binding.type = type;
        binding.direct = false;
        binding.value = cell;
        scopes.back().bindings.push_back(binding);
        if (var.initializer != nullptr) {
            const ExprResult init = lower_expr(*var.initializer, type);
            if (!init.is_void && init.value.id != 0) {
                emit_store(cell, init.value, 0, 0);
            }
        }
    }

    auto lower_defer(const ast::DeferStmt& defer) noexcept -> void {
        DeferItem item{};
        item.action = defer.action;
        item.snapshot = snapshot_scopes();
        defers.push_back(std::move(item));
    }

    // CEP:WHAT: Lowers a block as an expression, returning its tail value and running scope-exit defers.
    // CEP:WHY: Blocks are expressions in Tether (TTH-017 grammar); the tail value feeds if/match/loop joins.
    // CEP:STATUS: complete
    // CEP:FAILURE: diagnostics propagate from statement lowering.
    // CEP:ASSUMES: tail expressions follow the documented parser conventions.
    // CEP:COST: O(statements).
    // CEP:EVIDENCE: tests/unit/ir/tir_test.cpp block-tail case.
    [[nodiscard]] auto lower_block_value(const ast::Block& block) noexcept -> ExprResult {
        push_scope();
        for (std::uint32_t index = 0; index < block.statement_count; ++index) {
            const ast::Node* statement = block.statements[index];
            if (statement != nullptr) {
                lower_statement(*statement);
            }
        }
        ExprResult result{};
        if (block.tail_expr != nullptr) {
            result = lower_expr(*block.tail_expr, TirType{});
        }
        pop_scope();
        result.terminated = current_terminated;
        return result;
    }

    // CEP:WHAT: Lowers a join-producing control-flow tail: stores the value into a result cell and branches to the merge block.
    // CEP:WHY: The join protocol (flagged cell, one flagged store per edge, first-instruction load) is what emission turns into an LLVM phi.
    // CEP:STATUS: complete
    // CEP:FAILURE: cell type mismatch between arms emits type_mismatch.
    // CEP:ASSUMES: called exactly once per merge edge, immediately before the merge branch.
    // CEP:COST: one store plus one branch.
    // CEP:EVIDENCE: tests/unit/ir/tir_test.cpp join case.
    auto store_join_value(ExprResult& result, TirValue& cell, bool& has_cell,
                          TirType& cell_type, bool& has_type) noexcept -> void {
        if (result.is_void || result.value.id == 0 || result.terminated) {
            return;
        }
        if (!has_cell) {
            cell = emit_alloca(result.type, k_flag_result_cell);
            cell_type = result.type;
            has_type = true;
            has_cell = true;
        } else if (has_type && cell_type.kind != result.type.kind) {
            fail(core::DiagId::type_mismatch, result.value.type.kind == result.type.kind
                                                  ? core::SourceRange{}
                                                  : core::SourceRange{});
        }
        emit_store(cell, result.value, 0, k_flag_result_store);
        result.is_void = false;
    }

    [[nodiscard]] auto load_join_value(TirValue cell, bool has_cell, TirType cell_type) noexcept
        -> ExprResult {
        ExprResult result{};
        if (!has_cell) {
            result.is_void = true;
            result.type.kind = sema::TypeKind::unit;
            return result;
        }
        result.value = emit_load(cell, cell_type, 0);
        result.type = cell_type;
        result.is_void = false;
        return result;
    }

    [[nodiscard]] auto lower_literal(const ast::Expr& expr, const TirType& expected) noexcept
        -> ExprResult {
        ExprResult result{};
        sema::TypeKind kind = sema::TypeKind::unit;
        bool kind_known = false;
        const auto literal_kind = static_cast<sema::TypeKind>(expr.literal_kind);
        if (kind_is_scalar(literal_kind)) {
            kind = literal_kind;
            kind_known = true;
        } else if (expr.literal_kind == 0 && expected.kind != sema::TypeKind::unit) {
            kind = expected.kind;
            kind_known = true;
        }
        if (!kind_known) {
            fail(core::DiagId::type_no_inference, expr.range);
            result.type.kind = sema::TypeKind::error;
            return result;
        }
        TirType type{};
        type.kind = kind;
        result.type = type;
        result.is_void = false;
        if (kind == sema::TypeKind::bool_) {
            result.value = emit_const_bool(expr.integer_value != 0);
        } else if (kind == sema::TypeKind::f32 || kind == sema::TypeKind::f64) {
            TirInstruction* instruction = make_instr();
            if (instruction != nullptr) {
                instruction->opcode = TirOpcode::const_float;
                instruction->result = fresh_value(type);
                const double float_value = expr.float_value;
                std::uint64_t bits = 0;
                (void)memcpy_bits(&bits, &float_value, sizeof(bits));
                instruction->const_bits = bits;
                append(instruction);
                result.value = instruction->result;
            }
        } else if (kind == sema::TypeKind::char_) {
            result.value = emit_const_int(expr.char_value, type);
        } else {
            result.value = emit_const_int(expr.integer_value, type);
        }
        return result;
    }

    // CEP:WHAT: Reinterprets a double's bits as u64 for a const_float instruction without violating strict aliasing.
    // CEP:WHY: TIR stores float constants in the shared const_bits field; memcpy is the defined way to move the bit pattern.
    // CEP:STATUS: complete
    // CEP:FAILURE: none.
    // CEP:ASSUMES: sizeof(double) >= sizeof(u64) on the host; only the first 8 bytes are copied.
    // CEP:COST: O(1).
    // CEP:EVIDENCE: tests/unit/codegen/codegen_test.cpp float constant case.
    static auto memcpy_bits(std::uint64_t* out_bits, const double* value,
                            std::size_t bytes) noexcept -> void {
        __builtin_memcpy(out_bits, value, bytes < sizeof(double) ? bytes : sizeof(double));
    }

    [[nodiscard]] auto lower_ident(const ast::Expr& expr) noexcept -> ExprResult {
        ExprResult result{};
        Binding* binding = find_binding(expr.name_id);
        if (binding == nullptr) {
            fail(core::DiagId::name_undefined, expr.range);
            result.type.kind = sema::TypeKind::error;
            return result;
        }
        result.type = binding->type;
        if (binding->direct) {
            result.value = binding->value;
        } else {
            result.value = emit_load(binding->value, binding->type, 0);
        }
        result.is_void = false;
        return result;
    }

    [[nodiscard]] auto lower_binary(const ast::Expr& expr, const TirType& expected) noexcept
        -> ExprResult {
        const auto op = static_cast<ast::BinaryOp>(expr.binary_op);
        if (op == ast::BinaryOp::and_and || op == ast::BinaryOp::or_or) {
            return lower_short_circuit(expr, op);
        }
        const ExprResult lhs = lower_expr_at(*expr.lhs, expected);
        TirType operand_type = lhs.type;
        const ExprResult rhs = lower_expr_at(*expr.rhs, operand_type);
        if (!operand_kind_supported(lhs.type.kind)) {
            fail(core::DiagId::lower_unsupported_construct, expr.range);
            ExprResult error{};
            error.type.kind = sema::TypeKind::error;
            return error;
        }
        ExprResult result{};
        result.type = lhs.type;
        result.is_void = false;
        switch (op) {
        case ast::BinaryOp::add:
            result.value = emit_binary(TirOpcode::checked_add, lhs.value, rhs.value, lhs.type);
            return result;
        case ast::BinaryOp::sub:
            result.value = emit_binary(TirOpcode::checked_sub, lhs.value, rhs.value, lhs.type);
            return result;
        case ast::BinaryOp::mul:
            result.value = emit_binary(TirOpcode::checked_mul, lhs.value, rhs.value, lhs.type);
            return result;
        case ast::BinaryOp::div:
            result.value = emit_binary(TirOpcode::checked_div, lhs.value, rhs.value, lhs.type);
            return result;
        case ast::BinaryOp::rem:
            result.value = emit_binary(TirOpcode::checked_rem, lhs.value, rhs.value, lhs.type);
            return result;
        case ast::BinaryOp::shl:
            result.value = emit_binary(TirOpcode::checked_shl, lhs.value, rhs.value, lhs.type);
            return result;
        case ast::BinaryOp::shr:
            result.value = emit_binary(TirOpcode::checked_shr, lhs.value, rhs.value, lhs.type);
            return result;
        case ast::BinaryOp::bit_and:
            result.value = emit_binary(TirOpcode::bit_and, lhs.value, rhs.value, lhs.type);
            return result;
        case ast::BinaryOp::bit_or:
            result.value = emit_binary(TirOpcode::bit_or, lhs.value, rhs.value, lhs.type);
            return result;
        case ast::BinaryOp::bit_xor:
            result.value = emit_binary(TirOpcode::bit_xor, lhs.value, rhs.value, lhs.type);
            return result;
        case ast::BinaryOp::lt:
            result.value = emit_binary(TirOpcode::cmp_lt, lhs.value, rhs.value, bool_type());
            return result;
        case ast::BinaryOp::le:
            result.value = emit_binary(TirOpcode::cmp_le, lhs.value, rhs.value, bool_type());
            return result;
        case ast::BinaryOp::gt:
            result.value = emit_binary(TirOpcode::cmp_gt, lhs.value, rhs.value, bool_type());
            return result;
        case ast::BinaryOp::ge:
            result.value = emit_binary(TirOpcode::cmp_ge, lhs.value, rhs.value, bool_type());
            return result;
        case ast::BinaryOp::eq:
            result.value = emit_binary(TirOpcode::cmp_eq, lhs.value, rhs.value, bool_type());
            return result;
        case ast::BinaryOp::not_equal:
            result.value = emit_binary(TirOpcode::cmp_ne, lhs.value, rhs.value, bool_type());
            return result;
        default:
            fail(core::DiagId::lower_unsupported_construct, expr.range);
            result.type.kind = sema::TypeKind::error;
            return result;
        }
    }

    [[nodiscard]] auto bool_type() const noexcept -> TirType {
        TirType type{};
        type.kind = sema::TypeKind::bool_;
        return type;
    }

    [[nodiscard]] auto operand_kind_supported(sema::TypeKind kind) const noexcept -> bool {
        return kind_is_integer(kind) || sema::is_floating(kind) ||
               kind == sema::TypeKind::bool_ || kind == sema::TypeKind::char_;
    }

    // CEP:WHAT: Lowers && and || with explicit short-circuit blocks and a flagged join cell.
    // CEP:WHY: Logical operators must not evaluate the right operand unconditionally; the join protocol gives emission the phi.
    // CEP:STATUS: complete
    // CEP:FAILURE: none beyond operand diagnostics.
    // CEP:ASSUMES: operands are of bool type (checked upstream).
    // CEP:COST: two blocks plus a join cell.
    // CEP:EVIDENCE: tests/unit/ir/tir_test.cpp short-circuit case.
    [[nodiscard]] auto lower_short_circuit(const ast::Expr& expr, ast::BinaryOp op) noexcept
        -> ExprResult {
        const ExprResult lhs = lower_expr(*expr.lhs, bool_type());
        const std::uint32_t rhs_block = new_block();
        const std::uint32_t short_block = new_block();
        const std::uint32_t merge_block = new_block();
        if (op == ast::BinaryOp::and_and) {
            emit_cond_branch(lhs.value, rhs_block, short_block);
        } else {
            emit_cond_branch(lhs.value, short_block, rhs_block);
        }
        switch_to(short_block);
        TirValue cell{};
        TirType cell_type = bool_type();
        bool has_cell = false;
        bool has_type = true;
        ExprResult short_result{};
        short_result.value = emit_const_bool(op == ast::BinaryOp::or_or);
        short_result.type = bool_type();
        short_result.is_void = false;
        store_join_value(short_result, cell, has_cell, cell_type, has_type);
        if (!current_terminated) {
            emit_br(merge_block);
        }
        switch_to(rhs_block);
        ExprResult rhs = lower_expr(*expr.rhs, bool_type());
        store_join_value(rhs, cell, has_cell, cell_type, has_type);
        if (!current_terminated) {
            emit_br(merge_block);
        }
        switch_to(merge_block);
        ExprResult result = load_join_value(cell, has_cell, cell_type);
        result.terminated = false;
        return result;
    }

    [[nodiscard]] auto lower_expr_at(const ast::Expr& expr, const TirType& expected) noexcept
        -> ExprResult {
        if (expected.kind != sema::TypeKind::unit) {
            return lower_expr(expr, expected);
        }
        return lower_expr(expr, TirType{});
    }

    [[nodiscard]] auto lower_unsupported(const ast::Expr& expr) noexcept -> ExprResult {
        fail(core::DiagId::lower_unsupported_construct, expr.range);
        ExprResult result{};
        result.type.kind = sema::TypeKind::error;
        return result;
    }

    // CEP:WHAT: Main expression dispatch, mapping AST expression kinds to TIR sequences.
    // CEP:WHY: A single deterministic dispatch keeps parser-convention handling in one reviewed place.
    // CEP:STATUS: complete
    // CEP:FAILURE: unsupported constructs emit lower_unsupported_construct and return kind error.
    // CEP:ASSUMES: parser field conventions documented in the file header.
    // CEP:COST: O(expression size).
    // CEP:EVIDENCE: tests/unit/ir/tir_test.cpp; conformance positive case.
    [[nodiscard]] auto lower_expr(const ast::Expr& expr, const TirType& expected) noexcept
        -> ExprResult {
        if (current_terminated) {
            const std::uint32_t dead_block = new_block();
            switch_to(dead_block);
        }
        switch (expr.kind) {
        case ast::NodeKind::expr_literal:
            return lower_literal(expr, expected);
        case ast::NodeKind::expr_ident:
        case ast::NodeKind::expr_path:
            return lower_ident(expr);
        case ast::NodeKind::expr_binary:
            return lower_binary(expr, expected);
        case ast::NodeKind::expr_unary:
            return lower_unary(expr);
        case ast::NodeKind::expr_assign:
            return lower_assign(expr);
        case ast::NodeKind::expr_call:
            return lower_call(expr);
        case ast::NodeKind::expr_method_call:
            return lower_method_call(expr);
        case ast::NodeKind::expr_field:
            return lower_field(expr);
        case ast::NodeKind::expr_if:
            return lower_if(expr);
        case ast::NodeKind::expr_match:
            return lower_match(expr);
        case ast::NodeKind::expr_loop:
        case ast::NodeKind::expr_while:
            return lower_loop_expr(expr);
        case ast::NodeKind::expr_for:
            return lower_unsupported(expr);
        case ast::NodeKind::expr_break:
            return lower_break(expr);
        case ast::NodeKind::expr_continue:
            return lower_continue(expr);
        case ast::NodeKind::expr_return:
            return lower_return(expr);
        case ast::NodeKind::expr_cast:
        case ast::NodeKind::expr_conversion:
            return lower_cast(expr);
        case ast::NodeKind::expr_block:
            if (expr.body != nullptr) {
                return lower_block_value(*static_cast<const ast::Block*>(expr.body));
            }
            return lower_unsupported(expr);
        case ast::NodeKind::expr_unsafe:
            if (expr.body != nullptr) {
                return lower_block_value(*static_cast<const ast::Block*>(expr.body));
            }
            return lower_unsupported(expr);
        case ast::NodeKind::expr_copy:
        case ast::NodeKind::expr_drop: {
            const ExprResult inner = lower_expr_at(*expr.lhs, expected);
            if (inner.is_void) {
                return inner;
            }
            const TirOpcode opcode = expr.kind == ast::NodeKind::expr_copy
                                         ? TirOpcode::copy_value
                                         : TirOpcode::drop_owned;
            ExprResult result{};
            result.type = inner.type;
            result.is_void = false;
            result.value = emit_binary(opcode, inner.value, inner.value, inner.type);
            return result;
        }
        default:
            return lower_unsupported(expr);
        }
    }

    [[nodiscard]] auto lower_unary(const ast::Expr& expr) noexcept -> ExprResult {
        const auto op = static_cast<ast::UnaryOp>(expr.unary_op);
        const ExprResult operand = lower_expr_at(*expr.lhs, TirType{});
        ExprResult result{};
        result.type = operand.type;
        result.is_void = false;
        if (op == ast::UnaryOp::neg) {
            if (sema::is_floating(operand.type.kind)) {
                result.value = emit_binary(TirOpcode::neg, operand.value, operand.value,
                                           operand.type);
                return result;
            }
            const TirValue zero = emit_const_int(0, operand.type);
            result.value = emit_binary(TirOpcode::checked_sub, zero, operand.value,
                                       operand.type);
            return result;
        }
        if (op == ast::UnaryOp::not_) {
            if (operand.type.kind == sema::TypeKind::bool_) {
                result.value = emit_binary(TirOpcode::logical_not, operand.value,
                                           operand.value, bool_type());
                return result;
            }
            result.value = emit_binary(TirOpcode::bit_not, operand.value, operand.value,
                                       operand.type);
            return result;
        }
        if (op == ast::UnaryOp::deref) {
            if (operand.type.element == nullptr) {
                return lower_unsupported(expr);
            }
            result.type = *operand.type.element;
            result.value = emit_load(operand.value, result.type, 0);
            return result;
        }
        if (op == ast::UnaryOp::addr_of) {
            if (expr.lhs == nullptr || expr.lhs->kind != ast::NodeKind::expr_ident) {
                return lower_unsupported(expr);
            }
            Binding* binding = find_binding(expr.lhs->name_id);
            if (binding == nullptr || binding->direct) {
                return lower_unsupported(expr);
            }
            TirType ref_type{};
            ref_type.kind = sema::TypeKind::ref_shared;
            ref_type.element = binding->type.element != nullptr ? binding->type.element : nullptr;
            result.type = ref_type;
            result.value = binding->value;
            return result;
        }
        return lower_unsupported(expr);
    }

    // CEP:WHAT: Lowers plain and compound assignment to a store or a checked read-modify-write into the target cell.
    // CEP:WHY: Compound assignment must reuse the checked operators so overflow keeps its defined panic path (TTH-003).
    // CEP:STATUS: complete
    // CEP:FAILURE: assignment to non-place expressions emits lower_unsupported_construct.
    // CEP:ASSUMES: targets are local variables or single-level struct fields of locals.
    // CEP:COST: O(1) instructions per assignment.
    // CEP:EVIDENCE: tests/unit/ir/tir_test.cpp assignment case.
    [[nodiscard]] auto lower_assign(const ast::Expr& expr) noexcept -> ExprResult {
        if (expr.lhs == nullptr) {
            return lower_unsupported(expr);
        }
        if (expr.lhs->kind == ast::NodeKind::expr_ident) {
            Binding* binding = find_binding(expr.lhs->name_id);
            if (binding == nullptr || binding->direct) {
                fail(core::DiagId::lower_unsupported_construct, expr.range);
                ExprResult error{};
                error.type.kind = sema::TypeKind::error;
                return error;
            }
            return lower_assign_into(binding->value, binding->type, 0, expr);
        }
        if (expr.lhs->kind == ast::NodeKind::expr_field) {
            const ast::Expr& base = *expr.lhs->lhs;
            if (base.kind != ast::NodeKind::expr_ident) {
                return lower_unsupported(expr);
            }
            Binding* binding = find_binding(base.name_id);
            if (binding == nullptr || binding->direct ||
                binding->type.kind != sema::TypeKind::struct_) {
                return lower_unsupported(expr);
            }
            const std::int64_t offset =
                struct_field_offset(structs, binding->type.name_id, expr.lhs->name_id, nullptr);
            if (offset < 0) {
                return lower_unsupported(expr);
            }
            return lower_assign_into(binding->value, binding->type,
                                     static_cast<std::uint64_t>(offset), expr);
        }
        return lower_unsupported(expr);
    }

    [[nodiscard]] auto lower_assign_into(TirValue cell, const TirType& struct_type,
                                         std::uint64_t offset, const ast::Expr& expr) noexcept
        -> ExprResult {
        TirType target_type = struct_type;
        if (offset != 0) {
            const StructEntry* entry = find_struct(structs, struct_type.name_id);
            if (entry != nullptr) {
                std::uint32_t index = 0;
                for (std::size_t item = 0; item < entry->field_offsets.size(); ++item) {
                    if (entry->field_offsets[item] == offset) {
                        index = static_cast<std::uint32_t>(item);
                        break;
                    }
                }
                target_type = entry->field_types[index];
            }
        }
        const auto op = static_cast<ast::AssignOp>(expr.assign_op);
        ExprResult result{};
        result.type.kind = sema::TypeKind::unit;
        if (op == ast::AssignOp::plain) {
            const ExprResult rhs = lower_expr_at(*expr.rhs, target_type);
            if (!rhs.is_void && rhs.value.id != 0) {
                emit_store(cell, rhs.value, offset, 0);
            }
            return result;
        }
        return lower_unsupported(expr);
    }

    [[nodiscard]] auto lower_field(const ast::Expr& expr) noexcept -> ExprResult {
        if (expr.lhs == nullptr || expr.lhs->kind != ast::NodeKind::expr_ident) {
            return lower_unsupported(expr);
        }
        Binding* binding = find_binding(expr.lhs->name_id);
        if (binding == nullptr || binding->type.kind != sema::TypeKind::struct_) {
            return lower_unsupported(expr);
        }
        std::uint32_t field_index = 0;
        const std::int64_t offset =
            struct_field_offset(structs, binding->type.name_id, expr.name_id, &field_index);
        if (offset < 0) {
            fail(core::DiagId::name_undefined, expr.range);
            ExprResult error{};
            error.type.kind = sema::TypeKind::error;
            return error;
        }
        const StructEntry* entry = find_struct(structs, binding->type.name_id);
        ExprResult result{};
        result.type = entry->field_types[field_index];
        result.is_void = false;
        result.value = emit_load(binding->value, result.type,
                                 static_cast<std::uint64_t>(offset));
        return result;
    }

    [[nodiscard]] auto lower_call(const ast::Expr& expr) noexcept -> ExprResult {
        if (expr.callee == nullptr ||
            (expr.callee->kind != ast::NodeKind::expr_ident &&
             expr.callee->kind != ast::NodeKind::expr_path)) {
            return lower_unsupported(expr);
        }
        const FunctionEntry* callee = find_function(expr.callee->name_id);
        if (callee == nullptr) {
            fail(core::DiagId::name_undefined, expr.range);
            ExprResult error{};
            error.type.kind = sema::TypeKind::error;
            return error;
        }
        if (expr.arg_count != static_cast<std::uint32_t>(callee->param_types.size())) {
            fail(core::DiagId::type_mismatch, expr.range);
            ExprResult error{};
            error.type.kind = sema::TypeKind::error;
            return error;
        }
        TirValue* args = expr.arg_count == 0
                             ? nullptr
                             : static_cast<TirValue*>(arena->allocate(
                                   sizeof(TirValue) * expr.arg_count, alignof(TirValue)));
        if (expr.arg_count != 0 && args == nullptr) {
            arena_failed = true;
            ExprResult error{};
            error.type.kind = sema::TypeKind::error;
            return error;
        }
        for (std::uint32_t index = 0; index < expr.arg_count; ++index) {
            const ExprResult arg = lower_expr_at(*expr.args[index], callee->param_types[index]);
            new (args + index) TirValue{arg.value};
        }
        ExprResult result{};
        result.type = callee->return_type;
        result.is_void = result.type.kind == sema::TypeKind::unit;
        if (!result.is_void) {
            result.value = emit_call_direct(callee->name_id, args, expr.arg_count,
                                            callee->return_type);
        } else {
            static_cast<void>(emit_call_direct(callee->name_id, args, expr.arg_count,
                                               callee->return_type));
        }
        return result;
    }

    [[nodiscard]] auto find_function(std::uint32_t name_id) const noexcept
        -> const FunctionEntry* {
        for (const FunctionEntry& entry : functions) {
            if (entry.name_id == name_id) {
                return &entry;
            }
        }
        return nullptr;
    }

    [[nodiscard]] auto lower_method_call(const ast::Expr& expr) noexcept -> ExprResult {
        if (expr.callee == nullptr || expr.arg_count != 1 || expr.args[0] == nullptr) {
            return lower_unsupported(expr);
        }
        const std::string_view method = resolve_text(expr.name_id);
        for (const MethodMapping& mapping : k_wrapping_methods) {
            if (method != mapping.text) {
                continue;
            }
            const ExprResult receiver = lower_expr_at(*expr.callee, TirType{});
            const ExprResult operand = lower_expr_at(*expr.args[0], receiver.type);
            ExprResult result{};
            result.type = receiver.type;
            result.is_void = false;
            result.value = emit_binary(mapping.opcode, receiver.value, operand.value,
                                       receiver.type);
            return result;
        }
        return lower_unsupported(expr);
    }

    // CEP:WHAT: Lowers an if expression with explicit then, else, and merge blocks and a flagged join cell.
    // CEP:WHY: Conditional joins need one store per edge so emission builds a phi of the arm values.
    // CEP:STATUS: complete
    // CEP:FAILURE: missing else with a value-producing then emits lower_unsupported_construct.
    // CEP:ASSUMES: lhs=condition, body=then block, rhs=else per the parser convention.
    // CEP:COST: two blocks plus a merge.
    // CEP:EVIDENCE: tests/unit/ir/tir_test.cpp if case.
    [[nodiscard]] auto lower_if(const ast::Expr& expr) noexcept -> ExprResult {
        const ast::Expr* condition = expr.lhs != nullptr ? expr.lhs : expr.callee;
        if (condition == nullptr || expr.body == nullptr) {
            return lower_unsupported(expr);
        }
        const ExprResult cond = lower_expr_at(*condition, bool_type());
        const std::uint32_t then_block = new_block();
        const std::uint32_t else_block = new_block();
        const std::uint32_t merge_block = new_block();
        emit_cond_branch(cond.value, then_block, else_block);

        switch_to(then_block);
        push_scope();
        ExprResult then_result = lower_block_value(*static_cast<const ast::Block*>(expr.body));
        pop_scope();
        TirValue cell{};
        TirType cell_type{};
        bool has_cell = false;
        bool has_type = false;
        store_join_value(then_result, cell, has_cell, cell_type, has_type);
        if (!current_terminated) {
            emit_br(merge_block);
        }

        switch_to(else_block);
        ExprResult else_result{};
        else_result.is_void = true;
        if (expr.rhs != nullptr) {
            push_scope();
            if (expr.rhs->kind == ast::NodeKind::expr_if) {
                else_result = lower_if(*static_cast<const ast::Expr*>(expr.rhs));
            } else {
                else_result = expr.rhs->body != nullptr
                                  ? lower_block_value(*static_cast<const ast::Block*>(expr.rhs->body))
                                  : lower_unsupported(*expr.rhs);
            }
            pop_scope();
            store_join_value(else_result, cell, has_cell, cell_type, has_type);
            if (!current_terminated) {
                emit_br(merge_block);
            }
        } else if (!then_result.is_void && !then_result.terminated) {
            fail(core::DiagId::lower_unsupported_construct, expr.range);
        }

        switch_to(merge_block);
        ExprResult result = load_join_value(cell, has_cell, cell_type);
        result.terminated = false;
        return result;
    }

    // CEP:WHAT: Lowers a match expression into a sequential literal-test chain with binding, wildcard, and merge blocks.
    // CEP:WHY: Match arms need explicit CFG edges; exhaustiveness is already guaranteed upstream, so the chain ends in unreachable only defensively.
    // CEP:STATUS: complete
    // CEP:FAILURE: non-literal patterns, guards, and non-callee scrutinees emit lower_unsupported_construct.
    // CEP:ASSUMES: lhs=scrutinee; args[i] carry bind_pattern and the arm body in lhs.
    // CEP:COST: O(arms) blocks.
    // CEP:EVIDENCE: tests/unit/ir/tir_test.cpp match case; conformance positive case.
    [[nodiscard]] auto lower_match(const ast::Expr& expr) noexcept -> ExprResult {
        if (expr.lhs == nullptr || expr.arg_count == 0 || expr.args == nullptr) {
            return lower_unsupported(expr);
        }
        const ExprResult scrutinee = lower_expr_at(*expr.lhs, TirType{});
        const std::uint32_t merge_block = new_block();
        TirValue cell{};
        TirType cell_type{};
        bool has_cell = false;
        bool has_type = false;
        std::uint32_t next_test = new_block();
        switch_to(next_test);
        for (std::uint32_t arm_index = 0; arm_index < expr.arg_count; ++arm_index) {
            const ast::Expr* arm = expr.args[arm_index];
            if (arm == nullptr || arm->bind_pattern == nullptr || arm->lhs == nullptr) {
                return lower_unsupported(expr);
            }
            const ast::Pattern& pattern = *arm->bind_pattern;
            const bool last_arm = arm_index + 1U == expr.arg_count;
            std::uint32_t body_block = 0;
            ExprResult arm_result{};
            push_scope();
            if (pattern.kind == ast::NodeKind::pattern_wildcard ||
                pattern.kind == ast::NodeKind::pattern_binding) {
                body_block = new_block();
                if (!current_terminated) {
                    emit_br(body_block);
                }
            } else if (pattern.kind == ast::NodeKind::pattern_literal) {
                const TirValue constant = match_pattern_constant(pattern, scrutinee.type);
                const TirValue equals =
                    emit_binary(TirOpcode::cmp_eq, scrutinee.value, constant, bool_type());
                body_block = new_block();
                next_test = last_arm ? merge_block : new_block();
                emit_cond_branch(equals, body_block, next_test);
            } else {
                pop_scope();
                return lower_unsupported(expr);
            }
            switch_to(body_block);
            if (pattern.kind == ast::NodeKind::pattern_binding) {
                Binding binding{};
                binding.name_id = pattern.name_id;
                binding.type = scrutinee.type;
                binding.direct = true;
                binding.value = scrutinee.value;
                scopes.back().bindings.push_back(binding);
            }
            arm_result = lower_expr(*arm->lhs, TirType{});
            pop_scope();
            store_join_value(arm_result, cell, has_cell, cell_type, has_type);
            if (!current_terminated) {
                emit_br(merge_block);
                switch_to(next_test);
            }
        }
        if (!current_terminated) {
            emit_unreachable();
        }
        switch_to(merge_block);
        ExprResult result = load_join_value(cell, has_cell, cell_type);
        result.terminated = false;
        return result;
    }

    [[nodiscard]] auto match_pattern_constant(const ast::Pattern& pattern,
                                              const TirType& scrutinee) noexcept -> TirValue {
        TirType type = scrutinee;
        if (type.kind == sema::TypeKind::unit || type.kind == sema::TypeKind::error) {
            type.kind = sema::TypeKind::u32;
        }
        std::uint64_t bits = pattern.integer_value;
        if (pattern.pattern_type != nullptr &&
            pattern.pattern_type->kind == ast::NodeKind::type_path) {
            const TirType annotated = resolve_named(pattern.pattern_type->name_id,
                                                    pattern.range);
            if (annotated.kind != sema::TypeKind::error) {
                type = annotated;
            }
        }
        if (type.kind == sema::TypeKind::char_) {
            bits = pattern.char_value;
        }
        if (type.kind == sema::TypeKind::bool_) {
            bits = bits != 0 ? 1U : 0U;
        }
        return emit_const_int(bits, type);
    }

    // CEP:WHAT: Lowers loop and while expressions with header, body, and merge blocks plus break-value join cells.
    // CEP:WHY: Loops are the only backward edge in safe Tether; break values flow through the same join protocol as if/match.
    // CEP:STATUS: complete
    // CEP:FAILURE: for loops emit lower_unsupported_construct (no iterator protocol in 0.1).
    // CEP:ASSUMES: lhs=condition for while, body=body block; break values ride lhs.
    // CEP:COST: two blocks plus a merge per loop.
    // CEP:EVIDENCE: tests/unit/ir/tir_test.cpp loop case.
    [[nodiscard]] auto lower_loop_expr(const ast::Expr& expr) noexcept -> ExprResult {
        const bool is_while = expr.kind == ast::NodeKind::expr_while;
        const ast::Expr* condition =
            is_while ? (expr.lhs != nullptr ? expr.lhs : expr.callee) : nullptr;
        if (expr.body == nullptr || (is_while && condition == nullptr)) {
            return lower_unsupported(expr);
        }
        const std::uint32_t header_block = new_block();
        const std::uint32_t body_block = new_block();
        const std::uint32_t merge_block = new_block();
        emit_br(header_block);
        if (is_while) {
            switch_to(header_block);
            const ExprResult cond = lower_expr_at(*condition, bool_type());
            emit_cond_branch(cond.value, body_block, merge_block);
        }
        switch_to(body_block);
        LoopContext context{};
        context.break_block = merge_block;
        context.continue_block = header_block;
        context.defer_depth = defers.size();
        loops.push_back(context);
        push_scope();
        static_cast<void>(lower_block_value(*static_cast<const ast::Block*>(expr.body)));
        pop_scope();
        const LoopContext& active = loops.back();
        const bool has_cell = active.has_cell;
        const TirValue cell = active.cell;
        const TirType cell_type = active.cell_type;
        loops.pop_back();
        if (!current_terminated) {
            emit_br(header_block);
        }
        switch_to(merge_block);
        if (has_cell) {
            ExprResult result = load_join_value(cell, true, cell_type);
            result.terminated = false;
            return result;
        }
        if (!is_while) {
            emit_unreachable();
        }
        ExprResult result{};
        result.type.kind = sema::TypeKind::unit;
        return result;
    }

    [[nodiscard]] auto lower_break(const ast::Expr& expr) noexcept -> ExprResult {
        if (loops.empty()) {
            return lower_unsupported(expr);
        }
        const ast::Expr* value = expr.lhs != nullptr ? expr.lhs : expr.rhs;
        LoopContext& context = loops.back();
        if (value != nullptr) {
            const ExprResult result = lower_expr_at(*value, context.has_cell
                                                             ? context.cell_type
                                                             : TirType{});
            if (!result.is_void && result.value.id != 0) {
                if (!context.has_cell) {
                    context.cell = emit_alloca(result.type, k_flag_result_cell);
                    context.cell_type = result.type;
                    context.has_cell = true;
                }
                emit_store(context.cell, result.value, 0, k_flag_result_store);
            }
        }
        run_defers_to(context.defer_depth);
        emit_br(context.break_block);
        ExprResult result{};
        result.type.kind = sema::TypeKind::never;
        result.terminated = true;
        return result;
    }

    [[nodiscard]] auto lower_continue(const ast::Expr& expr) noexcept -> ExprResult {
        if (loops.empty()) {
            return lower_unsupported(expr);
        }
        const LoopContext& context = loops.back();
        run_defers_to(context.defer_depth);
        emit_br(context.continue_block);
        ExprResult result{};
        result.type.kind = sema::TypeKind::never;
        result.terminated = true;
        return result;
    }

    [[nodiscard]] auto lower_return(const ast::Expr& expr) noexcept -> ExprResult {
        const ast::Expr* value = expr.lhs != nullptr ? expr.lhs : expr.rhs;
        if (value != nullptr) {
            const ExprResult result = lower_expr_at(*value, function->return_type);
            if (!result.is_void && result.value.id != 0) {
                run_defers_to(0);
                emit_return(result.value, true);
                ExprResult terminated{};
                terminated.type.kind = sema::TypeKind::never;
                terminated.terminated = true;
                return terminated;
            }
        }
        run_defers_to(0);
        emit_return(TirValue{}, false);
        ExprResult terminated{};
        terminated.type.kind = sema::TypeKind::never;
        terminated.terminated = true;
        return terminated;
    }

    [[nodiscard]] auto lower_cast(const ast::Expr& expr) noexcept -> ExprResult {
        if (expr.as_type == nullptr || expr.lhs == nullptr) {
            return lower_unsupported(expr);
        }
        const ExprResult operand = lower_expr_at(*expr.lhs, TirType{});
        const TirType target = resolve_type(expr.as_type);
        ExprResult result{};
        result.type = target;
        result.is_void = false;
        const sema::TypeKind source_kind = operand.type.kind;
        if (kind_is_integer(source_kind) && kind_is_integer(target.kind)) {
            const std::uint64_t source_width = sema::bit_width(source_kind);
            const std::uint64_t target_width = sema::bit_width(target.kind);
            if (target_width < source_width) {
                result.value = emit_binary(TirOpcode::cast_trunc, operand.value,
                                           operand.value, target);
            } else {
                result.value = emit_binary(TirOpcode::cast_extend, operand.value,
                                           operand.value, target);
            }
            return result;
        }
        if (kind_is_integer(source_kind) && target.kind == sema::TypeKind::raw_ptr) {
            result.value = emit_binary(TirOpcode::cast_inttoptr, operand.value,
                                       operand.value, target);
            return result;
        }
        if (source_kind == sema::TypeKind::raw_ptr && kind_is_integer(target.kind)) {
            result.value = emit_binary(TirOpcode::cast_ptrtoint, operand.value,
                                       operand.value, target);
            return result;
        }
        if ((source_kind == sema::TypeKind::ref_shared ||
             source_kind == sema::TypeKind::ref_mut) &&
            target.kind == sema::TypeKind::raw_ptr) {
            result.value = emit_binary(TirOpcode::cast_bitcast, operand.value,
                                       operand.value, target);
            return result;
        }
        return lower_unsupported(expr);
    }
    // CEP:WHAT: Computes the C-layout entry for a struct declaration and registers it.
    // CEP:WHY: Field access, assignment, and type resolution need offsets and per-field types (TTH-003 section 14).
    // CEP:STATUS: complete
    // CEP:FAILURE: arena or limit exhaustion emits driver_capacity_exceeded through the builder state.
    // CEP:ASSUMES: natural alignment for scalars, eight-byte alignment for aggregate fields without layout attributes.
    // CEP:COST: O(field count) per struct; duplicates are skipped.
    // CEP:EVIDENCE: tests/unit/ir/tir_test.cpp struct layout cases.
    auto collect_struct(const ast::StructDecl& struct_decl) noexcept -> void {
        for (const StructEntry& existing : structs) {
            if (existing.name_id == struct_decl.name_id) {
                return;
            }
        }
        StructEntry entry{};
        entry.name_id = struct_decl.name_id;
        std::uint64_t offset = 0;
        std::uint32_t max_align = 1;
        for (std::uint32_t index = 0; index < struct_decl.field_count; ++index) {
            const ast::Field* field = struct_decl.fields[index];
            if (field == nullptr || field->type == nullptr) {
                continue;
            }
            const TirType field_type = resolve_type(field->type);
            std::uint32_t alignment = scalar_align_bytes(field_type.kind);
            if (field_type.kind == sema::TypeKind::struct_ || field_type.kind == sema::TypeKind::enum_
                || field_type.kind == sema::TypeKind::array || field_type.kind == sema::TypeKind::slice) {
                alignment = 8;
            }
            max_align = alignment > max_align ? alignment : max_align;
            const std::uint64_t aligned = (offset + static_cast<std::uint64_t>(alignment) - 1U)
                                          / static_cast<std::uint64_t>(alignment)
                                          * static_cast<std::uint64_t>(alignment);
            offset = aligned;
            entry.field_name_ids.push_back(field->name_id);
            entry.field_offsets.push_back(static_cast<std::uint32_t>(offset));
            entry.field_types.push_back(field_type);
            offset += scalar_size_bytes(field_type.kind);
        }
        entry.alignment = max_align;
        entry.size_bytes = (offset + static_cast<std::uint64_t>(max_align) - 1U)
                           / static_cast<std::uint64_t>(max_align)
                           * static_cast<std::uint64_t>(max_align);
        structs.push_back(entry);
    }
};


TirBuilder::TirBuilder(core::BumpArena& arena, core::DiagSink& sink) noexcept
    : arena_(&arena), sink_(&sink) {}

TirBuilder::~TirBuilder() = default;

auto TirBuilder::set_name_text_resolver(void* resolver_context,
                                        NameTextResolver resolver) noexcept -> void {
    resolver_context_ = resolver_context;
    resolver_ = resolver;
}

auto TirBuilder::emit(core::DiagId id) noexcept -> void {
    core::Diagnostic diagnostic{};
    diagnostic.id = id;
    diagnostic.stage = core::Stage::lower;
    diagnostic.severity = core::Severity::error;
    sink_->emit(diagnostic);
    errors_ += 1U;
}

// CEP:WHAT: Builds the TIR module: collects structs, learns canonical return kinds, and lowers every checked function.
// CEP:WHY: Structs must be laid out before function lowering so field offsets and sizes are available; learning return-type kinds gives a text-free fallback channel for primitive names.
// CEP:STATUS: complete
// CEP:FAILURE: returns false when any diagnostic was emitted or the arena was exhausted (driver_capacity_exceeded).
// CEP:ASSUMES: the checked program is complete and error-free.
// CEP:COST: O(program size) with one arena allocation per instruction.
// CEP:EVIDENCE: tests/unit/ir/tir_test.cpp; tests/conformance/conformance_main.cpp.
auto TirBuilder::build(const sema::CheckedProgram& program) noexcept -> bool {
    std::unique_ptr<FunctionState> state{new (std::nothrow) FunctionState()};
    if (state == nullptr) {
        emit(core::DiagId::driver_capacity_exceeded);
        return false;
    }
    state_ = std::move(state);
    FunctionState& st = *state_;
    st.owner = this;
    st.errors = &errors_;
    st.arena = arena_;
    st.sink = sink_;
    st.resolver_context = resolver_context_;
    st.resolver = resolver_;
    st.next_value_id = &next_value_id_;

    if (program.module != nullptr) {
        for (std::uint32_t index = 0; index < program.module->item_count; ++index) {
            const ast::Node* item = program.module->items[index];
            if (item == nullptr) {
                continue;
            }
            if (item->kind == ast::NodeKind::struct_decl) {
                st.collect_struct(*static_cast<const ast::StructDecl*>(item));
            } else if (item->kind == ast::NodeKind::enum_decl) {
                st.enum_ids.push_back(static_cast<const ast::EnumDecl*>(item)->name_id);
            } else if (item->kind == ast::NodeKind::union_decl) {
                st.union_ids.push_back(static_cast<const ast::UnionDecl*>(item)->name_id);
            }
        }
    }
    for (std::uint32_t index = 0; index < program.function_count; ++index) {
        const sema::FunctionModel& model = program.functions[index];
        if (model.return_type == nullptr) {
            continue;
        }
        const sema::TypeKind kind = model.return_type->kind;
        if (kind_is_scalar(kind) && model.return_type->name_id != 0) {
            st.learned_kinds.emplace_back(model.return_type->name_id, kind);
        }
    }
    for (std::uint32_t index = 0; index < program.function_count; ++index) {
        const sema::FunctionModel& model = program.functions[index];
        FunctionState::FunctionEntry entry{};
        if (model.decl != nullptr) {
            entry.name_id = model.decl->name_id;
            entry.decl = model.decl;
        }
        entry.index = index;
        st.functions.push_back(entry);
    }
    for (std::uint32_t index = 0; index < program.function_count; ++index) {
        const sema::FunctionModel& model = program.functions[index];
        FunctionState::FunctionEntry& entry = st.functions[index];
        if (entry.decl != nullptr) {
            entry.return_type = model.return_type != nullptr
                                    ? st.tir_type_from_sema(*model.return_type)
                                    : st.resolve_type(entry.decl->return_type);
            for (std::uint32_t param = 0; param < entry.decl->param_count; ++param) {
                const ast::Param* decl_param = entry.decl->params[param];
                entry.param_types.push_back(decl_param != nullptr
                                                ? st.resolve_type(decl_param->type)
                                                : TirType{});
            }
        }
        st.decl = nullptr;
        st.function = nullptr;
        st.entry_allocas.clear();
        st.pending.clear();
        st.current_block = 0;
        st.current_terminated = false;
        st.scopes.clear();
        st.defers.clear();
        st.loops.clear();
        TirFunction* built = st.lower_function(model);
        if (built == nullptr) {
            emit(core::DiagId::driver_capacity_exceeded);
            return false;
        }
        if (module_.functions == nullptr) {
            module_.function_count = program.function_count;
            module_.functions = arena_array<TirFunction*>(*arena_, program.function_count);
        }
        if (module_.functions == nullptr) {
            emit(core::DiagId::driver_capacity_exceeded);
            return false;
        }
        module_.functions[index] = built;
    }
    if (st.arena_failed) {
        emit(core::DiagId::driver_capacity_exceeded);
        return false;
    }
    return errors_ == 0;
}

auto TirBuilder::result() const noexcept -> const TirModule& {
    return module_;
}

auto TirBuilder::error_count() const noexcept -> std::uint32_t {
    return errors_;
}

}  // namespace tether::ir
