// CEP:FILE: cold/ir/tir_build.cpp
// CEP:WHAT: TirBuilder core: per-function state, instruction emitters, calls and intrinsics, defer/scope plumbing, struct and enum registration, function assembly, and module build. Expression lowering lives in tir_build_expr.cpp; statements and control flow in tir_build_control.cpp.
// CEP:WHY: TIR is the frontend representation feeding LLVM emission (TTH-005 section 32 amendment); safe ordinary arithmetic must lower to checked opcodes with a defined panic path (TTH-003 section 4.1.1), never to silently wrapping LLVM adds.
// CEP:CLASS: CEP-1
// CEP:STATUS: complete
// CEP:FAILURE: emits lower/type/name diagnostics through the sink and reports capacity exhaustion (driver_capacity_exceeded) when the arena is exhausted; build returns false on any error.
// CEP:ASSUMES: the type checker and borrow checker accepted the program. Parser field conventions (per construct in the lowering units): expr.literal_kind carries a scalar sema::TypeKind or the base|suffix<<8 encoding, 0 = context-typed; expr_match carries arms as MatchArm nodes or arg Exprs with bind_pattern=args[i].lhs; expr_method_call uses callee=receiver and name_id=method text; break/return values ride lhs with rhs as fallback; statement nodes with expression kinds are Expr allocations. Mismatches surface as loud diagnostics, never silent mislowering.
// CEP:COST: one arena allocation per instruction; vector growth bounded by the parse-depth-limited AST.
// CEP:EVIDENCE: tests/unit/ir/tir_test.cpp; full-pipeline IR in tests/conformance/conformance_main.cpp.

#include "tether/ir/tir.hpp"

#include <cstddef>
#include <new>
#include <string_view>
#include <utility>
#include <vector>

#include "tether/sema/names.hpp"

namespace tether::ir {
namespace {

// Statement-level classifier replacing ast::is_expression, whose definition is
// owned by no translation unit; lowering must not depend on absent symbols.
// The AST lists expression kinds contiguously from expr_literal to expr_block.
[[maybe_unused]] [[nodiscard]] auto node_kind_is_expression(ast::NodeKind kind) noexcept -> bool {
    return kind >= ast::NodeKind::expr_literal && kind <= ast::NodeKind::expr_block;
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

// CEP:WHAT: Decodes a #[repr(...)] attribute argument into a packed flag and an explicit alignment.
// CEP:WHY: Layout must honor repr(packed) and repr(align(N)) deterministically at TIR level (TTH-003 section 17).
// CEP:STATUS: complete
// CEP:FAILURE: unknown or unresolvable argument text keeps the natural layout; no diagnostic (attribute text is free-form).
// CEP:ASSUMES: the name-text hook resolves the interned argument text; "packed" and "align(N)" are the recognized spellings.
// CEP:COST: O(argument bytes).
// CEP:EVIDENCE: tests/unit/ir/tir_test.cpp packed and align layout cases.
// CEP:ID: TIR-118
auto decode_repr_attribute(const ast::Attribute& attribute, NameTextResolver resolver,
                           void* resolver_context, bool* packed,
                           std::uint32_t* explicit_align) noexcept -> void {
    if (attribute.name_id != sema::builtin::kAttrRepr || !attribute.has_args) {
        return;
    }
    std::string_view text;
    if (resolver == nullptr || !resolver(resolver_context, attribute.args_text_id, &text)) {
        return;
    }
    if (text.find("packed") != std::string_view::npos) {
        *packed = true;
    }
    const std::size_t align_at = text.find("align(");
    if (align_at != std::string_view::npos) {
        std::uint32_t value = 0U;
        std::size_t cursor = align_at + 6U;
        while (cursor < text.size() && text[cursor] >= '0' && text[cursor] <= '9') {
            value = value * 10U + static_cast<std::uint32_t>(text[cursor] - '0');
            cursor += 1U;
        }
        if (value != 0U) {
            *explicit_align = value;
        }
    }
}

}  // namespace

// ---------------------------------------------------------------------------
// Diagnostics, values, blocks, instructions.
// ---------------------------------------------------------------------------

auto TirBuilder::FunctionState::fail(core::DiagId id, const core::SourceRange& range) noexcept
    -> void {
    core::Diagnostic diagnostic{};
    diagnostic.id = id;
    diagnostic.stage = core::Stage::lower;
    diagnostic.severity = core::Severity::error;
    diagnostic.range = range;
    sink->emit(diagnostic);
    *errors += 1U;
}

auto TirBuilder::FunctionState::fresh_value(TirType type) noexcept -> TirValue {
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
// CEP:ID: TIR-107
[[nodiscard]] auto TirBuilder::FunctionState::make_instr() noexcept -> TirInstruction* {
    TirInstruction* instruction = arena->make<TirInstruction>();
    if (instruction == nullptr) {
        arena_failed = true;
    }
    return instruction;
}

auto TirBuilder::FunctionState::new_block() noexcept -> std::uint32_t {
    pending.emplace_back();
    return static_cast<std::uint32_t>(pending.size() - 1U);
}

auto TirBuilder::FunctionState::switch_to(std::uint32_t block) noexcept -> void {
    current_block = block;
    current_terminated = false;
}

auto TirBuilder::FunctionState::append(TirInstruction* instruction) noexcept -> void {
    if (instruction != nullptr) {
        pending[current_block].push_back(instruction);
    }
}

auto TirBuilder::FunctionState::append_to(std::uint32_t block,
                                          TirInstruction* instruction) noexcept -> void {
    if (instruction != nullptr) {
        pending[block].push_back(instruction);
    }
}

// CEP:WHAT: Allocates a stack cell whose alloca instruction is hoisted into the entry block.
// CEP:WHY: Every cell must dominate all uses so defer snapshots and join loads reference entry-defined values without dominance violations; the flagged form carries the join protocol.
// CEP:STATUS: complete
// CEP:FAILURE: instruction allocation failure marks arena_failed and returns id 0.
// CEP:ASSUMES: TIR block 0 is the entry block.
// CEP:COST: one arena allocation per cell.
// CEP:EVIDENCE: tests/unit/ir/tir_test.cpp join-cell case.
// CEP:ID: TIR-108
[[nodiscard]] auto TirBuilder::FunctionState::emit_alloca(TirType type,
                                                          std::uint32_t flags) noexcept
    -> TirValue {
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

[[nodiscard]] auto TirBuilder::FunctionState::emit_binary(TirOpcode opcode, TirValue lhs,
                                                          TirValue rhs,
                                                          TirType result_type) noexcept
    -> TirValue {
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

[[nodiscard]] auto TirBuilder::FunctionState::emit_const_int(std::uint64_t bits,
                                                             TirType type) noexcept
    -> TirValue {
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

[[nodiscard]] auto TirBuilder::FunctionState::emit_const_bool(bool value) noexcept -> TirValue {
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

[[nodiscard]] auto TirBuilder::FunctionState::emit_load(TirValue pointer, TirType loaded_type,
                                                        std::uint64_t byte_offset) noexcept
    -> TirValue {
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

auto TirBuilder::FunctionState::emit_store(TirValue pointer, TirValue value,
                                           std::uint64_t byte_offset,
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

auto TirBuilder::FunctionState::emit_br(std::uint32_t target) noexcept -> void {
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
auto TirBuilder::FunctionState::emit_cond_branch(TirValue condition, std::uint32_t true_block,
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

// CEP:WHAT: Emits ret, carrying a return value in the operand list when present.
// CEP:WHY: The documented ret protocol routes the return operand through args/arg_count so value returns share one shape with calls.
// CEP:STATUS: complete
// CEP:FAILURE: arena failure marks arena_failed and still terminates the block.
// CEP:ASSUMES: at most one return operand (single return type).
// CEP:COST: one arena allocation plus one operand slot on value returns.
// CEP:EVIDENCE: tests/unit/ir/tir_test.cpp ret-operand case.
// CEP:ID: TIR-109
auto TirBuilder::FunctionState::emit_return(TirValue value, bool has_value) noexcept -> void {
    TirInstruction* instruction = make_instr();
    if (instruction != nullptr && has_value && value.id != 0) {
        TirValue* operand = static_cast<TirValue*>(
            arena->allocate(sizeof(TirValue), alignof(TirValue)));
        if (operand != nullptr) {
            new (operand) TirValue{value};
            instruction->args = operand;
            instruction->arg_count = 1U;
        } else {
            arena_failed = true;
        }
    }
    if (instruction == nullptr) {
        return;
    }
    instruction->opcode = TirOpcode::ret;
    append(instruction);
    current_terminated = true;
}

auto TirBuilder::FunctionState::emit_unreachable() noexcept -> void {
    TirInstruction* instruction = make_instr();
    if (instruction == nullptr) {
        return;
    }
    instruction->opcode = TirOpcode::unreachable;
    append(instruction);
    current_terminated = true;
}

// CEP:WHAT: Allocates the operand buffer shared by direct and extern calls and emits the call.
// CEP:WHY: Calls need an arena-backed operand list; both call shapes differ only in opcode and callee-id protocol.
// CEP:STATUS: complete
// CEP:FAILURE: arena exhaustion marks arena_failed and returns id 0.
// CEP:ASSUMES: callee_id follows the documented direct/extern table protocols.
// CEP:COST: one arena allocation per call plus one per argument.
// CEP:EVIDENCE: tests/unit/ir/tir_test.cpp call cases.
// CEP:ID: TIR-110
[[nodiscard]] auto TirBuilder::FunctionState::emit_call_shape(
    TirOpcode opcode, std::uint32_t callee_id, const TirValue* args, std::uint32_t arg_count,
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
    instruction->opcode = opcode;
    instruction->result = fresh_value(result_type);
    instruction->args = arg_storage;
    instruction->arg_count = arg_count;
    instruction->callee_id = callee_id;
    append(instruction);
    return instruction->result;
}

[[nodiscard]] auto TirBuilder::FunctionState::emit_call_direct(
    std::uint32_t callee_id, const TirValue* args, std::uint32_t arg_count,
    TirType result_type) noexcept -> TirValue {
    return emit_call_shape(TirOpcode::call_direct, callee_id, args, arg_count, result_type);
}

[[nodiscard]] auto TirBuilder::FunctionState::emit_call_extern(
    std::uint32_t callee_id, const TirValue* args, std::uint32_t arg_count,
    TirType result_type) noexcept -> TirValue {
    return emit_call_shape(TirOpcode::call_extern, callee_id, args, arg_count, result_type);
}

// CEP:WHAT: Returns the shared per-function panic block for a trap reason, creating it on first use.
// CEP:WHY: Every checked-arithmetic site branches into one deterministic panic block per reason; sharing keeps the CFG small and emits each panic sequence once per reason.
// CEP:STATUS: complete
// CEP:FAILURE: none; block ids are assigned in first-use order, which the fixed walk fixes.
// CEP:ASSUMES: reasons are k_panic_overflow, k_panic_divide_by_zero, k_panic_shift_excess (indices 0..2).
// CEP:COST: O(1) amortized.
// CEP:EVIDENCE: tests/unit/ir/tir_test.cpp overflow-branch cases.
// CEP:ID: TIR-111
[[nodiscard]] auto TirBuilder::FunctionState::panic_block_for(std::uint64_t reason) noexcept
    -> std::uint32_t {
    const std::size_t index =
        reason <= k_panic_shift_excess ? static_cast<std::size_t>(reason - 1U) : 0U;
    if (!panic_block_used[index]) {
        panic_block_ids[index] = new_block();
        panic_block_used[index] = true;
    }
    return panic_block_ids[index];
}

// CEP:WHAT: Fills used panic blocks with the const-reason, tether_panic call, unreachable sequence.
// CEP:WHY: tether_panic never returns (TTH-009 abort policy); each block ends control flow so every branch into it is well-formed.
// CEP:STATUS: complete
// CEP:FAILURE: arena exhaustion marks arena_failed; the block then stays unterminated.
// CEP:ASSUMES: called after body lowering and before block assembly; the reason constant is appended directly to the panic block, never to the current one.
// CEP:COST: three instructions per used reason.
// CEP:EVIDENCE: tests/unit/ir/tir_test.cpp panic-call case.
// CEP:ID: TIR-112
auto TirBuilder::FunctionState::append_panic_epilogues() noexcept -> void {
    constexpr std::uint64_t k_reasons[3] = {k_panic_overflow, k_panic_divide_by_zero,
                                            k_panic_shift_excess};
    TirType reason_type{};
    reason_type.kind = sema::TypeKind::i32;
    TirType unit_type{};
    for (std::size_t index = 0; index < 3; ++index) {
        if (!panic_block_used[index]) {
            continue;
        }
        const std::uint32_t block = panic_block_ids[index];
        TirInstruction* reason = make_instr();
        if (reason != nullptr) {
            reason->opcode = TirOpcode::const_int;
            reason->result = fresh_value(reason_type);
            reason->const_bits = k_reasons[index];
            append_to(block, reason);
        }
        TirInstruction* call = make_instr();
        TirValue* args = static_cast<TirValue*>(
            arena->allocate(sizeof(TirValue), alignof(TirValue)));
        if (call == nullptr || args == nullptr || reason == nullptr) {
            arena_failed = true;
            continue;
        }
        new (args) TirValue{reason->result};
        call->opcode = TirOpcode::call_extern;
        call->result = fresh_value(unit_type);
        call->args = args;
        call->arg_count = 1U;
        call->callee_id = k_callee_tether_panic;
        append_to(block, call);
        TirInstruction* stop = make_instr();
        if (stop != nullptr) {
            stop->opcode = TirOpcode::unreachable;
            append_to(block, stop);
        }
    }
}

// ---------------------------------------------------------------------------
// Names, scopes, defers.
// ---------------------------------------------------------------------------

// CEP:WHAT: Resolves an interned id to its source text through the installed hook.
// CEP:WHY: Primitive names, method names, enum variants, and repr arguments match by text because interner ids are source-dependent.
// CEP:STATUS: complete
// CEP:FAILURE: returns an empty view when no resolver is installed or the id is unknown.
// CEP:ASSUMES: the hook maps ids exactly as the parser's interner does.
// CEP:COST: one hook call.
// CEP:EVIDENCE: tests/unit/ir/tir_test.cpp resolution cases.
// CEP:ID: TIR-113
[[nodiscard]] auto TirBuilder::FunctionState::resolve_text(std::uint32_t id) const noexcept
    -> std::string_view {
    std::string_view text;
    if (resolver != nullptr && resolver(resolver_context, id, &text)) {
        return text;
    }
    return {};
}

[[nodiscard]] auto TirBuilder::FunctionState::find_binding(std::uint32_t name_id) noexcept
    -> Binding* {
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

[[nodiscard]] auto TirBuilder::FunctionState::snapshot_scopes() noexcept -> std::vector<Scope> {
    return scopes;
}

// CEP:WHAT: Runs unspent defer bodies registered at or above the given depth, in reverse registration order.
// CEP:WHY: Defers are explicit cleanup unwinding (TTH-005 region destruction; TTH-009 destructor rules); each exit edge must run them exactly once.
// CEP:STATUS: complete
// CEP:FAILURE: defer body lowering diagnostics propagate through the sink.
// CEP:ASSUMES: defer bodies reference only bindings captured at registration; cells live in the entry block.
// CEP:COST: O(defer count) per exit edge.
// CEP:EVIDENCE: tests/unit/ir/tir_test.cpp defer case.
// CEP:ID: TIR-114
auto TirBuilder::FunctionState::run_defers_to(std::size_t depth) noexcept -> void {
    for (std::size_t index = defers.size(); index > depth; --index) {
        DeferItem& item = defers[index - 1U];
        item.spent = true;
        if (item.action == nullptr) {
            continue;
        }
        std::vector<Scope> restore = std::move(scopes);
        scopes = item.snapshot;
        static_cast<void>(lower_expr(*item.action, TirType{}));
        scopes = std::move(restore);
    }
}

auto TirBuilder::FunctionState::push_scope() noexcept -> void {
    Scope scope{};
    scope.defer_base = defers.size();
    scopes.push_back(scope);
}

auto TirBuilder::FunctionState::pop_scope() noexcept -> void {
    if (scopes.empty()) {
        return;
    }
    const std::size_t base = scopes.back().defer_base;
    run_defers_to(base);
    scopes.pop_back();
}

[[nodiscard]] auto TirBuilder::FunctionState::tir_type_from_sema(
    const sema::Type& type) noexcept -> TirType {
    TirType resolved{};
    resolved.kind = type.kind;
    resolved.name_id = type.name_id;
    resolved.array_length = type.array_length;
    return resolved;
}

[[nodiscard]] auto TirBuilder::FunctionState::bool_type() const noexcept -> TirType {
    TirType type{};
    type.kind = sema::TypeKind::bool_;
    return type;
}

// ---------------------------------------------------------------------------
// Calls and intrinsics.
// ---------------------------------------------------------------------------

[[nodiscard]] auto TirBuilder::FunctionState::find_function(std::uint32_t name_id) const noexcept
    -> const FunctionEntry* {
    for (const FunctionEntry& entry : functions) {
        if (entry.name_id == name_id) {
            return &entry;
        }
    }
    return nullptr;
}

// CEP:WHAT: Lowers call arguments, mapping string-literal messages to zero constants for the panic intrinsic.
// CEP:WHY: panic takes a message the 0.1 TIR cannot represent; the call still lowers with a deterministic zero argument while scalar arguments keep their values.
// CEP:STATUS: complete
// CEP:FAILURE: non-scalar, non-string arguments fail through ordinary expression lowering.
// CEP:ASSUMES: used only for the panic intrinsic; ordinary calls lower arguments normally.
// CEP:COST: O(arguments).
// CEP:EVIDENCE: tests/unit/ir/tir_test.cpp panic-call case.
// CEP:ID: TIR-139
[[nodiscard]] auto TirBuilder::FunctionState::lower_panic_arg(const ast::Expr& expr) noexcept
    -> ExprResult {
    if (expr.kind != ast::NodeKind::expr_literal) {
        return lower_expr_at(expr, TirType{});
    }
    const std::uint32_t base =
        expr.literal_kind <= 15U
            ? 0U
            : (expr.literal_kind & sema::builtin::kLiteralBaseInteger);
    if (base != sema::builtin::kLiteralBaseString) {
        return lower_literal(expr, TirType{});
    }
    TirType type{};
    type.kind = sema::TypeKind::i32;
    ExprResult result{};
    result.type = type;
    result.is_void = false;
    result.value = emit_const_int(0, type);
    return result;
}

// CEP:WHAT: Lowers intrinsic call forms: panic(x) to the reserved tether_panic extern, size_of/align_of to layout constants, and borrow-family calls to the value identity.
// CEP:WHY: The intrinsics have fixed TIR shapes (k_callee_tether_panic, const_int layout constants, identity) that ordinary call lowering must not disturb.
// CEP:STATUS: complete
// CEP:FAILURE: unknown intrinsic names and missing type arguments emit name_undefined or lower_unsupported_construct.
// CEP:ASSUMES: the generic type of size_of::<T>() rides as_type on the call or its callee; a single value argument names the measured type.
// CEP:COST: O(arguments) plus one instruction.
// CEP:EVIDENCE: tests/unit/ir/tir_test.cpp intrinsic cases.
// CEP:ID: TIR-140
[[nodiscard]] auto TirBuilder::FunctionState::lower_intrinsic_call(
    const ast::Expr& expr, std::string_view callee_text) noexcept -> ExprResult {
    ExprResult error{};
    error.type.kind = sema::TypeKind::error;
    if (callee_text == "panic") {
        std::vector<TirValue> args{};
        for (std::uint32_t index = 0; index < expr.arg_count; ++index) {
            if (expr.args[index] == nullptr) {
                continue;
            }
            const ExprResult arg = lower_panic_arg(*expr.args[index]);
            if (arg.is_void || arg.value.id == 0) {
                return error;
            }
            args.push_back(arg.value);
        }
        TirType unit_type{};
        ExprResult result{};
        result.type = unit_type;
        result.is_void = true;
        result.value = emit_call_extern(k_callee_tether_panic,
                                        args.empty() ? nullptr : args.data(),
                                        static_cast<std::uint32_t>(args.size()), unit_type);
        return result;
    }
    if (callee_text == "size_of" || callee_text == "align_of") {
        const bool want_size = callee_text == "size_of";
        const ast::TypeExpr* type_expr = expr.as_type != nullptr
                                             ? expr.as_type
                                             : (expr.callee != nullptr ? expr.callee->as_type
                                                                       : nullptr);
        TirType measured{};
        if (type_expr != nullptr) {
            measured = resolve_type(type_expr);
        } else if (expr.arg_count == 1 && expr.args[0] != nullptr) {
            const ExprResult arg = lower_expr_at(*expr.args[0], TirType{});
            if (arg.is_void || arg.value.id == 0) {
                return error;
            }
            measured = arg.type;
        } else {
            fail(core::DiagId::type_unknown, expr.range);
            return error;
        }
        const std::uint64_t constant = want_size ? tir_type_size(measured, structs, 0)
                                                 : tir_type_align(measured, structs, 0);
        TirType usize_type{};
        usize_type.kind = sema::TypeKind::usize;
        ExprResult result{};
        result.type = usize_type;
        result.is_void = false;
        result.value = emit_const_int(constant, usize_type);
        return result;
    }
    static constexpr const char* k_borrow_names[] = {
        "borrow", "borrow_mut", "reborrow", "reborrow_mut",
    };
    for (const char* borrow_text : k_borrow_names) {
        if (callee_text != borrow_text) {
            continue;
        }
        if (expr.arg_count != 1 || expr.args[0] == nullptr) {
            return lower_unsupported(expr);
        }
        const ExprResult arg = lower_expr_at(*expr.args[0], TirType{});
        if (arg.is_void || arg.value.id == 0) {
            return error;
        }
        ExprResult result{};
        result.value = arg.value;
        result.type = arg.type;
        result.is_void = false;
        return result;
    }
    fail(core::DiagId::name_undefined, expr.range);
    return error;
}

// CEP:WHAT: Lowers a direct call to a module function or an extern "C" declaration.
// CEP:WHY: Module calls carry callee_id = index into TirModule.functions; extern declarations carry callee_id = position in the extern table from 1; both keep argument evaluation in source order.
// CEP:STATUS: complete
// CEP:FAILURE: unknown callees dispatch to the intrinsic forms; arity mismatches emit type_mismatch.
// CEP:ASSUMES: the module function table and extern table were registered in declaration order before lowering.
// CEP:COST: O(arguments) plus one call instruction.
// CEP:EVIDENCE: tests/unit/ir/tir_test.cpp extern and direct-call cases.
// CEP:ID: TIR-141
[[nodiscard]] auto TirBuilder::FunctionState::lower_call(const ast::Expr& expr) noexcept
    -> ExprResult {
    if (expr.callee == nullptr ||
        (expr.callee->kind != ast::NodeKind::expr_ident &&
         expr.callee->kind != ast::NodeKind::expr_path)) {
        return lower_unsupported(expr);
    }
    const FunctionEntry* callee = find_function(expr.callee->name_id);
    if (callee == nullptr) {
        return lower_intrinsic_call(expr, resolve_text(expr.callee->name_id));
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
    const std::uint32_t callee_id =
        callee->is_extern ? callee->extern_callee_id : callee->index;
    const TirOpcode opcode =
        callee->is_extern ? TirOpcode::call_extern : TirOpcode::call_direct;
    result.value = emit_call_shape(opcode, callee_id, args, expr.arg_count, callee->return_type);
    return result;
}

// ---------------------------------------------------------------------------
// Function assembly.
// ---------------------------------------------------------------------------

// CEP:WHAT: Lowers one checked function into a TirFunction with assembled blocks and panic epilogues.
// CEP:WHY: This is the per-function entry point that binds parameters, lowers the body, and assembles arena-backed blocks with entry-hoisted allocas; extern declarations carry an empty entry block.
// CEP:STATUS: complete
// CEP:FAILURE: diagnostics for unresolvable types or unsupported constructs; returns null on arena exhaustion.
// CEP:ASSUMES: the borrow checker accepted the body; the type checker guarantees non-unit bodies either return explicitly or diverge, so fall-through lowers to unreachable.
// CEP:COST: O(AST size) with one arena allocation per instruction.
// CEP:EVIDENCE: tests/unit/ir/tir_test.cpp; conformance positive case.
// CEP:ID: TIR-122
[[nodiscard]] auto TirBuilder::FunctionState::lower_function(
    const sema::FunctionModel& model) noexcept -> TirFunction* {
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

    append_panic_epilogues();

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

// ---------------------------------------------------------------------------
// Struct and enum registration.
// ---------------------------------------------------------------------------

// CEP:WHAT: Registers a struct declaration with its repr and explicit alignment, before layout.
// CEP:WHY: Registration must complete for every module struct before any field layout runs, so nested struct references resolve regardless of declaration order.
// CEP:STATUS: complete
// CEP:FAILURE: arena exhaustion marks arena_failed; duplicates are skipped.
// CEP:ASSUMES: layout_registered_struct runs for each registration in a second pass; repr text resolves through the name-text hook.
// CEP:COST: O(attributes) per struct.
// CEP:EVIDENCE: tests/unit/ir/tir_test.cpp struct layout cases.
// CEP:ID: TIR-119
auto TirBuilder::FunctionState::collect_struct(const ast::StructDecl& struct_decl) noexcept
    -> void {
    for (const StructEntry& existing : structs) {
        if (existing.name_id == struct_decl.name_id) {
            return;
        }
    }
    StructEntry entry{};
    entry.name_id = struct_decl.name_id;
    bool packed = false;
    std::uint32_t explicit_align = 0U;
    for (std::uint32_t index = 0; index < struct_decl.attributes.count; ++index) {
        const ast::Attribute* attribute = struct_decl.attributes.items[index];
        if (attribute != nullptr) {
            decode_repr_attribute(*attribute, resolver, resolver_context, &packed,
                                  &explicit_align);
        }
    }
    entry.repr = packed ? k_struct_repr_packed : k_struct_repr_natural;
    entry.alignment = explicit_align > 1U ? explicit_align : 1U;
    structs.push_back(std::move(entry));
}

// CEP:WHAT: Resolves field types and computes offsets, alignment, and size for one registered struct in declaration order.
// CEP:WHY: Field access, assignment, type resolution, and size_of/align_of need offsets, alignment, and per-field types (TTH-003 section 14); packed repr drops inter-field padding.
// CEP:STATUS: complete
// CEP:FAILURE: fields with unresolvable types are skipped; the resulting layout stays deterministic.
// CEP:ASSUMES: the entry for this struct was pushed by collect_struct; packed repr forces one-byte field alignment; nested structs declared earlier are already laid out.
// CEP:COST: O(field count) with O(fields) lookups for nested aggregates.
// CEP:EVIDENCE: tests/unit/ir/tir_test.cpp struct layout cases.
// CEP:ID: TIR-120
auto TirBuilder::FunctionState::layout_registered_struct(
    const ast::StructDecl& struct_decl) noexcept -> void {
    StructEntry* entry = nullptr;
    for (StructEntry& candidate : structs) {
        if (candidate.name_id == struct_decl.name_id) {
            entry = &candidate;
        }
    }
    if (entry == nullptr || !entry->field_name_ids.empty()) {
        return;
    }
    const bool packed = entry->repr == k_struct_repr_packed;
    std::uint64_t offset = 0;
    std::uint32_t max_align = entry->alignment;
    for (std::uint32_t index = 0; index < struct_decl.field_count; ++index) {
        const ast::Field* field = struct_decl.fields[index];
        if (field == nullptr || field->type == nullptr) {
            continue;
        }
        const TirType field_type = resolve_type(field->type);
        const std::uint64_t field_size = tir_type_size(field_type, structs, 0);
        const std::uint32_t field_align =
            packed ? 1U : tir_type_align(field_type, structs, 0);
        max_align = field_align > max_align ? field_align : max_align;
        offset = packed ? offset : round_up_to(offset, field_align == 0U ? 1U : field_align);
        entry->field_name_ids.push_back(field->name_id);
        entry->field_offsets.push_back(static_cast<std::uint32_t>(offset));
        entry->field_types.push_back(field_type);
        offset += field_size;
    }
    entry->alignment = max_align;
    entry->size_bytes = round_up_to(offset, max_align);
}

// CEP:WHAT: Records enum variants with their implicit or explicit discriminants.
// CEP:WHY: The question operator and enum-shaped matches need constant discriminants (Ok/Some default to their declared value, otherwise the first variant).
// CEP:STATUS: complete
// CEP:FAILURE: none; duplicate enums are skipped.
// CEP:ASSUMES: implicit discriminants count variants in declaration order from zero.
// CEP:COST: O(variants) per enum.
// CEP:EVIDENCE: tests/unit/ir/tir_test.cpp question-discriminant case.
// CEP:ID: TIR-121
auto TirBuilder::FunctionState::collect_enum(const ast::EnumDecl& enum_decl) noexcept -> void {
    for (const std::uint32_t existing : enum_ids) {
        if (existing == enum_decl.name_id) {
            return;
        }
    }
    enum_ids.push_back(enum_decl.name_id);
    EnumEntry entry{};
    entry.name_id = enum_decl.name_id;
    for (std::uint32_t index = 0; index < enum_decl.variant_count; ++index) {
        const ast::EnumVariant* variant = enum_decl.variants[index];
        if (variant == nullptr) {
            continue;
        }
        EnumVariantEntry record{};
        record.name_id = variant->name_id;
        record.discriminant = variant->discriminant_explicit
                                  ? variant->discriminant
                                  : static_cast<std::uint64_t>(index);
        entry.variants.push_back(record);
    }
    enums.push_back(std::move(entry));
}

// ---------------------------------------------------------------------------
// Builder front end.
// ---------------------------------------------------------------------------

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

// CEP:WHAT: Builds the TIR module: registers aggregates and the extern table, populates TirStruct entries, and lowers every checked function in declaration order.
// CEP:WHY: Structs and the extern callee table must exist before function lowering so field offsets, layout constants, and extern callee ids are available; a fixed walk order fixes value and block ids.
// CEP:STATUS: complete
// CEP:FAILURE: returns false when any diagnostic was emitted or the arena was exhausted (driver_capacity_exceeded).
// CEP:ASSUMES: the checked program is complete and error-free; extern callee ids count extern declarations in order from 1, with 0 reserved for tether_panic.
// CEP:COST: O(program size) with one arena allocation per instruction.
// CEP:EVIDENCE: tests/unit/ir/tir_test.cpp; tests/conformance/conformance_main.cpp.
// CEP:ID: TIR-123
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
                st.collect_enum(*static_cast<const ast::EnumDecl*>(item));
            } else if (item->kind == ast::NodeKind::union_decl) {
                st.union_ids.push_back(static_cast<const ast::UnionDecl*>(item)->name_id);
            }
        }
        for (std::uint32_t index = 0; index < program.module->item_count; ++index) {
            const ast::Node* item = program.module->items[index];
            if (item != nullptr && item->kind == ast::NodeKind::struct_decl) {
                st.layout_registered_struct(*static_cast<const ast::StructDecl*>(item));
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
    std::uint32_t extern_count = 0;
    for (std::uint32_t index = 0; index < program.function_count; ++index) {
        const sema::FunctionModel& model = program.functions[index];
        FunctionState::FunctionEntry entry{};
        if (model.decl != nullptr) {
            entry.name_id = model.decl->name_id;
            entry.decl = model.decl;
            entry.is_extern = model.decl->is_extern;
        }
        entry.index = index;
        if (entry.is_extern) {
            extern_count += 1U;
            entry.extern_callee_id = extern_count;
        }
        st.functions.push_back(entry);
    }
    populate_module_structs();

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
        st.panic_block_ids[0] = 0;
        st.panic_block_ids[1] = 0;
        st.panic_block_ids[2] = 0;
        st.panic_block_used[0] = false;
        st.panic_block_used[1] = false;
        st.panic_block_used[2] = false;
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

// CEP:WHAT: Allocates the module-level TirStruct entries from the registered layout table.
// CEP:WHY: The emitter consumes struct sizes, alignments, field types, and repr bytes from TirModule.structs; the TIR-level layout must be complete before emission.
// CEP:STATUS: complete
// CEP:FAILURE: arena exhaustion marks arena_failed and truncates the table; build reports capacity.
// CEP:ASSUMES: called after struct registration and layout, before function lowering begins.
// CEP:COST: one arena allocation per struct plus one per field type.
// CEP:EVIDENCE: tests/unit/ir/tir_test.cpp struct layout cases.
// CEP:ID: TIR-124
auto TirBuilder::populate_module_structs() noexcept -> void {
    FunctionState& st = *state_;
    if (st.structs.empty()) {
        return;
    }
    module_.struct_count = static_cast<std::uint32_t>(st.structs.size());
    module_.structs = arena_array<TirStruct*>(*arena_, st.structs.size());
    if (module_.structs == nullptr) {
        st.arena_failed = true;
        module_.struct_count = 0;
        return;
    }
    for (std::size_t index = 0; index < st.structs.size(); ++index) {
        const StructEntry& entry = st.structs[index];
        TirStruct* record = arena_->make<TirStruct>();
        if (record == nullptr) {
            st.arena_failed = true;
            module_.struct_count = static_cast<std::uint32_t>(index);
            return;
        }
        record->name_id = entry.name_id;
        record->field_count = static_cast<std::uint32_t>(entry.field_types.size());
        record->field_types = arena_array<TirType>(*arena_, entry.field_types.size());
        if (!entry.field_types.empty() && record->field_types == nullptr) {
            st.arena_failed = true;
            record->field_count = 0;
        } else {
            for (std::size_t field = 0; field < entry.field_types.size(); ++field) {
                record->field_types[field] = entry.field_types[field];
            }
        }
        record->size_bytes = entry.size_bytes;
        record->alignment = entry.alignment;
        record->repr = entry.repr;
        module_.structs[index] = record;
    }
}

auto TirBuilder::result() const noexcept -> const TirModule& {
    return module_;
}

auto TirBuilder::error_count() const noexcept -> std::uint32_t {
    return errors_;
}

}  // namespace tether::ir
