// CEP:FILE: cold/ir/tir_build_control.cpp
// CEP:WHAT: TirBuilder control-flow lowering: short-circuit logical operators, if/else chains, match decision chains with guards and bindings, loop and while headers with labeled break/continue, return, and question-operator propagation with the result-cell join protocol.
// CEP:WHY: Conditional joins need one flagged cell, exactly one flagged store per predecessor edge, and a merge block that opens with the join load so emission can build phis; ordinary control flow must map to explicit CFG blocks with deterministic ids (TTH-005 section 32 amendment).
// CEP:CLASS: CEP-1
// CEP:STATUS: complete
// CEP:FAILURE: unsupported constructs emit lower_unsupported_construct; edge cell-type mismatches emit type_mismatch; every failure is a counted diagnostic.
// CEP:ASSUMES: the type checker accepted the construct (match exhaustiveness included). expr_if uses lhs=condition, body=then-block, rhs=else; expr_match carries arms either as MatchArm nodes (arms/arm_count) or as arg Exprs with bind_pattern=pattern, lhs=body, rhs=guard; loop labels ride has_label/label_id on loop, break, and continue nodes; break/continue values ride lhs with rhs as fallback.
// CEP:COST: O(control-flow size) with one arena allocation per instruction; joins allocate one entry-hoisted cell.
// CEP:EVIDENCE: tests/unit/ir/tir_test.cpp join, loop, match, and question cases.

#include "tether/ir/tir.hpp"

#include <cstddef>
#include <utility>
#include <vector>

namespace tether::ir {

namespace {

// CEP:WHAT: Normalizes a match expression's arm list into pattern, guard, and body views.
// CEP:WHY: The parser may encode arms as MatchArm nodes or as argument expressions; one normalization keeps the decision-chain lowering single-pathed.
// CEP:STATUS: complete
// CEP:FAILURE: returns false when neither encoding is present or an arm slot is missing.
// CEP:ASSUMES: the expression encoding carries the guard in rhs, the body in lhs, and the pattern in bind_pattern.
// CEP:COST: O(arms).
// CEP:EVIDENCE: tests/unit/ir/tir_test.cpp match cases.
// CEP:ID: TIR-150
struct MatchArmView {
    const ast::Pattern* pattern = nullptr;
    const ast::Expr* guard = nullptr;
    const ast::Expr* body = nullptr;
};
[[nodiscard]] auto collect_match_arms(const ast::Expr& expr,
                                      std::vector<MatchArmView>& arms) noexcept -> bool {
    if (expr.arms != nullptr && expr.arm_count != 0U) {
        for (std::uint32_t index = 0; index < expr.arm_count; ++index) {
            const ast::MatchArm* arm = expr.arms[index];
            if (arm == nullptr || arm->pattern == nullptr || arm->body == nullptr) {
                return false;
            }
            arms.push_back(MatchArmView{arm->pattern, arm->guard, arm->body});
        }
        return true;
    }
    if (expr.args != nullptr && expr.arg_count != 0U) {
        for (std::uint32_t index = 0; index < expr.arg_count; ++index) {
            const ast::Expr* arm = expr.args[index];
            if (arm == nullptr || arm->bind_pattern == nullptr || arm->lhs == nullptr) {
                return false;
            }
            arms.push_back(MatchArmView{arm->bind_pattern, arm->rhs, arm->lhs});
        }
        return true;
    }
    return false;
}

}

// ---------------------------------------------------------------------------
// Logical operators and if/else.
// ---------------------------------------------------------------------------

// CEP:WHAT: Lowers && and || with explicit short-circuit blocks and a flagged join cell.
// CEP:WHY: Logical operators must not evaluate the right operand unconditionally; the join protocol gives emission the phi.
// CEP:STATUS: complete
// CEP:FAILURE: none beyond operand diagnostics.
// CEP:ASSUMES: operands are of bool type (checked upstream).
// CEP:COST: two blocks plus a join cell.
// CEP:EVIDENCE: tests/unit/ir/tir_test.cpp short-circuit cases.
// CEP:ID: TIR-151
[[nodiscard]] auto TirBuilder::FunctionState::lower_short_circuit(
    const ast::Expr& expr, ast::BinaryOp op) noexcept -> ExprResult {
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
    store_join_value(short_result, cell, has_cell, cell_type, has_type, expr.range);
    if (!current_terminated) {
        emit_br(merge_block);
    }
    switch_to(rhs_block);
    ExprResult rhs = lower_expr(*expr.rhs, bool_type());
    store_join_value(rhs, cell, has_cell, cell_type, has_type, expr.range);
    if (!current_terminated) {
        emit_br(merge_block);
    }
    switch_to(merge_block);
    ExprResult result = load_join_value(cell, has_cell, cell_type);
    result.terminated = false;
    return result;
}

// CEP:WHAT: Lowers an if expression with explicit then, else, and merge blocks and a flagged join cell.
// CEP:WHY: Conditional joins need one store per edge so emission builds a phi of the arm values; else-if chains nest through recursive dispatch.
// CEP:STATUS: complete
// CEP:FAILURE: missing else with a value-producing then emits lower_unsupported_construct.
// CEP:ASSUMES: lhs=condition, body=then block, rhs=else per the parser convention.
// CEP:COST: two blocks plus a merge.
// CEP:EVIDENCE: tests/unit/ir/tir_test.cpp if cases.
// CEP:ID: TIR-152
[[nodiscard]] auto TirBuilder::FunctionState::lower_if(const ast::Expr& expr) noexcept
    -> ExprResult {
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
    store_join_value(then_result, cell, has_cell, cell_type, has_type, expr.range);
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
        store_join_value(else_result, cell, has_cell, cell_type, has_type, expr.range);
        if (!current_terminated) {
            emit_br(merge_block);
        }
    } else {
        if (!then_result.is_void && !then_result.terminated) {
            fail(core::DiagId::lower_unsupported_construct, expr.range);
        }
        // An else-less if still falls through its empty else edge into the
        // merge block; without this edge the else block has no terminator.
        if (!current_terminated) {
            emit_br(merge_block);
        }
    }

    switch_to(merge_block);
    ExprResult result = load_join_value(cell, has_cell, cell_type);
    result.terminated = false;
    return result;
}

// ---------------------------------------------------------------------------
// Match.
// ---------------------------------------------------------------------------

[[nodiscard]] auto TirBuilder::FunctionState::match_pattern_constant(
    const ast::Pattern& pattern, const TirType& scrutinee) noexcept -> TirValue {
    TirType type = scrutinee;
    if (type.kind == sema::TypeKind::unit || type.kind == sema::TypeKind::error) {
        type.kind = sema::TypeKind::u32;
    }
    std::uint64_t bits = pattern.integer_value;
    if (pattern.pattern_type != nullptr &&
        pattern.pattern_type->kind == ast::NodeKind::type_path) {
        const TirType annotated =
            resolve_named(pattern.pattern_type->name_id, pattern.range);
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

// CEP:WHAT: Lowers a match expression into a decision chain of comparisons per arm in source order, with guard branches, binding arms, wildcard arms, and a flagged join cell.
// CEP:WHY: Match arms need explicit CFG edges in source order; guards become conditional branches on the arm body; exhaustiveness is checked upstream so the final chain block lowers to unreachable defensively.
// CEP:STATUS: complete
// CEP:FAILURE: non-literal non-binding patterns and missing arm slots emit lower_unsupported_construct.
// CEP:ASSUMES: the scrutinee value stays live across the chain; pattern bindings bind the whole scrutinee value.
// CEP:COST: O(arms) blocks plus the merge.
// CEP:EVIDENCE: tests/unit/ir/tir_test.cpp match cases; conformance positive case.
// CEP:ID: TIR-153
[[nodiscard]] auto TirBuilder::FunctionState::lower_match(const ast::Expr& expr) noexcept
    -> ExprResult {
    if (expr.lhs == nullptr) {
        return lower_unsupported(expr);
    }
    std::vector<MatchArmView> arms{};
    if (!collect_match_arms(expr, arms) || arms.empty()) {
        return lower_unsupported(expr);
    }
    const ExprResult scrutinee = lower_expr_at(*expr.lhs, TirType{});
    const std::uint32_t merge_block = new_block();
    TirValue cell{};
    TirType cell_type{};
    bool has_cell = false;
    bool has_type = false;
    std::uint32_t next_test = new_block();
    // The scrutinee block must fall into the first arm test; without this
    // edge the predecessor block of the chain is left without a terminator.
    if (!current_terminated) {
        emit_br(next_test);
    }
    switch_to(next_test);
    const std::size_t arm_total = arms.size();
    for (std::size_t arm_index = 0; arm_index < arm_total; ++arm_index) {
        const MatchArmView& arm = arms[arm_index];
        const bool last_arm = arm_index + 1U == arm_total;
        std::uint32_t body_block = 0;
        std::uint32_t chain_block = new_block();
        push_scope();
        const ast::Pattern& pattern = *arm.pattern;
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
            if (arm.guard != nullptr) {
                const std::uint32_t guard_block = new_block();
                emit_cond_branch(equals, guard_block, chain_block);
                switch_to(guard_block);
                const ExprResult guard = lower_expr(*arm.guard, bool_type());
                if (!current_terminated) {
                    emit_cond_branch(guard.value, body_block, chain_block);
                }
            } else {
                emit_cond_branch(equals, body_block, chain_block);
            }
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
        ExprResult arm_result = lower_expr(*arm.body, TirType{});
        pop_scope();
        store_join_value(arm_result, cell, has_cell, cell_type, has_type, expr.range);
        if (!current_terminated) {
            emit_br(merge_block);
        }
        switch_to(chain_block);
        static_cast<void>(last_arm);
    }
    if (!current_terminated) {
        emit_unreachable();
    }
    switch_to(merge_block);
    ExprResult result = load_join_value(cell, has_cell, cell_type);
    result.terminated = false;
    return result;
}

// ---------------------------------------------------------------------------
// Loops, labeled break/continue, return.
// ---------------------------------------------------------------------------

// CEP:WHAT: Lowers loop and while expressions with header, body, and merge blocks, the back edge, labeled loop contexts, and break-value join cells.
// CEP:WHY: Loops are the only backward edges in safe Tether; break values flow through the same join protocol as if/match; labels let break/continue target enclosing loops.
// CEP:STATUS: complete
// CEP:FAILURE: for loops emit lower_unsupported_construct (no iterator protocol in 0.1).
// CEP:ASSUMES: lhs=condition for while, body=body block; loop labels ride has_label/label_id.
// CEP:COST: two blocks plus a merge per loop.
// CEP:EVIDENCE: tests/unit/ir/tir_test.cpp loop cases.
// CEP:ID: TIR-154
[[nodiscard]] auto TirBuilder::FunctionState::lower_loop_expr(const ast::Expr& expr) noexcept
    -> ExprResult {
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
    context.label_id = expr.has_label ? expr.label_id : 0U;
    context.defer_depth = defers.size();
    loops.push_back(context);
    push_scope();
    static_cast<void>(lower_block_value(*static_cast<const ast::Block*>(expr.body)));
    pop_scope();
    const bool has_cell = loops.back().has_cell;
    const TirValue cell = loops.back().cell;
    const TirType cell_type = loops.back().cell_type;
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

// CEP:WHAT: Lowers break, storing an optional break value into the loop's join cell and honoring loop labels.
// CEP:WHY: Labeled break must target the matching enclosing loop's exit block; break values ride the same result-cell protocol as expression joins.
// CEP:STATUS: complete
// CEP:FAILURE: break outside a loop or with an unknown label emits lower_unsupported_construct; mismatched break-value cell types emit type_mismatch.
// CEP:ASSUMES: the break value is lowered before the target context is resolved so nested loops cannot invalidate the context pointer.
// CEP:COST: one store plus one branch.
// CEP:EVIDENCE: tests/unit/ir/tir_test.cpp loop and labeled-break cases.
// CEP:ID: TIR-155
[[nodiscard]] auto TirBuilder::FunctionState::lower_break(const ast::Expr& expr) noexcept
    -> ExprResult {
    if (loops.empty()) {
        return lower_unsupported(expr);
    }
    const ast::Expr* value = expr.lhs != nullptr ? expr.lhs : expr.rhs;
    const bool outer_has_cell = loops.back().has_cell;
    const TirType outer_cell_type = loops.back().cell_type;
    ExprResult result{};
    if (value != nullptr) {
        result = lower_expr_at(*value, outer_has_cell ? outer_cell_type : TirType{});
    }
    LoopContext* context = nullptr;
    for (std::size_t depth = loops.size(); depth > 0; --depth) {
        LoopContext& candidate = loops[depth - 1U];
        if (expr.has_label) {
            if (candidate.label_id == expr.label_id) {
                context = &candidate;
                break;
            }
            continue;
        }
        context = &candidate;
        break;
    }
    if (context == nullptr) {
        return lower_unsupported(expr);
    }
    if (value != nullptr && !result.is_void && result.value.id != 0) {
        if (!context->has_cell) {
            context->cell = emit_alloca(result.type, k_flag_result_cell);
            context->cell_type = result.type;
            context->has_cell = true;
        } else if (context->cell_type.kind != result.type.kind) {
            fail(core::DiagId::type_mismatch, expr.range);
            ExprResult error{};
            error.type.kind = sema::TypeKind::error;
            return error;
        }
        emit_store(context->cell, result.value, 0, k_flag_result_store);
    }
    run_defers_to(context->defer_depth);
    emit_br(context->break_block);
    ExprResult terminated{};
    terminated.type.kind = sema::TypeKind::never;
    terminated.terminated = true;
    return terminated;
}

// CEP:WHAT: Lowers continue, branching to the matching loop's header and honoring labels.
// CEP:WHY: Continue edges close the loop back edge through the header so the condition re-evaluates.
// CEP:STATUS: complete
// CEP:FAILURE: continue outside a loop or with an unknown label emits lower_unsupported_construct.
// CEP:ASSUMES: no pending loop-context pointers across the defer run.
// CEP:COST: one branch.
// CEP:EVIDENCE: tests/unit/ir/tir_test.cpp loop cases.
// CEP:ID: TIR-156
[[nodiscard]] auto TirBuilder::FunctionState::lower_continue(const ast::Expr& expr) noexcept
    -> ExprResult {
    if (loops.empty()) {
        return lower_unsupported(expr);
    }
    std::size_t target = loops.size();
    for (std::size_t depth = loops.size(); depth > 0; --depth) {
        if (!expr.has_label || loops[depth - 1U].label_id == expr.label_id) {
            target = depth - 1U;
            break;
        }
    }
    if (target == loops.size()) {
        return lower_unsupported(expr);
    }
    const std::size_t defer_depth = loops[target].defer_depth;
    const std::uint32_t continue_block = loops[target].continue_block;
    run_defers_to(defer_depth);
    emit_br(continue_block);
    ExprResult terminated{};
    terminated.type.kind = sema::TypeKind::never;
    terminated.terminated = true;
    return terminated;
}

// CEP:WHAT: Lowers return with its operand list and the enclosing scope's defers.
// CEP:WHY: Explicit returns carry the value through the documented ret operand protocol; defers run on every exit edge.
// CEP:STATUS: complete
// CEP:FAILURE: none beyond operand diagnostics.
// CEP:ASSUMES: break/return values ride lhs with rhs as fallback.
// CEP:COST: one ret plus defer bodies.
// CEP:EVIDENCE: tests/unit/ir/tir_test.cpp return cases.
// CEP:ID: TIR-157
[[nodiscard]] auto TirBuilder::FunctionState::lower_return(const ast::Expr& expr) noexcept
    -> ExprResult {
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

// ---------------------------------------------------------------------------
// Question-operator propagation.
// ---------------------------------------------------------------------------

// CEP:WHAT: Lowers `?` on enum-shaped values: a discriminant test against the success variant (Ok/Some default to their declared discriminant, otherwise 0), an error edge that returns the error value, and a success edge through the flagged join cell.
// CEP:WHY: Propagation must be explicit control flow so emission sees the trap edge; the join protocol keeps the success value uniform with other joins.
// CEP:STATUS: complete
// CEP:FAILURE: non-enum operands emit lower_unsupported_construct; 0.1 TIR carries no payload extraction, so the error path returns the scrutinee value itself.
// CEP:ASSUMES: enum discriminants were collected in declaration order; payload-less enums compare by whole value.
// CEP:COST: one comparison, two blocks, one join cell.
// CEP:EVIDENCE: tests/unit/ir/tir_test.cpp question cases.
// CEP:ID: TIR-158
[[nodiscard]] auto TirBuilder::FunctionState::lower_question(const ast::Expr& expr) noexcept
    -> ExprResult {
    if (expr.lhs == nullptr) {
        return lower_unsupported(expr);
    }
    const ExprResult operand = lower_expr_at(*expr.lhs, TirType{});
    if (operand.is_void || operand.value.id == 0 ||
        operand.type.kind != sema::TypeKind::enum_) {
        return lower_unsupported(expr);
    }
    const std::uint64_t success_discriminant =
        enum_success_discriminant(operand.type.name_id);
    const TirValue success_constant = emit_const_int(success_discriminant, operand.type);
    const TirValue test =
        emit_binary(TirOpcode::cmp_eq, operand.value, success_constant, bool_type());
    const std::uint32_t ok_block = new_block();
    const std::uint32_t err_block = new_block();
    const std::uint32_t merge_block = new_block();
    emit_cond_branch(test, ok_block, err_block);
    switch_to(err_block);
    run_defers_to(0);
    emit_return(operand.value, true);
    switch_to(ok_block);
    const TirValue cell = emit_alloca(operand.type, k_flag_result_cell);
    emit_store(cell, operand.value, 0, k_flag_result_store);
    emit_br(merge_block);
    switch_to(merge_block);
    ExprResult result = load_join_value(cell, true, operand.type);
    result.terminated = false;
    return result;
}


// ---------------------------------------------------------------------------
// Type resolution, named-type lookup, and the result-cell join protocol.
// ---------------------------------------------------------------------------

// CEP:WHAT: Resolves a declaration name to its TIR type using the struct, enum, union, and learned-kind tables.
// CEP:WHY: Named nominal types carry their kind from the declaration tables so aggregate layout and enum discriminants resolve without inference.
// CEP:STATUS: complete
// CEP:FAILURE: unknown names emit type_unknown and return the error kind, which downstream lowering rejects loudly.
// CEP:ASSUMES: populate tables ran before any function body lowering.
// CEP:COST: O(table size) per lookup.
// CEP:EVIDENCE: tests/unit/ir/tir_test.cpp named-type cases.
// CEP:ID: TIR-160
auto TirBuilder::FunctionState::resolve_named(std::uint32_t name_id,
                                              const core::SourceRange& range) noexcept -> TirType {
    TirType resolved{};
    for (const StructEntry& entry : structs) {
        if (entry.name_id == name_id) {
            resolved.kind = sema::TypeKind::struct_;
            resolved.name_id = name_id;
            return resolved;
        }
    }
    for (const EnumEntry& entry : enums) {
        if (entry.name_id == name_id) {
            resolved.kind = sema::TypeKind::enum_;
            resolved.name_id = name_id;
            return resolved;
        }
    }
    for (const std::uint32_t union_id : union_ids) {
        if (union_id == name_id) {
            resolved.kind = sema::TypeKind::union_;
            resolved.name_id = name_id;
            return resolved;
        }
    }
    for (const auto& [learned_id, kind] : learned_kinds) {
        if (learned_id == name_id) {
            resolved.kind = kind;
            resolved.name_id = name_id;
            return resolved;
        }
    }
    fail(core::DiagId::type_unknown, range);
    resolved.kind = sema::TypeKind::error;
    return resolved;
}

// CEP:WHAT: Resolves a source type expression onto the canonical TIR type recursively.
// CEP:WHY: Every declaration and conversion needs one canonical lowering type; primitives match through the name-text hook, aggregates through the declaration tables.
// CEP:STATUS: complete
// CEP:FAILURE: unknown names or missing elements return the error kind; recursion depth is bounded by the parse limit.
// CEP:ASSUMES: the resolver hook can render primitive spellings.
// CEP:COST: O(type expression size).
// CEP:EVIDENCE: tests/unit/ir/tir_test.cpp type-resolution cases.
// CEP:ID: TIR-161
auto TirBuilder::FunctionState::resolve_type(const ast::TypeExpr* type_expr) noexcept -> TirType {
    TirType resolved{};
    if (type_expr == nullptr) {
        resolved.kind = sema::TypeKind::error;
        return resolved;
    }
    switch (type_expr->kind) {
    case ast::NodeKind::type_path: {
        std::string_view text;
        if (resolver != nullptr && resolver(resolver_context, type_expr->name_id, &text)) {
            for (const auto& mapping : k_primitive_names) {
                if (mapping.text == text) {
                    resolved.kind = mapping.kind;
                    return resolved;
                }
            }
        }
        return resolve_named(type_expr->name_id, type_expr->range);
    }
    case ast::NodeKind::type_generic:
        resolved.kind = sema::TypeKind::generic_param;
        resolved.name_id = type_expr->name_id;
        return resolved;
    case ast::NodeKind::type_ref:
    case ast::NodeKind::type_ptr: {
        resolved.kind = type_expr->kind == ast::NodeKind::type_ref
            ? (type_expr->is_mut ? sema::TypeKind::ref_mut : sema::TypeKind::ref_shared)
            : sema::TypeKind::raw_ptr;
        resolved.name_id = type_expr->name_id;
        if (type_expr->element != nullptr) {
            TirType* element = arena->make<TirType>();
            if (element == nullptr) {
                arena_failed = true;
                resolved.kind = sema::TypeKind::error;
                return resolved;
            }
            *element = resolve_type(type_expr->element);
            resolved.element = element;
        }
        return resolved;
    }
    case ast::NodeKind::type_array:
        resolved.kind = sema::TypeKind::array;
        resolved.array_length = type_expr->const_value;
        if (type_expr->element != nullptr) {
            TirType* element = arena->make<TirType>();
            if (element == nullptr) {
                arena_failed = true;
                resolved.kind = sema::TypeKind::error;
                return resolved;
            }
            *element = resolve_type(type_expr->element);
            resolved.element = element;
        }
        return resolved;
    case ast::NodeKind::type_slice:
        resolved.kind = sema::TypeKind::slice;
        if (type_expr->element != nullptr) {
            TirType* element = arena->make<TirType>();
            if (element == nullptr) {
                arena_failed = true;
                resolved.kind = sema::TypeKind::error;
                return resolved;
            }
            *element = resolve_type(type_expr->element);
            resolved.element = element;
        }
        return resolved;
    case ast::NodeKind::type_tuple:
        resolved.kind = sema::TypeKind::tuple;
        return resolved;
    case ast::NodeKind::type_fn_ptr:
        resolved.kind = sema::TypeKind::fn_ptr;
        return resolved;
    case ast::NodeKind::type_unit:
        resolved.kind = sema::TypeKind::unit;
        return resolved;
    case ast::NodeKind::type_never:
        resolved.kind = sema::TypeKind::never;
        return resolved;
    default:
        resolved.kind = sema::TypeKind::error;
        return resolved;
    }
}

// CEP:WHAT: Returns the success discriminant of an enum (the first declared variant).
// CEP:WHY: The question operator and enum matches branch on the success variant, whose value must match the declaration order (Ok/Some first).
// CEP:STATUS: complete
// CEP:FAILURE: unknown enums return zero, which is the implicit first-variant value.
// CEP:ASSUMES: implicit discriminants count from zero in declaration order.
// CEP:COST: O(enums).
// CEP:EVIDENCE: tests/unit/ir/tir_test.cpp question-discriminant case.
// CEP:ID: TIR-162
auto TirBuilder::FunctionState::enum_success_discriminant(std::uint32_t enum_name_id) noexcept
    -> std::uint64_t {
    for (const EnumEntry& entry : enums) {
        if (entry.name_id == enum_name_id && !entry.variants.empty()) {
            return entry.variants.front().discriminant;
        }
    }
    return 0U;
}

// CEP:WHAT: Stores one branch result into the join cell, allocating the flagged cell on first store.
// CEP:WHY: Every predecessor edge of a value-producing join stores exactly once so emission can replace the merge load with a phi (k_flag_result_cell protocol).
// CEP:STATUS: complete
// CEP:FAILURE: terminated branches store nothing because their edge never reaches the merge; void branches leave the cell untouched.
// CEP:ASSUMES: all storing branches produce the same type (checked upstream).
// CEP:COST: one cell allocation per join plus one store per edge.
// CEP:EVIDENCE: tests/unit/ir/tir_test.cpp join-cell cases.
// CEP:ID: TIR-163
auto TirBuilder::FunctionState::store_join_value(ExprResult& result, TirValue& cell, bool& has_cell,
                                                 TirType& cell_type, bool& has_type,
                                                 const core::SourceRange& range) noexcept -> void {
    if (result.is_void || result.terminated) {
        return;
    }
    if (!has_cell) {
        cell = emit_alloca(result.type, k_flag_result_cell);
        if (cell.id == 0U) {
            return;
        }
        has_cell = true;
        cell_type = result.type;
        has_type = true;
    }
    emit_store(cell, result.value, 0, k_flag_result_store);
    static_cast<void>(range);
}

// CEP:WHAT: Loads the join value at the merge block after all edge stores.
// CEP:WHY: The merge load of the flagged cell is the phi-defining instruction; void joins carry no value.
// CEP:STATUS: complete
// CEP:FAILURE: a missing cell yields a void result; emission keeps the alloca/store/load form rather than fabricating a phi.
// CEP:ASSUMES: called exactly once per join, with the merge block current.
// CEP:COST: one load.
// CEP:EVIDENCE: tests/unit/ir/tir_test.cpp join-load cases.
// CEP:ID: TIR-164
auto TirBuilder::FunctionState::load_join_value(TirValue cell, bool has_cell,
                                                TirType cell_type) noexcept -> ExprResult {
    ExprResult result{};
    if (!has_cell || cell.id == 0U) {
        result.is_void = true;
        result.type = cell_type;
        return result;
    }
    result.value = emit_load(cell, cell_type, 0);
    result.type = cell_type;
    result.is_void = false;
    return result;
}

// CEP:WHAT: Lowers one block as a value-producing expression with its own scope and tail expression.
// CEP:WHY: Block expressions produce their final expression's value (TTH-016 section 3); scope exit runs deferred cleanup in reverse registration order.
// CEP:STATUS: complete
// CEP:FAILURE: statement diagnostics propagate through the sink; a missing tail yields a void result.
// CEP:ASSUMES: statements are parser-produced nodes; the current block is live.
// CEP:COST: O(block size).
// CEP:EVIDENCE: tests/unit/ir/tir_test.cpp block-expression cases.
// CEP:ID: TIR-165
auto TirBuilder::FunctionState::lower_block_value(const ast::Block& block) noexcept -> ExprResult {
    push_scope();
    for (std::uint32_t index = 0; index < block.statement_count; ++index) {
        const ast::Node* statement = block.statements != nullptr ? block.statements[index] : nullptr;
        if (statement != nullptr) {
            lower_statement(*statement);
        }
    }
    ExprResult result{};
    if (block.tail_expr != nullptr) {
        TirType expected{};
        expected.kind = sema::TypeKind::error;
        result = lower_expr(*block.tail_expr, expected);
    } else {
        result.is_void = true;
    }
    pop_scope();
    return result;
}


// ---------------------------------------------------------------------------
// Statements.
// ---------------------------------------------------------------------------

// CEP:WHAT: Lowers one statement node by dispatching to its construct handler.
// CEP:WHY: The statement walk is the deterministic backbone of body lowering; expression-valued statements flow through the expression unit.
// CEP:STATUS: complete
// CEP:FAILURE: unsupported statement kinds emit lower_unsupported_construct.
// CEP:ASSUMES: expression statements are expr_stmt wrappers with the payload in lhs (or bare expression nodes).
// CEP:COST: O(statement size).
// CEP:EVIDENCE: tests/unit/ir/tir_test.cpp statement cases.
// CEP:ID: TIR-166
auto TirBuilder::FunctionState::lower_statement(const ast::Node& node) noexcept -> void {
    switch (node.kind) {
    case ast::NodeKind::let_stmt:
    case ast::NodeKind::var_decl:
    case ast::NodeKind::const_decl:
    case ast::NodeKind::static_decl:
        lower_var_decl(static_cast<const ast::VarDecl&>(node));
        return;
    case ast::NodeKind::defer_stmt:
        lower_defer(static_cast<const ast::DeferStmt&>(node));
        return;
    case ast::NodeKind::block:
        static_cast<void>(lower_block_value(static_cast<const ast::Block&>(node)));
        return;
    default:
        break;
    }
    if (ast::is_expression(node.kind)) {
        TirType expected{};
        expected.kind = sema::TypeKind::error;
        static_cast<void>(lower_expr(static_cast<const ast::Expr&>(node), expected));
        return;
    }
    if (node.kind == ast::NodeKind::expr_stmt) {
        // expr_stmt wrappers carry their payload in lhs per the parser contract.
        const auto& stmt = static_cast<const ast::Expr&>(node);
        if (stmt.lhs != nullptr) {
            TirType expected{};
            expected.kind = sema::TypeKind::error;
            static_cast<void>(lower_expr(*stmt.lhs, expected));
        }
        return;
    }
    fail(core::DiagId::lower_unsupported_construct, node.range);
}

// CEP:WHAT: Lowers one let, var, const, or static declaration into a binding with its initializer.
// CEP:WHY: Mutable bindings own an entry-hoisted cell; immutable ones bind their value directly; the declared type is authoritative (no inference).
// CEP:STATUS: complete
// CEP:FAILURE: unresolvable types and arena exhaustion emit diagnostics through the shared failure path.
// CEP:ASSUMES: the declared type is always present (parser and typechecker enforce it).
// CEP:COST: O(initializer size) plus one cell per mutable binding.
// CEP:EVIDENCE: tests/unit/ir/tir_test.cpp binding cases.
// CEP:ID: TIR-167
auto TirBuilder::FunctionState::lower_var_decl(const ast::VarDecl& var) noexcept -> void {
    const TirType declared = resolve_type(var.declared_type);
    ExprResult initializer{};
    initializer.is_void = true;
    if (var.initializer != nullptr) {
        initializer = lower_expr(*var.initializer, declared);
    }
    // Discarded bindings still evaluate the initializer.
    if (var.is_let_underscore || var.name_id == 0U) {
        return;
    }
    Binding binding{};
    binding.name_id = var.name_id;
    binding.type = declared;
    if (var.is_mut) {
        binding.direct = false;
        binding.value = emit_alloca(declared, 0);
        if (!initializer.is_void && initializer.value.id != 0U) {
            emit_store(binding.value, initializer.value, 0, 0);
        }
    } else {
        binding.direct = true;
        binding.value = initializer.value;
    }
    if (!scopes.empty()) {
        scopes.back().bindings.push_back(binding);
    }
}

// CEP:WHAT: Registers one defer action with the scope snapshot it will run against.
// CEP:WHY: Deferred cleanup runs against the captured bindings of its registration scope, exactly once per exit edge (TTH-004 section 10.7).
// CEP:STATUS: complete
// CEP:FAILURE: none beyond the action's own lowering at exit time.
// CEP:ASSUMES: the action is an expression node.
// CEP:COST: O(1) registration.
// CEP:EVIDENCE: tests/unit/ir/tir_test.cpp defer case.
// CEP:ID: TIR-168
auto TirBuilder::FunctionState::lower_defer(const ast::DeferStmt& defer) noexcept -> void {
    DeferItem item{};
    item.action = defer.action;
    item.snapshot = snapshot_scopes();
    item.spent = false;
    defers.push_back(std::move(item));
}

}  // namespace tether::ir
