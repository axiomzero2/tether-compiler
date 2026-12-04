// CEP:FILE: cold/sema/typecheck_pattern.cpp
// CEP:WHAT: Pattern, match, and statement-form checking: pattern destructuring and shape verification, match exhaustiveness with per-arm coverage, let/const/static declarations, defer capture verification, blocks, and statement dispatch (TTH-003, TTH-016).
// CEP:WHY: Patterns bind scrutinee structure and matches must cover every variant; statement forms own the no-inference and unused-value rules; keeping them with the pattern machinery keeps binding registration and coverage in one reviewed place.
// CEP:CLASS: CEP-1
// CEP:STATUS: complete
// CEP:FAILURE: emits type_*/match_*/name_* diagnostics through the state sink; unknown forms yield the error type without registering bindings.
// CEP:ASSUMES: declaration registration (phase one) completed before any body is checked; expression and call checking arrive through typecheck_internal.hpp.
// CEP:COST: O(pattern + statement size) per pass with linear variant scans per match.
// CEP:EVIDENCE: unit tests tests/unit/sema/typecheck_test.cpp pattern, match, statement, and defer cases.

#include "tether/sema/typecheck.hpp"
#include "tether/sema/typecheck_internal.hpp"

#include "tether/sema/names.hpp"

#include <vector>

namespace tether::sema {

namespace {

// CEP:WHAT: Collects identifier operands of a defer action in deterministic source order.
// CEP:WHY: Defer capture modes apply positionally to the identifiers referenced by the action (TTH-016-OQ-034).
// CEP:STATUS: complete
// CEP:FAILURE: none.
// CEP:ASSUMES: nested statement blocks inside the action are not traversed.
// CEP:COST: O(action nodes).
// CEP:EVIDENCE: defer capture tests.
auto collect_capture_idents(const ast::Expr& expr, std::vector<std::uint32_t>& captures) noexcept -> void {
    switch (expr.kind) {
    case ast::NodeKind::expr_ident:
        captures.push_back(expr.name_id);
        return;
    case ast::NodeKind::expr_field:
    case ast::NodeKind::expr_index:
    case ast::NodeKind::expr_unary:
    case ast::NodeKind::expr_cast:
    case ast::NodeKind::expr_conversion:
    case ast::NodeKind::expr_copy:
    case ast::NodeKind::expr_drop:
    case ast::NodeKind::expr_question:
    case ast::NodeKind::expr_return:
        if (expr.lhs != nullptr) {
            collect_capture_idents(*expr.lhs, captures);
        }
        return;
    case ast::NodeKind::expr_binary:
    case ast::NodeKind::expr_assign:
        if (expr.lhs != nullptr) {
            collect_capture_idents(*expr.lhs, captures);
        }
        if (expr.rhs != nullptr) {
            collect_capture_idents(*expr.rhs, captures);
        }
        return;
    case ast::NodeKind::expr_call:
    case ast::NodeKind::expr_method_call:
        if (expr.callee != nullptr) {
            collect_capture_idents(*expr.callee, captures);
        }
        for (std::uint32_t index = 0U; index < expr.arg_count; index += 1U) {
            if (expr.args != nullptr && expr.args[index] != nullptr) {
                collect_capture_idents(*expr.args[index], captures);
            }
        }
        return;
    default:
        return;
    }
}

// CEP:WHAT: Registers the bindings of one pattern against a determined scrutinee type.
// CEP:WHY: Pattern bindings take their type from the scrutinee structure; annotations must accept it.
// CEP:STATUS: complete
// CEP:FAILURE: emits type_mismatch for shape violations and name errors for unknown fields or variants.
// CEP:ASSUMES: the scrutinee type is canonical.
// CEP:COST: O(pattern size).
// CEP:EVIDENCE: pattern tests.
// CEP:ID: SEMA-306
auto destructure_pattern(TypeCheckState& state, const ast::Pattern& pattern, Type* scrutinee) noexcept -> void {
    if (scrutinee == nullptr) {
        scrutinee = state.error_type;
    }
    switch (pattern.kind) {
    case ast::NodeKind::pattern_wildcard:
        return;
    case ast::NodeKind::pattern_binding: {
        Type* binding = scrutinee;
        if (pattern.pattern_type != nullptr) {
            binding = canonical_type(state, *pattern.pattern_type);
            check_assignable(state, binding, scrutinee, pattern.range);
        }
        static_cast<void>(register_binding(state, pattern.name_id, binding, pattern.is_mut, pattern.range));
        return;
    }
    case ast::NodeKind::pattern_tuple: {
        if (scrutinee->kind != TypeKind::tuple || scrutinee->arg_count != pattern.field_count) {
            emit_diag(state, core::DiagId::type_mismatch, pattern.range);
            return;
        }
        for (std::uint32_t index = 0U; index < pattern.field_count; index += 1U) {
            if (pattern.fields != nullptr && pattern.fields[index] != nullptr) {
                destructure_pattern(state, *pattern.fields[index],
                                    scrutinee->args != nullptr ? scrutinee->args[index] : state.error_type);
            }
        }
        return;
    }
    case ast::NodeKind::pattern_struct: {
        const StructInfo* info = struct_by_name(state, scrutinee->name_id);
        if (scrutinee->kind != TypeKind::struct_ || info == nullptr) {
            emit_diag(state, core::DiagId::type_mismatch, pattern.range);
            return;
        }
        for (std::uint32_t index = 0U; index < pattern.field_count; index += 1U) {
            const std::uint32_t field_name = pattern.field_names != nullptr ? pattern.field_names[index] : 0U;
            const ast::Pattern* sub = pattern.fields != nullptr ? pattern.fields[index] : nullptr;
            bool found = false;
            for (std::size_t probe = 0U; probe < info->field_name_ids.size(); probe += 1U) {
                if (info->field_name_ids[probe] == field_name && sub != nullptr) {
                    destructure_pattern(state, *sub, info->field_types[probe]);
                    found = true;
                }
            }
            if (!found) {
                emit_diag(state, core::DiagId::name_undefined, pattern.range);
            }
        }
        return;
    }
    case ast::NodeKind::pattern_reference:
        if (scrutinee->kind == TypeKind::ref_shared || scrutinee->kind == TypeKind::ref_mut) {
            destructure_pattern(state, *pattern.left, scrutinee->element);
            return;
        }
        emit_diag(state, core::DiagId::type_mismatch, pattern.range);
        return;
    case ast::NodeKind::pattern_at:
        if (pattern.left != nullptr) {
            destructure_pattern(state, *pattern.left, scrutinee);
        }
        if (pattern.right != nullptr) {
            destructure_pattern(state, *pattern.right, scrutinee);
        }
        return;
    case ast::NodeKind::pattern_or:
        if (pattern.left != nullptr) {
            destructure_pattern(state, *pattern.left, scrutinee);
        }
        if (pattern.right != nullptr) {
            destructure_pattern(state, *pattern.right, scrutinee);
        }
        return;
    case ast::NodeKind::pattern_path:
    case ast::NodeKind::pattern_literal:
    case ast::NodeKind::pattern_range:
        return;
    default:
        return;
    }
}

// CEP:WHAT: Marks which enum variants an arm's pattern and guard structure can cover.
// CEP:WHY: Exhaustiveness needs a deterministic per-arm coverage contribution.
// CEP:STATUS: complete
// CEP:FAILURE: none.
// CEP:ASSUMES: variant lists come from the scrutinee's enum record.
// CEP:COST: O(pattern size).
// CEP:EVIDENCE: exhaustiveness tests.
auto mark_covered(TypeCheckState& state, const ast::Pattern& pattern, Type* scrutinee,
                  std::vector<bool>& covered, bool& irrefutable) noexcept -> void {
    if (scrutinee == nullptr) {
        scrutinee = state.error_type;
    }
    switch (pattern.kind) {
    case ast::NodeKind::pattern_wildcard:
    case ast::NodeKind::pattern_binding:
        for (std::size_t index = 0U; index < covered.size(); index += 1U) {
            covered[index] = true;
        }
        irrefutable = true;
        return;
    case ast::NodeKind::pattern_path: {
        const EnumInfo* info = enum_by_name(state, scrutinee->name_id);
        if (info == nullptr) {
            return;
        }
        for (std::size_t index = 0U; index < info->variants.size(); index += 1U) {
            if (info->variants[index].name_id == pattern.name_id) {
                covered[index] = true;
            }
        }
        return;
    }
    case ast::NodeKind::pattern_or:
        if (pattern.left != nullptr) {
            mark_covered(state, *pattern.left, scrutinee, covered, irrefutable);
        }
        if (pattern.right != nullptr) {
            mark_covered(state, *pattern.right, scrutinee, covered, irrefutable);
        }
        return;
    case ast::NodeKind::pattern_at:
        if (pattern.right != nullptr) {
            mark_covered(state, *pattern.right, scrutinee, covered, irrefutable);
        }
        return;
    case ast::NodeKind::pattern_reference:
        if (pattern.left != nullptr && scrutinee->kind == TypeKind::ref_shared) {
            Type* element = scrutinee->element;
            mark_covered(state, *pattern.left, element, covered, irrefutable);
        }
        return;
    default:
        return;
    }
}

}

// CEP:WHAT: Verifies one pattern against the scrutinee type without registering bindings.
// CEP:WHY: Exhaustiveness and shape checking must be separable from binding registration for guards.
// CEP:STATUS: complete
// CEP:FAILURE: emits type_mismatch for shape violations and name errors for unknown variants or fields.
// CEP:ASSUMES: the scrutinee type is canonical.
// CEP:COST: O(pattern size).
// CEP:EVIDENCE: pattern tests.
// CEP:ID: SEMA-313
auto check_pattern_shape(TypeCheckState& state, const ast::Pattern& pattern, Type* scrutinee) noexcept -> void {
    if (scrutinee == nullptr) {
        scrutinee = state.error_type;
    }
    switch (pattern.kind) {
    case ast::NodeKind::pattern_binding:
    case ast::NodeKind::pattern_tuple:
    case ast::NodeKind::pattern_struct:
    case ast::NodeKind::pattern_reference:
    case ast::NodeKind::pattern_at:
    case ast::NodeKind::pattern_or:
        destructure_pattern(state, pattern, scrutinee);
        return;
    case ast::NodeKind::pattern_path: {
        if (scrutinee->kind != TypeKind::enum_ || enum_by_name(state, scrutinee->name_id) == nullptr) {
            emit_diag(state, core::DiagId::type_mismatch, pattern.range);
            return;
        }
        const EnumInfo* info = enum_by_name(state, scrutinee->name_id);
        for (const EnumVariantInfo& variant : info->variants) {
            if (variant.name_id != pattern.name_id) {
                continue;
            }
            if (variant.payload_types.size() != pattern.field_count) {
                emit_diag(state, core::DiagId::type_mismatch, pattern.range);
                return;
            }
            for (std::uint32_t index = 0U; index < pattern.field_count; index += 1U) {
                if (pattern.fields != nullptr && pattern.fields[index] != nullptr) {
                    destructure_pattern(state, *pattern.fields[index], variant.payload_types[index]);
                }
            }
            return;
        }
        emit_diag(state, core::DiagId::name_undefined, pattern.range);
        return;
    }
    case ast::NodeKind::pattern_literal:
        if (!is_integer(scrutinee->kind) && !is_floating(scrutinee->kind)
            && scrutinee->kind != TypeKind::char_ && scrutinee->kind != TypeKind::bool_) {
            emit_diag(state, core::DiagId::type_mismatch, pattern.range);
        }
        return;
    case ast::NodeKind::pattern_range:
        if (!is_integer(scrutinee->kind)) {
            emit_diag(state, core::DiagId::type_mismatch, pattern.range);
        }
        return;
    case ast::NodeKind::pattern_wildcard:
        return;
    default:
        return;
    }
}

// CEP:WHAT: Types a match expression: per-arm pattern shape, guards, uniform arm types, and exhaustiveness.
// CEP:WHY: Matches must cover the scrutinee or carry a wildcard; arm values feed the enclosing context (TTH-016).
// CEP:STATUS: complete
// CEP:FAILURE: emits match_not_exhaustive, match_unreachable_arm, type_mismatch, and effect diagnostics.
// CEP:ASSUMES: parser filled lhs=scrutinee and arms[i].pattern/.guard/.body.
// CEP:COST: O(arms x pattern size).
// CEP:EVIDENCE: match tests.
// CEP:ID: SEMA-307
auto check_match_expression(TypeCheckState& state, const ast::Expr& match_expr, const Type* expected) noexcept -> Type* {
    Type* scrutinee = match_expr.lhs != nullptr ? check_expression(state, *match_expr.lhs, nullptr) : state.error_type;
    Type* result = nullptr;
    std::vector<bool> covered;
    bool irrefutable_seen = false;
    if (scrutinee->kind == TypeKind::enum_) {
        const EnumInfo* info = enum_by_name(state, scrutinee->name_id);
        covered.assign(info != nullptr ? info->variants.size() : 0U, false);
    }
    for (std::uint32_t index = 0U; index < match_expr.arm_count; index += 1U) {
        const ast::MatchArm* arm = match_expr.arms != nullptr ? match_expr.arms[index] : nullptr;
        if (arm == nullptr) {
            continue;
        }
        if (irrefutable_seen && arm->pattern != nullptr && arm->pattern->kind != ast::NodeKind::pattern_wildcard) {
            emit_diag(state, core::DiagId::match_unreachable_arm, arm->range);
        }
        push_scope(state);
        if (arm->pattern != nullptr) {
            check_pattern_shape(state, *arm->pattern, scrutinee);
        }
        if (arm->guard != nullptr) {
            Type* guard_type = check_expression(state, *arm->guard, primitive_scalar(state, TypeKind::bool_));
            if (guard_type == nullptr || guard_type->kind != TypeKind::bool_) {
                emit_diag(state, core::DiagId::type_mismatch, arm->guard->range);
            }
            check_call_effects(state, arm->guard_effects_mask, arm->range);
        }
        Type* body_type = arm->body != nullptr ? check_expression(state, *arm->body, expected) : state.unit_type;
        pop_scope(state);
        if (result == nullptr) {
            result = body_type;
        } else if (!type_equivalent(result, body_type)) {
            emit_diag(state, core::DiagId::type_mismatch, arm->range);
        }
        if (arm->pattern != nullptr) {
            mark_covered(state, *arm->pattern, scrutinee, covered, irrefutable_seen);
            if (arm->pattern->kind == ast::NodeKind::pattern_wildcard
                || arm->pattern->kind == ast::NodeKind::pattern_binding) {
                irrefutable_seen = true;
            }
        }
    }
    for (const bool flag : covered) {
        if (!flag) {
            emit_diag(state, core::DiagId::match_not_exhaustive, match_expr.range);
            break;
        }
    }
    if (result != nullptr) {
        return result;
    }
    return expected != nullptr ? const_cast<Type*>(expected) : state.unit_type;
}

// CEP:WHAT: Checks a let, const, or static local declaration for annotation, initialization, and transfer mode.
// CEP:WHY: No-inference, unsized-local, and explicit-move rules all bind at the declaration site.
// CEP:STATUS: complete
// CEP:FAILURE: emits type_no_inference, type_unsized_local, type_mismatch, and type_implicit_conversion.
// CEP:ASSUMES: the enclosing declaration's lifetime scope covers the annotation.
// CEP:COST: O(initializer size).
// CEP:EVIDENCE: no-inference and conversion tests.
// CEP:ID: SEMA-104
auto check_var_declaration(TypeCheckState& state, const ast::VarDecl& decl) noexcept -> void {
    if (builtin::is_reserved_name(decl.name_id)) {
        emit_diag(state, core::DiagId::parse_reserved_construct, decl.range);
    }
    Type* declared = nullptr;
    if (decl.declared_type == nullptr && !decl.is_let_underscore) {
        emit_diag(state, core::DiagId::type_no_inference, decl.range);
    } else if (decl.declared_type != nullptr) {
        declared = canonical_type(state, *decl.declared_type);
        check_sized_position(state, declared, decl.range);
    }
    if (decl.initializer == nullptr) {
        if (decl.pattern != nullptr && declared != nullptr) {
            destructure_pattern(state, *decl.pattern, declared);
        } else {
            static_cast<void>(register_binding(state, decl.name_id, declared, decl.is_mut, decl.range));
        }
        return;
    }
    const Type* initializer_type = check_expression(state, *decl.initializer, declared);
    if (decl.declared_type != nullptr) {
        check_assignable(state, declared, initializer_type, decl.initializer->range);
        if (!is_copy_type(state, declared) && is_place_expression(*decl.initializer) && !decl.is_let_underscore) {
            emit_diag(state, core::DiagId::type_mismatch, decl.initializer->range);
        }
    }
    if (decl.pattern != nullptr && declared != nullptr) {
        destructure_pattern(state, *decl.pattern, declared);
    } else {
        static_cast<void>(register_binding(state, decl.name_id, declared, decl.is_mut, decl.range));
    }
}

// CEP:WHAT: Checks a defer statement: action expression and positional capture modes.
// CEP:WHY: Deferred cleanup registers an explicit ownership transfer with declared capture modes.
// CEP:STATUS: complete
// CEP:FAILURE: emits type_mismatch for capture-count mismatches and non-copyable copy captures.
// CEP:ASSUMES: capture names appear as identifiers inside the action tree in walk order.
// CEP:COST: O(action nodes + captures).
// CEP:EVIDENCE: defer tests.
// CEP:ID: SEMA-105
auto check_defer_statement(TypeCheckState& state, const ast::DeferStmt& defer) noexcept -> void {
    if (defer.action != nullptr) {
        static_cast<void>(check_expression(state, *defer.action, nullptr));
    }
    std::vector<std::uint32_t> captures{};
    if (defer.action != nullptr) {
        collect_capture_idents(*defer.action, captures);
    }
    if (captures.size() != static_cast<std::size_t>(defer.capture_count)) {
        emit_diag(state, core::DiagId::type_mismatch, defer.range);
        return;
    }
    for (std::uint32_t index = 0U; index < defer.capture_count; index += 1U) {
        const ast::CaptureMode mode = defer.capture_modes[index];
        if (mode != ast::CaptureMode::copy || captures[index] >= builtin::kFirstUserNameId) {
            continue;
        }
        const LocalBinding* binding = lookup_binding(state, captures[index]);
        if (binding != nullptr && !is_copy_type(state, binding->type)) {
            emit_diag(state, core::DiagId::type_mismatch, defer.range);
        }
    }
}

// CEP:WHAT: Checks a block: opens its statements in order, then evaluates the tail expression.
// CEP:WHY: Block value semantics come from the final expression; without one the block is unit.
// CEP:STATUS: complete
// CEP:FAILURE: emits the diagnostics of each contained statement or expression.
// CEP:ASSUMES: the caller pushed a scope for statement contexts.
// CEP:COST: O(block contents).
// CEP:EVIDENCE: block value tests.
auto check_block(TypeCheckState& state, const ast::Block& block, const Type* expected) noexcept -> Type* {
    for (std::uint32_t index = 0U; index < block.statement_count; index += 1U) {
        const ast::Node* statement = block.statements[index];
        if (statement != nullptr) {
            check_statement(state, *statement);
        }
    }
    if (block.tail_expr == nullptr) {
        return state.unit_type;
    }
    Type* tail_type = check_expression(state, *block.tail_expr, expected);
    if (expected != nullptr && tail_type != nullptr && tail_type->kind != TypeKind::error
        && expected->kind != TypeKind::error) {
        check_assignable(state, expected, tail_type, block.tail_expr->range);
    }
    return tail_type;
}

// CEP:WHAT: Checks one statement and dispatches by node kind.
// CEP:WHY: Statements are the only non-expression body forms; expression-kind statements flow through the same expression checker so effects and unused-value rules still apply.
// CEP:STATUS: complete
// CEP:FAILURE: emits the diagnostics of the dispatched form.
// CEP:ASSUMES: statement nodes are var/const/static declarations, defer, blocks, or expression-shaped nodes (the parser lowers `expr;` to the expression node itself).
// CEP:COST: O(statement size).
// CEP:EVIDENCE: statement tests across typecheck and borrow suites.
// CEP:ID: SEMA-312
auto check_statement(TypeCheckState& state, const ast::Node& statement) noexcept -> void {
    const bool is_expression_statement = statement.kind == ast::NodeKind::expr_stmt
        || (statement.kind >= ast::NodeKind::expr_literal && statement.kind <= ast::NodeKind::expr_block);
    if (is_expression_statement) {
        const ast::Expr* expression = static_cast<const ast::Expr*>(&statement);
        // The parser wraps terminated expression statements in an expr_stmt
        // node whose lhs carries the payload expression (the same contract the
        // borrow walker and TIR builder unwrap); the payload is what gets
        // checked, so statement-position assignments, calls, and returns keep
        // their full type, conversion, and effect rules.
        if (statement.kind == ast::NodeKind::expr_stmt && expression->lhs != nullptr) {
            expression = expression->lhs;
        }
        const Type* produced = check_expression(state, *expression, nullptr);
        if (produced != nullptr && produced->kind != TypeKind::unit && produced->kind != TypeKind::never
            && !is_copy_type(state, produced)) {
            emit_diag(state, core::DiagId::unused_owned_value, statement.range);
        }
        return;
    }
    switch (statement.kind) {
    case ast::NodeKind::let_stmt:
    case ast::NodeKind::var_decl:
    case ast::NodeKind::const_decl:
    case ast::NodeKind::static_decl:
        // The parser emits let_stmt for let statements; var_decl is the
        // declaration-position spelling. Both carry the VarDecl layout.
        check_var_declaration(state, static_cast<const ast::VarDecl&>(statement));
        return;
    case ast::NodeKind::defer_stmt:
        check_defer_statement(state, static_cast<const ast::DeferStmt&>(statement));
        return;
    case ast::NodeKind::block:
        push_scope(state);
        static_cast<void>(check_block(state, static_cast<const ast::Block&>(statement), nullptr));
        pop_scope(state);
        return;
    default:
        return;
    }
}

}
