// CEP:FILE: cold/ir/tir_build_expr.cpp
// CEP:WHAT: TirBuilder expression dispatch and operator lowering: the main expression dispatch, checked and wrapping arithmetic with panic edges, logical operands of short-circuit forms, unary operators including move, plain and compound assignment, and field access; literal, identifier, call, and cast paths live in tir_build_value.cpp.
// CEP:WHY: Ordinary integer arithmetic must lower to checked opcodes followed by a branch on the trap flag into the shared per-reason panic block (TTH-003 section 4.1.1); wrapping methods and floating ops lower without checks.
// CEP:CLASS: CEP-1
// CEP:STATUS: complete
// CEP:FAILURE: unsupported constructs and non-scalar operator operands emit lower_unsupported_construct; every failure is a counted diagnostic, never silent mislowering.
// CEP:ASSUMES: the type checker accepted the expression; if, match, loop, break, continue, return, and question dispatch to tir_build_control.cpp and tir_build_flow.cpp, and literal, identifier, call, and cast paths dispatch to tir_build_value.cpp.
// CEP:COST: O(expression size) with one arena allocation per instruction; checked sites add one branch and reuse the per-reason panic block.
// CEP:EVIDENCE: tests/unit/ir/tir_test.cpp arithmetic, unary, assignment, and field cases.

#include "tether/ir/tir.hpp"

#include <cstddef>

namespace tether::ir {
namespace {

// CEP:WHAT: Maps a binary arithmetic operator and operand kind to opcode and trap reason.
// CEP:WHY: Integer add/sub/mul/div/rem/shl/shr lower to checked opcodes with per-reason panic edges; floating operands lower to plain opcodes with no checks; bitwise forms never trap.
// CEP:STATUS: complete
// CEP:FAILURE: returns checked=false with opcode unreachable for unsupported combinations; callers emit lower_unsupported_construct.
// CEP:ASSUMES: the type checker rejected type-invalid operand/operator pairs.
// CEP:COST: O(1).
// CEP:EVIDENCE: tests/unit/ir/tir_test.cpp checked-arithmetic and float cases.
// CEP:ID: TIR-130
struct ArithPlan {
    TirOpcode opcode = TirOpcode::unreachable;
    std::uint64_t panic_reason = 0;
    bool valid = false;
};
[[nodiscard]] auto arith_plan_for(ast::BinaryOp op, sema::TypeKind kind) noexcept -> ArithPlan {
    ArithPlan plan{};
    if (sema::is_floating(kind)) {
        switch (op) {
        case ast::BinaryOp::add: plan.opcode = TirOpcode::add; break;
        case ast::BinaryOp::sub: plan.opcode = TirOpcode::sub; break;
        case ast::BinaryOp::mul: plan.opcode = TirOpcode::mul; break;
        case ast::BinaryOp::div: plan.opcode = TirOpcode::div; break;
        case ast::BinaryOp::rem: plan.opcode = TirOpcode::rem; break;
        default: return plan;
        }
        plan.valid = true;
        return plan;
    }
    switch (op) {
    case ast::BinaryOp::add:
        plan.opcode = TirOpcode::checked_add;
        plan.panic_reason = k_panic_overflow;
        break;
    case ast::BinaryOp::sub:
        plan.opcode = TirOpcode::checked_sub;
        plan.panic_reason = k_panic_overflow;
        break;
    case ast::BinaryOp::mul:
        plan.opcode = TirOpcode::checked_mul;
        plan.panic_reason = k_panic_overflow;
        break;
    case ast::BinaryOp::div:
        plan.opcode = TirOpcode::checked_div;
        plan.panic_reason = k_panic_divide_by_zero;
        break;
    case ast::BinaryOp::rem:
        plan.opcode = TirOpcode::checked_rem;
        plan.panic_reason = k_panic_divide_by_zero;
        break;
    case ast::BinaryOp::shl:
        plan.opcode = TirOpcode::checked_shl;
        plan.panic_reason = k_panic_shift_excess;
        break;
    case ast::BinaryOp::shr:
        plan.opcode = TirOpcode::checked_shr;
        plan.panic_reason = k_panic_shift_excess;
        break;
    case ast::BinaryOp::bit_and: plan.opcode = TirOpcode::bit_and; break;
    case ast::BinaryOp::bit_or: plan.opcode = TirOpcode::bit_or; break;
    case ast::BinaryOp::bit_xor: plan.opcode = TirOpcode::bit_xor; break;
    default: return plan;
    }
    plan.valid = true;
    return plan;
}

}

// ---------------------------------------------------------------------------
// Dispatch and unsupported constructs.
// ---------------------------------------------------------------------------

// CEP:WHAT: Reports one unsupported construct through the shared failure path and returns the error result.
// CEP:WHY: Every construct gap funnels into one counted diagnostic so unsupported lowering is loud, never silent.
// CEP:STATUS: complete
// CEP:FAILURE: emits lower_unsupported_construct; the error kind propagates through the enclosing expression lowering.
// CEP:ASSUMES: callers treat the returned error result as terminal for the expression.
// CEP:COST: O(1).
// CEP:EVIDENCE: tests/unit/ir/tir_test.cpp dispatch cases; counted-diagnostic behavior in tests/unit/core/diag_test.cpp.
[[nodiscard]] auto TirBuilder::FunctionState::lower_unsupported(const ast::Expr& expr) noexcept
    -> ExprResult {
    fail(core::DiagId::lower_unsupported_construct, expr.range);
    ExprResult result{};
    result.type.kind = sema::TypeKind::error;
    return result;
}

// CEP:WHAT: Lowers one expression with an expected type, treating an expected unit type as "no expectation".
// CEP:WHY: Callers pass the contextual type when one exists and unit otherwise; one wrapper keeps the no-expectation encoding out of every call site.
// CEP:STATUS: complete
// CEP:FAILURE: none beyond the dispatched lowering's own diagnostics.
// CEP:ASSUMES: expected.kind == unit encodes "no expected type" across the lowering units.
// CEP:COST: O(1) dispatch.
// CEP:EVIDENCE: tests/unit/ir/tir_test.cpp expression cases.
[[nodiscard]] auto TirBuilder::FunctionState::lower_expr_at(const ast::Expr& expr,
                                                            const TirType& expected) noexcept
    -> ExprResult {
    if (expected.kind != sema::TypeKind::unit) {
        return lower_expr(expr, expected);
    }
    return lower_expr(expr, TirType{});
}

// CEP:WHAT: Main expression dispatch, mapping AST expression kinds to TIR sequences; dead code after a terminator opens a fresh block to keep every block well-formed.
// CEP:WHY: A single deterministic dispatch keeps parser-convention handling in one reviewed place.
// CEP:STATUS: complete
// CEP:FAILURE: unsupported constructs emit lower_unsupported_construct and return kind error.
// CEP:ASSUMES: parser field conventions documented in the file headers of the lowering units.
// CEP:COST: O(expression size).
// CEP:EVIDENCE: tests/unit/ir/tir_test.cpp; conformance positive case.
// CEP:ID: TIR-133
[[nodiscard]] auto TirBuilder::FunctionState::lower_expr(const ast::Expr& expr,
                                                         const TirType& expected) noexcept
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
    case ast::NodeKind::expr_question:
        return lower_question(expr);
    case ast::NodeKind::expr_cast:
    case ast::NodeKind::expr_conversion:
        return lower_cast(expr);
    case ast::NodeKind::expr_block:
    case ast::NodeKind::expr_unsafe:
        if (expr.body != nullptr) {
            return lower_block_value(*static_cast<const ast::Block*>(expr.body));
        }
        return lower_unsupported(expr);
    case ast::NodeKind::expr_copy:
    case ast::NodeKind::expr_drop: {
        const ExprResult inner = lower_expr_at(*expr.lhs, expected);
        if (inner.is_void || inner.value.id == 0) {
            return inner;
        }
        TirInstruction* instruction = make_instr();
        if (instruction == nullptr) {
            ExprResult error{};
            error.type.kind = sema::TypeKind::error;
            return error;
        }
        const bool is_copy = expr.kind == ast::NodeKind::expr_copy;
        instruction->opcode = is_copy ? TirOpcode::copy_value : TirOpcode::drop_owned;
        instruction->lhs = inner.value;
        TirType result_type{};
        result_type.kind = is_copy ? inner.type.kind : sema::TypeKind::unit;
        instruction->result = fresh_value(result_type);
        append(instruction);
        ExprResult result{};
        result.value = instruction->result;
        result.type = result_type;
        result.is_void = false;
        return result;
    }
    default:
        return lower_unsupported(expr);
    }
}

// The parser emits bare identifiers as expr_path (with self as the one
// expr_ident spelling); every place context must accept both forms.
[[nodiscard]] auto is_bare_name_expr(const ast::Expr& expr) noexcept -> bool {
    return expr.kind == ast::NodeKind::expr_ident || expr.kind == ast::NodeKind::expr_path;
}

// ---------------------------------------------------------------------------
// Arithmetic with the checked panic protocol.
// ---------------------------------------------------------------------------

// CEP:WHAT: Emits one checked arithmetic site: the flagged instruction plus a branch on the trap flag into the shared panic block for the reason.
// CEP:WHY: Overflow, division by zero, and shift excess must trap through tether_panic with the documented reason constants instead of wrapping silently.
// CEP:STATUS: complete
// CEP:FAILURE: arena exhaustion marks arena_failed and returns id 0.
// CEP:ASSUMES: the panic effect was validated on the containing function by the type checker; this lowering only materializes the validated trap path.
// CEP:COST: one instruction, one branch, and on first use one shared panic block per reason.
// CEP:EVIDENCE: tests/unit/ir/tir_test.cpp overflow-branch cases.
// CEP:ID: TIR-135
[[nodiscard]] auto TirBuilder::FunctionState::emit_checked_site(TirOpcode opcode, TirValue lhs,
                                                                TirValue rhs, TirType type,
                                                                std::uint64_t reason) noexcept
    -> TirValue {
    TirInstruction* instruction = make_instr();
    if (instruction == nullptr) {
        return TirValue{};
    }
    instruction->opcode = opcode;
    instruction->result = fresh_value(type);
    instruction->lhs = lhs;
    instruction->rhs = rhs;
    instruction->aux = fresh_value(bool_type());
    append(instruction);
    const std::uint32_t panic_block = panic_block_for(reason);
    const std::uint32_t ok_block = new_block();
    emit_cond_branch(instruction->aux, panic_block, ok_block);
    switch_to(ok_block);
    return instruction->result;
}

// CEP:WHAT: Lowers one arithmetic operator site through its plan, branching on the trap flag when the plan is checked.
// CEP:WHY: Binary and compound assignment share one operator plan so `a += b` keeps the exact panic shape of `a = a + b`.
// CEP:STATUS: complete
// CEP:FAILURE: invalid plans return id 0; callers emit lower_unsupported_construct.
// CEP:ASSUMES: operand values and result type come from the checked operands.
// CEP:COST: one instruction per site plus the branch for checked plans.
// CEP:EVIDENCE: tests/unit/ir/tir_test.cpp arithmetic and compound-assignment cases.
// CEP:ID: TIR-136
[[nodiscard]] auto TirBuilder::FunctionState::emit_arith_site(ast::BinaryOp op, TirValue lhs,
                                                              TirValue rhs, TirType type) noexcept
    -> TirValue {
    const ArithPlan plan = arith_plan_for(op, type.kind);
    if (!plan.valid) {
        return TirValue{};
    }
    if (plan.panic_reason != 0) {
        return emit_checked_site(plan.opcode, lhs, rhs, type, plan.panic_reason);
    }
    return emit_binary(plan.opcode, lhs, rhs, type);
}

// CEP:WHAT: Lowers binary operators: short-circuit forms delegate to the control unit, comparisons emit cmp opcodes, and arithmetic sites go through the shared arith plan with its panic edges.
// CEP:WHY: One operator mapping keeps &&, ||, comparisons, and checked arithmetic on their documented TIR shapes (TTH-003 section 4.1.1).
// CEP:STATUS: complete
// CEP:FAILURE: non-scalar operands and unmapped operators emit lower_unsupported_construct; invalid arith plans return the error kind.
// CEP:ASSUMES: operands are type-checked upstream; comparison operands share the left operand type.
// CEP:COST: O(1) instructions per operator site.
// CEP:EVIDENCE: tests/unit/ir/tir_test.cpp arithmetic and comparison cases.
// CEP:ID: TIR-146
[[nodiscard]] auto TirBuilder::FunctionState::lower_binary(const ast::Expr& expr,
                                                           const TirType& expected) noexcept
    -> ExprResult {
    const auto op = static_cast<ast::BinaryOp>(expr.binary_op);
    if (op == ast::BinaryOp::and_and || op == ast::BinaryOp::or_or) {
        return lower_short_circuit(expr, op);
    }
    const ExprResult lhs = lower_expr_at(*expr.lhs, expected);
    TirType operand_type = lhs.type;
    const ExprResult rhs = lower_expr_at(*expr.rhs, operand_type);
    if (!kind_is_scalar(operand_type.kind) && operand_type.kind != sema::TypeKind::enum_) {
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
    case ast::BinaryOp::sub:
    case ast::BinaryOp::mul:
    case ast::BinaryOp::div:
    case ast::BinaryOp::rem:
    case ast::BinaryOp::shl:
    case ast::BinaryOp::shr:
    case ast::BinaryOp::bit_and:
    case ast::BinaryOp::bit_or:
    case ast::BinaryOp::bit_xor:
        result.value = emit_arith_site(op, lhs.value, rhs.value, lhs.type);
        if (result.value.id == 0) {
            result.type.kind = sema::TypeKind::error;
        }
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

// ---------------------------------------------------------------------------
// Unary operators, assignment, fields.
// ---------------------------------------------------------------------------

// CEP:WHAT: Lowers unary operators: negation with checked underflow path, not, dereference, address-of, and move.
// CEP:WHY: Integer negation of the minimum value overflows, so it reuses the checked-subtract panic path; move marks an ownership transfer through move_value.
// CEP:STATUS: complete
// CEP:FAILURE: unsupported operators and non-place address-of targets emit lower_unsupported_construct.
// CEP:ASSUMES: deref operands are pointer/reference typed with an element type; addr_of applies to cell-backed locals only.
// CEP:COST: O(1) instructions per operator.
// CEP:EVIDENCE: tests/unit/ir/tir_test.cpp unary and move cases.
// CEP:ID: TIR-137
[[nodiscard]] auto TirBuilder::FunctionState::lower_unary(const ast::Expr& expr) noexcept
    -> ExprResult {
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
        result.value = emit_checked_site(TirOpcode::checked_sub, zero, operand.value,
                                         operand.type, k_panic_overflow);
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
    if (op == ast::UnaryOp::move_) {
        TirInstruction* instruction = make_instr();
        if (instruction == nullptr) {
            result.type.kind = sema::TypeKind::error;
            return result;
        }
        instruction->opcode = TirOpcode::move_value;
        instruction->result = fresh_value(operand.type);
        instruction->lhs = operand.value;
        append(instruction);
        result.value = instruction->result;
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
        if (expr.lhs == nullptr || !is_bare_name_expr(*expr.lhs)) {
            return lower_unsupported(expr);
        }
        Binding* binding = find_binding(expr.lhs->name_id);
        if (binding == nullptr || binding->direct) {
            return lower_unsupported(expr);
        }
        TirType ref_type{};
        ref_type.kind = sema::TypeKind::ref_shared;
        ref_type.element = binding->type.element;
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
// CEP:ASSUMES: targets are local variables or single-level struct fields of locals backed by cells.
// CEP:COST: O(1) instructions per assignment plus the checked-site branch.
// CEP:EVIDENCE: tests/unit/ir/tir_test.cpp assignment cases.
// CEP:ID: TIR-138
[[nodiscard]] auto TirBuilder::FunctionState::lower_assign(const ast::Expr& expr) noexcept
    -> ExprResult {
    if (expr.lhs == nullptr) {
        return lower_unsupported(expr);
    }
    if (is_bare_name_expr(*expr.lhs)) {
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
        if (!is_bare_name_expr(base)) {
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

// CEP:WHAT: Lowers one assignment into a target cell: plain stores, and compound read-modify-write through the checked arith-site plan at the byte offset.
// CEP:WHY: Compound assignment must reuse the checked operators so overflow keeps its defined panic path (TTH-003), and field targets need the layout offset attached to the load and store.
// CEP:STATUS: complete
// CEP:FAILURE: failed operand lowering or an invalid arith plan emits lower_unsupported_construct through the error kind.
// CEP:ASSUMES: the target cell exists and dominates the store; compound assign operators map onto their BinaryOp spellings.
// CEP:COST: O(1) instructions per assignment plus the checked-site branch.
// CEP:EVIDENCE: tests/unit/ir/tir_test.cpp assignment cases.
// CEP:ID: TIR-147
[[nodiscard]] auto TirBuilder::FunctionState::lower_assign_into(TirValue cell,
                                                                const TirType& struct_type,
                                                                std::uint64_t offset,
                                                                const ast::Expr& expr) noexcept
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
    const auto binary_op = static_cast<ast::BinaryOp>(
        op == ast::AssignOp::sub ? ast::BinaryOp::sub
        : op == ast::AssignOp::mul ? ast::BinaryOp::mul
        : op == ast::AssignOp::div ? ast::BinaryOp::div
        : op == ast::AssignOp::rem ? ast::BinaryOp::rem
        : op == ast::AssignOp::bit_and ? ast::BinaryOp::bit_and
        : op == ast::AssignOp::bit_or ? ast::BinaryOp::bit_or
        : op == ast::AssignOp::bit_xor ? ast::BinaryOp::bit_xor
        : op == ast::AssignOp::shl ? ast::BinaryOp::shl
        : op == ast::AssignOp::shr ? ast::BinaryOp::shr
                                   : ast::BinaryOp::add);
    const TirValue current = emit_load(cell, target_type, offset);
    const ExprResult rhs = lower_expr_at(*expr.rhs, target_type);
    if (current.id == 0 || rhs.is_void || rhs.value.id == 0) {
        result.type.kind = sema::TypeKind::error;
        return result;
    }
    const TirValue updated = emit_arith_site(binary_op, current, rhs.value, target_type);
    if (updated.id == 0) {
        fail(core::DiagId::lower_unsupported_construct, expr.range);
        result.type.kind = sema::TypeKind::error;
        return result;
    }
    emit_store(cell, updated, offset, 0);
    return result;
}

// CEP:WHAT: Lowers a struct field read into an offset load of the base binding's cell.
// CEP:WHY: Field access needs the C-layout offset and declared field type from the struct table so loads match the layout emission expects.
// CEP:STATUS: complete
// CEP:FAILURE: non-variable bases and unknown fields emit lower_unsupported_construct or name_undefined.
// CEP:ASSUMES: the base is a cell-backed local binding; struct entries carry resolved field offsets and types.
// CEP:COST: O(fields) for the offset lookup plus one load.
// CEP:EVIDENCE: tests/unit/ir/tir_test.cpp field access case.
// CEP:ID: TIR-148
[[nodiscard]] auto TirBuilder::FunctionState::lower_field(const ast::Expr& expr) noexcept
    -> ExprResult {
    if (expr.lhs == nullptr || !is_bare_name_expr(*expr.lhs)) {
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

}  // namespace tether::ir
