// CEP:FILE: cold/ir/tir_build_flow.cpp
// CEP:WHAT: TirBuilder match and statement lowering: match decision chains with literal pattern constants, guard branches, binding arms, wildcard arms, and a flagged join cell, plus the statement scaffolding of block values, statement dispatch, let/var/const/static bindings, and defer registration.
// CEP:WHY: Match arms need explicit CFG edges in source order so guards and bindings branch deterministically before the flagged join, and the statement walk is the deterministic backbone of body lowering; both stay atomic and separate from the operator-heavy control unit.
// CEP:CLASS: CEP-1
// CEP:STATUS: complete
// CEP:FAILURE: non-literal non-binding patterns, missing arm slots, and unsupported statement kinds emit lower_unsupported_construct; unresolvable declared types and arena exhaustion emit diagnostics through the shared failure path; every failure is a counted diagnostic.
// CEP:ASSUMES: the type checker accepted the construct (match exhaustiveness included); expr_match carries arms either as MatchArm nodes (arms/arm_count) or as arg Exprs with bind_pattern=pattern, lhs=body, rhs=guard; expression statements flow through the expression unit.
// CEP:COST: O(match arms plus statement size) with one arena allocation per instruction; match joins allocate one entry-hoisted cell.
// CEP:EVIDENCE: tests/unit/ir/tir_test.cpp match, block-expression, statement, binding, and defer cases.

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
// Match.
// ---------------------------------------------------------------------------

// CEP:WHAT: Materializes the comparison constant of one literal match pattern against the scrutinee type.
// CEP:WHY: Literal arms compare the scrutinee against a constant of the scrutinee's own type, so char, bool, and annotated integer patterns must land on one deterministic TIR constant.
// CEP:STATUS: complete
// CEP:FAILURE: none; unresolvable pattern annotations fall back to the scrutinee type.
// CEP:ASSUMES: the pattern is a literal arm; unit and error scrutinee kinds degrade to u32 so the comparison stays well-typed.
// CEP:COST: O(1) plus one const_int instruction.
// CEP:EVIDENCE: tests/unit/ir/tir_test.cpp match decision chain case.
// CEP:ID: TIR-144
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
// Statements.
// ---------------------------------------------------------------------------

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
