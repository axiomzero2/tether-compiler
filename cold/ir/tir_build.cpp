// CEP:FILE: cold/ir/tir_build.cpp
// CEP:WHAT: TirBuilder core: per-function state, instruction emitters, calls and intrinsics, and defer/scope plumbing shared by the lowering units. Declaration and frame scaffolding (repr attributes, struct/enum registration and layout, function assembly, module build) lives in tir_build_decl.cpp; expression lowering in tir_build_expr.cpp; statements and control flow in tir_build_control.cpp.
// CEP:WHY: TIR is the frontend representation feeding LLVM emission (TTH-005 section 32 amendment); safe ordinary arithmetic must lower to checked opcodes with a defined panic path (TTH-003 section 4.1.1), never to silently wrapping LLVM adds.
// CEP:CLASS: CEP-1
// CEP:STATUS: complete
// CEP:FAILURE: emits lower/type/name diagnostics through the sink; emitters mark arena_failed on arena exhaustion, which the module build (tir_build_decl.cpp) reports as driver_capacity_exceeded.
// CEP:ASSUMES: the type checker and borrow checker accepted the program. Parser field conventions (per construct in the lowering units): expr.literal_kind carries a scalar sema::TypeKind or the base|suffix<<8 encoding, 0 = context-typed; expr_match carries arms as MatchArm nodes or arg Exprs with bind_pattern=args[i].lhs; expr_method_call uses callee=receiver and name_id=method text; break/return values ride lhs with rhs as fallback; statement nodes with expression kinds are Expr allocations. Mismatches surface as loud diagnostics, never silent mislowering.
// CEP:COST: one arena allocation per instruction; vector growth bounded by the parse-depth-limited AST.
// CEP:EVIDENCE: tests/unit/ir/tir_test.cpp instruction, panic, scope, and defer cases.

#include "tether/ir/tir.hpp"

#include <cstddef>
#include <new>
#include <string_view>
#include <utility>
#include <vector>

namespace tether::ir {
namespace {

// Statement-level classifier replacing ast::is_expression, whose definition is
// owned by no translation unit; lowering must not depend on absent symbols.
// The AST lists expression kinds contiguously from expr_literal to expr_block.
[[maybe_unused]] [[nodiscard]] auto node_kind_is_expression(ast::NodeKind kind) noexcept -> bool {
    return kind >= ast::NodeKind::expr_literal && kind <= ast::NodeKind::expr_block;
}

}  // namespace

// ---------------------------------------------------------------------------
// Diagnostics, values, blocks, instructions.
// ---------------------------------------------------------------------------

// CEP:WHAT: Emits one lower-stage error diagnostic for the given range and counts it.
// CEP:WHY: Per-function lowering failures funnel through one counted path so the module build can report any error.
// CEP:STATUS: complete
// CEP:FAILURE: none; always emits through the sink.
// CEP:ASSUMES: sink and errors are wired by build before any lowering.
// CEP:COST: O(1).
// CEP:EVIDENCE: tests/unit/ir/tir_test.cpp diagnostic cases.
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

// CEP:WHAT: Allocates the next function-scoped value id stamped with the given type.
// CEP:WHY: Deterministic value numbering keeps emitted IR and golden output stable.
// CEP:STATUS: complete
// CEP:FAILURE: none; the builder-owned counter increments monotonically.
// CEP:ASSUMES: next_value_id is wired by build and shared across the lowering units.
// CEP:COST: O(1).
// CEP:EVIDENCE: tests/unit/ir/tir_test.cpp value-id cases.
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

// CEP:WHAT: Appends an empty pending block and returns its id in creation order.
// CEP:WHY: Deterministic block numbering keeps the CFG walk and emission stable.
// CEP:STATUS: complete
// CEP:FAILURE: none; block ids are creation-ordered, which the fixed walk relies on.
// CEP:ASSUMES: pending was cleared for the current function by the module build.
// CEP:COST: amortized O(1).
// CEP:EVIDENCE: tests/unit/ir/tir_test.cpp control-flow cases.
auto TirBuilder::FunctionState::new_block() noexcept -> std::uint32_t {
    pending.emplace_back();
    return static_cast<std::uint32_t>(pending.size() - 1U);
}

// CEP:WHAT: Points the insert cursor at the given block and clears its terminated flag.
// CEP:WHY: Emitters append to the current block; joins and backedges must re-arm emission after a terminator.
// CEP:STATUS: complete
// CEP:FAILURE: none; the caller owns block validity.
// CEP:ASSUMES: the block id came from new_block.
// CEP:COST: O(1).
// CEP:EVIDENCE: tests/unit/ir/tir_test.cpp control-flow cases.
auto TirBuilder::FunctionState::switch_to(std::uint32_t block) noexcept -> void {
    current_block = block;
    current_terminated = false;
}

// CEP:WHAT: Appends one instruction to the current block, skipping null instructions.
// CEP:WHY: Arena exhaustion surfaces as null instructions that must not enter the block.
// CEP:STATUS: complete
// CEP:FAILURE: none; null instructions are dropped and arena_failed carries the capacity report.
// CEP:ASSUMES: current_block indexes a live pending block.
// CEP:COST: amortized O(1).
// CEP:EVIDENCE: tests/unit/ir/tir_test.cpp instruction cases.
auto TirBuilder::FunctionState::append(TirInstruction* instruction) noexcept -> void {
    if (instruction != nullptr) {
        pending[current_block].push_back(instruction);
    }
}

// CEP:WHAT: Appends one instruction to the named pending block, skipping null instructions.
// CEP:WHY: Panic epilogues and join stores must target blocks other than the current insert block.
// CEP:STATUS: complete
// CEP:FAILURE: none; null instructions are dropped and arena_failed carries the capacity report.
// CEP:ASSUMES: the block id indexes a live pending block.
// CEP:COST: amortized O(1).
// CEP:EVIDENCE: tests/unit/ir/tir_test.cpp panic-call case.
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

// CEP:WHAT: Emits a binary instruction producing a fresh result value.
// CEP:WHY: Arithmetic, comparison, and bitwise forms share one three-address shape for emission.
// CEP:STATUS: complete
// CEP:FAILURE: arena failure marks arena_failed and returns id 0.
// CEP:ASSUMES: operands are parameters or block-defined values; opcode and type pairing was checked upstream.
// CEP:COST: one arena allocation.
// CEP:EVIDENCE: tests/unit/ir/tir_test.cpp arithmetic cases.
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

// CEP:WHAT: Emits a const_int instruction carrying the raw bit pattern.
// CEP:WHY: Integer constants feed literals, offsets, and discriminants through one instruction form.
// CEP:STATUS: complete
// CEP:FAILURE: arena failure marks arena_failed and returns id 0.
// CEP:ASSUMES: the result type is a scalar kind; bit interpretation belongs to the caller.
// CEP:COST: one arena allocation.
// CEP:EVIDENCE: tests/unit/ir/tir_test.cpp literal cases.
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

// CEP:WHAT: Emits a const_bool instruction typed as the canonical bool.
// CEP:WHY: Conditions and trap flags share one bool type so emission builds i1 uniformly.
// CEP:STATUS: complete
// CEP:FAILURE: arena failure marks arena_failed and returns id 0.
// CEP:ASSUMES: none; the type is constructed locally.
// CEP:COST: one arena allocation.
// CEP:EVIDENCE: tests/unit/ir/tir_test.cpp literal cases.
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

// CEP:WHAT: Emits a load from the pointer operand with a byte offset.
// CEP:WHY: Field reads and join-cell loads share the documented const_bits offset protocol.
// CEP:STATUS: complete
// CEP:FAILURE: arena failure marks arena_failed and returns id 0.
// CEP:ASSUMES: the pointer is parameter- or block-defined; the offset stays within the pointee layout.
// CEP:COST: one arena allocation.
// CEP:EVIDENCE: tests/unit/ir/tir_test.cpp field and join cases.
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

// CEP:WHAT: Emits a store of the value operand to the pointer with a byte offset and flags.
// CEP:WHY: Field writes and join-cell stores share the offset/flags protocol emission must honor.
// CEP:STATUS: complete
// CEP:FAILURE: arena failure marks arena_failed and emits nothing.
// CEP:ASSUMES: the pointer is defined; store flags follow the join protocol documented in tir.hpp.
// CEP:COST: one arena allocation.
// CEP:EVIDENCE: tests/unit/ir/tir_test.cpp field and join cases.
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

// CEP:WHAT: Emits an unconditional branch and marks the current block terminated.
// CEP:WHY: Single-successor edges close blocks so later emitters cannot append past a terminator.
// CEP:STATUS: complete
// CEP:FAILURE: arena failure marks arena_failed and leaves the block unterminated.
// CEP:ASSUMES: the target block exists.
// CEP:COST: one arena allocation.
// CEP:EVIDENCE: tests/unit/ir/tir_test.cpp control-flow cases.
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

// CEP:WHAT: Emits the conditional branch; lhs = condition, target_block = true edge, rhs.id = false edge.
// CEP:WHY: One two-edge decision form keeps emission mechanical and the CFG deterministic; the encoding is documented in tir.hpp.
// CEP:STATUS: complete
// CEP:FAILURE: arena failure marks arena_failed and leaves the block unterminated.
// CEP:ASSUMES: both target blocks exist; the false edge rides rhs.id per the documented protocol.
// CEP:COST: one arena allocation.
// CEP:EVIDENCE: tests/unit/ir/tir_test.cpp branch cases.
// CEP:ID: TIR-106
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

// CEP:WHAT: Emits the unreachable terminator and marks the block terminated.
// CEP:WHY: Diverging tails (non-unit fall-through, panic paths) must end in an explicit terminator.
// CEP:STATUS: complete
// CEP:FAILURE: arena failure marks arena_failed and leaves the block unterminated.
// CEP:ASSUMES: the caller decided the tail cannot fall through.
// CEP:COST: one arena allocation.
// CEP:EVIDENCE: tests/unit/ir/tir_test.cpp panic-call case.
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
    constexpr std::uint64_t k_reasons[k_panic_reason_count] = {k_panic_overflow,
                                                               k_panic_divide_by_zero,
                                                               k_panic_shift_excess};
    TirType reason_type{};
    reason_type.kind = sema::TypeKind::i32;
    TirType unit_type{};
    for (std::size_t index = 0; index < k_panic_reason_count; ++index) {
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

// CEP:WHAT: Finds the visible binding for a name id, scanning scopes innermost-first.
// CEP:WHY: Shadowing must resolve to the most recent declaration deterministically.
// CEP:STATUS: complete
// CEP:FAILURE: returns nullptr when no open scope declares the name.
// CEP:ASSUMES: scopes were pushed innermost-last by push_scope.
// CEP:COST: O(scope depth times bindings per scope).
// CEP:EVIDENCE: tests/unit/ir/tir_test.cpp identifier cases.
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

// CEP:WHAT: Opens one lexical scope recording the current defer base as its boundary.
// CEP:WHY: Pop must know where this scope's defers start so unwinding runs exactly the inner defers.
// CEP:STATUS: complete
// CEP:FAILURE: none; growth is bounded by parse depth.
// CEP:ASSUMES: paired with pop_scope.
// CEP:COST: amortized O(1).
// CEP:EVIDENCE: tests/unit/ir/tir_test.cpp defer case.
auto TirBuilder::FunctionState::push_scope() noexcept -> void {
    Scope scope{};
    scope.defer_base = defers.size();
    scopes.push_back(scope);
}

// CEP:WHAT: Closes the innermost scope after running its unspent defers to the recorded base.
// CEP:WHY: Lexical exit must unwind defers registered in the scope exactly once (TTH-005 region destruction).
// CEP:STATUS: complete
// CEP:FAILURE: defer lowering diagnostics propagate through the sink.
// CEP:ASSUMES: scopes may be empty; the call is then a no-op.
// CEP:COST: O(defers registered in the scope).
// CEP:EVIDENCE: tests/unit/ir/tir_test.cpp defer case.
auto TirBuilder::FunctionState::pop_scope() noexcept -> void {
    if (scopes.empty()) {
        return;
    }
    const std::size_t base = scopes.back().defer_base;
    run_defers_to(base);
    scopes.pop_back();
}

// CEP:WHAT: Projects a sema type into a TirType by kind, name id, and array length.
// CEP:WHY: Lowering and emission consume one shared type shape; a single mapping keeps them aligned.
// CEP:STATUS: complete
// CEP:FAILURE: none; the fieldwise copy cannot fail.
// CEP:ASSUMES: the sema type is resolved; scalar name ids survive as-is.
// CEP:COST: O(1).
// CEP:EVIDENCE: tests/unit/ir/tir_test.cpp type-mapping cases.
[[nodiscard]] auto TirBuilder::FunctionState::tir_type_from_sema(
    const sema::Type& type) noexcept -> TirType {
    TirType resolved{};
    resolved.kind = type.kind;
    resolved.name_id = type.name_id;
    resolved.array_length = type.array_length;
    return resolved;
}

// CEP:WHAT: Returns the canonical bool TirType.
// CEP:WHY: Conditions and trap flags share one type so emission builds i1 uniformly.
// CEP:STATUS: complete
// CEP:FAILURE: none; constant construction.
// CEP:ASSUMES: sema::TypeKind::bool_ is the scalar bool kind.
// CEP:COST: O(1).
// CEP:EVIDENCE: tests/unit/ir/tir_test.cpp condition cases.
[[nodiscard]] auto TirBuilder::FunctionState::bool_type() const noexcept -> TirType {
    TirType type{};
    type.kind = sema::TypeKind::bool_;
    return type;
}

}  // namespace tether::ir
