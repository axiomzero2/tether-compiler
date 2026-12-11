// CEP:FILE: cold/sema/typecheck_expr.cpp
// CEP:WHAT: Expression checking core: the expression dispatcher plus operator forms (binary, unary, cast, assignment), control forms (if, loops, ranges), aggregates (struct literals, arrays, tuples, closures), and literal typing (TTH-003, TTH-016).
// CEP:WHY: One dispatcher funnels every expression kind; operator, control, and aggregate rules live with it so effect and conversion decisions stay in one reviewed place. Name resolution and call typing live in typecheck_call.cpp; patterns and statement forms in typecheck_pattern.cpp.
// CEP:CLASS: CEP-1
// CEP:STATUS: complete
// CEP:FAILURE: emits type_*/effect_*/name_*/unsafe_* diagnostics through the state sink; unknown constructs yield the error type.
// CEP:ASSUMES: declaration registration (phase one) completed before any body is checked; call and pattern helpers arrive through typecheck_internal.hpp.
// CEP:COST: O(AST nodes) per pass with one pool scan per produced type.
// CEP:EVIDENCE: unit tests tests/unit/sema/typecheck_test.cpp operator, control-flow, aggregate, and closure cases.

#include "tether/sema/typecheck.hpp"
#include "tether/sema/typecheck_internal.hpp"

#include "tether/sema/names.hpp"

#include "tether/core/limits.hpp"

#include <vector>

namespace tether::sema {

// CEP:WHAT: Reports whether an expression denotes a storage location.
// CEP:WHY: borrow, move, addr-of, and assignment operands must be places.
// CEP:STATUS: complete
// CEP:FAILURE: none; rvalues report false.
// CEP:ASSUMES: none.
// CEP:COST: O(1).
// CEP:EVIDENCE: place-operand tests.
auto is_place_expression(const ast::Expr& expr) noexcept -> bool {
    switch (expr.kind) {
    case ast::NodeKind::expr_ident:
    case ast::NodeKind::expr_path:
    case ast::NodeKind::expr_field:
    case ast::NodeKind::expr_index:
        return true;
    case ast::NodeKind::expr_unary:
        return expr.unary_op == static_cast<std::uint8_t>(ast::UnaryOp::deref);
    default:
        return false;
    }
}

namespace {

// Expr::flags bits of the secondary unsafe-authority encoding (names.hpp authorities).
constexpr std::uint32_t k_expr_flag_authority_memory = 0x1U;
constexpr std::uint32_t k_expr_flag_authority_hardware = 0x2U;
constexpr std::uint32_t k_expr_flag_authority_privileged = 0x4U;

// CEP:WHAT: Types one binary operation: same-type numeric operands, boolean logic, and comparisons.
// CEP:WHY: No implicit numeric conversion exists; mixed signedness is rejected at the operator.
// CEP:STATUS: complete
// CEP:FAILURE: emits type_mismatch for operand-shape violations.
// CEP:ASSUMES: both operands were checked already.
// CEP:COST: O(1).
// CEP:EVIDENCE: binary operator tests.
auto check_binary_operands(TypeCheckState& state, const ast::Expr& expr, Type* left, Type* right) noexcept -> Type* {
    const auto op = static_cast<ast::BinaryOp>(expr.binary_op);
    if (left == nullptr || right == nullptr || left->kind == TypeKind::error || right->kind == TypeKind::error) {
        return state.error_type;
    }
    if (op == ast::BinaryOp::and_and || op == ast::BinaryOp::or_or) {
        if (left->kind == TypeKind::bool_ && right->kind == TypeKind::bool_) {
            return left;
        }
        return mismatch_diag(state, expr.range);
    }
    const bool ordering = op >= ast::BinaryOp::lt && op <= ast::BinaryOp::not_equal;
    if (ordering) {
        if (!type_equivalent(left, right)) {
            return mismatch_diag(state, expr.range);
        }
        const bool kind_ok = is_integer(left->kind) || is_floating(left->kind) || left->kind == TypeKind::char_
            || left->kind == TypeKind::bool_ || left->kind == TypeKind::raw_ptr;
        return kind_ok ? primitive_scalar(state, TypeKind::bool_) : mismatch_diag(state, expr.range);
    }
    if (!type_equivalent(left, right)) {
        return mismatch_diag(state, expr.range);
    }
    const bool shift = op == ast::BinaryOp::shl || op == ast::BinaryOp::shr;
    const bool bitwise = shift || op == ast::BinaryOp::bit_and || op == ast::BinaryOp::bit_or
        || op == ast::BinaryOp::bit_xor;
    if (bitwise) {
        return is_integer(left->kind) ? left : mismatch_diag(state, expr.range);
    }
    if (is_integer(left->kind) || is_floating(left->kind)) {
        return left;
    }
    return mismatch_diag(state, expr.range);
}

// CEP:WHAT: Types one unary operation with dereference, addr-of, move, negation, and complement rules.
// CEP:WHY: Deref requires a reference (raw pointers need unsafe); move and addr-of require places.
// CEP:STATUS: complete
// CEP:FAILURE: emits type_mismatch for operand violations and unsafe diagnostics for raw deref.
// CEP:ASSUMES: the operand was checked already.
// CEP:COST: O(1).
// CEP:EVIDENCE: unary operator tests.
auto check_unary(TypeCheckState& state, const ast::Expr& expr) noexcept -> Type* {
    const ast::Expr* operand = expr.lhs;
    if (operand == nullptr) {
        return state.error_type;
    }
    Type* inner = check_expression(state, *operand, nullptr);
    const auto op = static_cast<ast::UnaryOp>(expr.unary_op);
    if (inner == nullptr || inner->kind == TypeKind::error) {
        return state.error_type;
    }
    switch (op) {
    case ast::UnaryOp::deref:
        if (inner->kind == TypeKind::ref_shared || inner->kind == TypeKind::ref_mut) {
            return inner->element != nullptr ? inner->element : state.error_type;
        }
        if (inner->kind == TypeKind::raw_ptr) {
            check_unsafe_operation(state, 0U, expr.range);
            return inner->element != nullptr ? inner->element : state.error_type;
        }
        return mismatch_diag(state, expr.range);
    case ast::UnaryOp::addr_of: {
        if (!is_place_expression(*operand)) {
            return mismatch_diag(state, expr.range);
        }
        Type raw{};
        raw.kind = TypeKind::raw_ptr;
        raw.element = inner;
        return canonical_single(state, raw);
    }
    case ast::UnaryOp::move_:
        return is_place_expression(*operand) ? inner : mismatch_diag(state, expr.range);
    case ast::UnaryOp::neg:
        return is_integer(inner->kind) || is_floating(inner->kind) ? inner : mismatch_diag(state, expr.range);
    case ast::UnaryOp::not_:
        if (inner->kind == TypeKind::bool_) {
            return inner;
        }
        return is_integer(inner->kind) ? inner : mismatch_diag(state, expr.range);
    default:
        return state.error_type;
    }
}

// CEP:WHAT: Types an `as` cast or explicit conversion expression under the TTH-015 numeric rules.
// CEP:WHY: Casts are legal only between integers, between floats and integers, and on pointers inside unsafe.
// CEP:STATUS: complete
// CEP:FAILURE: emits type_mismatch for forbidden targets and unsafe_outside_block for pointer casts outside unsafe.
// CEP:ASSUMES: the operand was checked already.
// CEP:COST: O(1).
// CEP:EVIDENCE: cast tests.
auto check_cast(TypeCheckState& state, const ast::Expr& expr) noexcept -> Type* {
    const ast::Expr* operand = expr.lhs;
    if (operand == nullptr || expr.as_type == nullptr) {
        return state.error_type;
    }
    Type* inner = check_expression(state, *operand, nullptr);
    Type* target = canonical_type(state, *expr.as_type);
    if (inner == nullptr || inner->kind == TypeKind::error || target->kind == TypeKind::error) {
        return state.error_type;
    }
    const bool inner_numeric = is_integer(inner->kind) || is_floating(inner->kind);
    const bool target_numeric = is_integer(target->kind) || is_floating(target->kind);
    if (inner_numeric && target_numeric) {
        return target;
    }
    const bool pointer_cast = (inner->kind == TypeKind::raw_ptr || is_integer(inner->kind))
        && (target->kind == TypeKind::raw_ptr || is_integer(target->kind))
        && (inner->kind == TypeKind::raw_ptr || target->kind == TypeKind::raw_ptr);
    if (pointer_cast) {
        check_unsafe_operation(state, 0U, expr.range);
        return target;
    }
    return mismatch_diag(state, expr.range);
}

// CEP:WHAT: Types an assignment or compound-assignment statement expression.
// CEP:WHY: Targets must be places and compound operators follow the binary same-type rules.
// CEP:STATUS: complete
// CEP:FAILURE: emits type_mismatch for non-place targets and operand violations.
// CEP:ASSUMES: none.
// CEP:COST: O(subexpressions).
// CEP:EVIDENCE: assignment tests.
auto check_assign(TypeCheckState& state, const ast::Expr& expr) noexcept -> Type* {
    const ast::Expr* target = expr.lhs;
    const ast::Expr* value = expr.rhs;
    if (target == nullptr || value == nullptr) {
        return state.error_type;
    }
    Type* target_type = check_expression(state, *target, nullptr);
    Type* value_type = check_expression(state, *value, target_type);
    if (target_type == nullptr || target_type->kind == TypeKind::error) {
        return state.error_type;
    }
    if (!is_place_expression(*target)) {
        return mismatch_diag(state, expr.range);
    }
    // Mutation consent (TTH-004): a write through a local binding requires the
    // binding to be declared mut; dereference writes are checked against the
    // exclusive loan by the borrow checker, not here.
    if (target->kind != ast::NodeKind::expr_unary) {
        const ast::Expr* root = target;
        while (root->kind == ast::NodeKind::expr_field && root->lhs != nullptr) {
            root = root->lhs;
        }
        if (root->kind == ast::NodeKind::expr_ident
            || root->kind == ast::NodeKind::expr_path) {
            const LocalBinding* binding = lookup_binding(state, root->name_id);
            if (binding != nullptr && !binding->is_mut) {
                emit_diag(state, core::DiagId::assign_immutable, expr.range);
                return state.error_type;
            }
        }
    }
    const auto op = static_cast<ast::AssignOp>(expr.assign_op);
    if (op != ast::AssignOp::plain) {
        ast::Expr binary_view{};
        binary_view.kind = ast::NodeKind::expr_binary;
        binary_view.range = expr.range;
        binary_view.binary_op = static_cast<std::uint8_t>(
            op == ast::AssignOp::add ? ast::BinaryOp::add
            : op == ast::AssignOp::sub ? ast::BinaryOp::sub
            : op == ast::AssignOp::mul ? ast::BinaryOp::mul
            : op == ast::AssignOp::div ? ast::BinaryOp::div
            : op == ast::AssignOp::rem ? ast::BinaryOp::rem
            : op == ast::AssignOp::bit_and ? ast::BinaryOp::bit_and
            : op == ast::AssignOp::bit_or ? ast::BinaryOp::bit_or
            : op == ast::AssignOp::bit_xor ? ast::BinaryOp::bit_xor
            : op == ast::AssignOp::shl ? ast::BinaryOp::shl : ast::BinaryOp::shr);
        binary_view.lhs = const_cast<ast::Expr*>(target);
        binary_view.rhs = const_cast<ast::Expr*>(value);
        Type* left = target_type;
        Type* right = const_cast<Type*>(value_type);
        if (check_binary_operands(state, binary_view, left, right) == state.error_type
            && left->kind != TypeKind::error && right->kind != TypeKind::error) {
            return state.error_type;
        }
    } else {
        check_assignable(state, target_type, value_type, value->range);
    }
    return state.unit_type;
}

// CEP:WHAT: Types an if expression: boolean condition, typed branches, unit without else.
// CEP:WHY: Branch values feed the enclosing context, so both branches must agree.
// CEP:STATUS: complete
// CEP:FAILURE: emits type_mismatch for non-bool conditions or divergent branch types.
// CEP:ASSUMES: parser filled lhs=condition, body=then block, rhs=else expression.
// CEP:COST: O(branches).
// CEP:EVIDENCE: control-flow tests.
auto check_if(TypeCheckState& state, const ast::Expr& expr, const Type* expected) noexcept -> Type* {
    const ast::Expr* condition = expr.lhs;
    if (condition == nullptr || expr.body == nullptr) {
        return state.error_type;
    }
    Type* condition_type = check_expression(state, *condition, primitive_scalar(state, TypeKind::bool_));
    if (condition_type == nullptr || condition_type->kind != TypeKind::bool_) {
        emit_diag(state, core::DiagId::type_mismatch, condition->range);
    }
    push_scope(state);
    Type* then_type = check_block(state, *static_cast<const ast::Block*>(expr.body), expected);
    pop_scope(state);
    if (expr.rhs == nullptr) {
        return state.unit_type;
    }
    if (expr.rhs->kind == ast::NodeKind::expr_block) {
        push_scope(state);
        Type* else_type = expr.rhs->body != nullptr
            ? check_block(state, *static_cast<const ast::Block*>(expr.rhs->body), expected) : state.unit_type;
        pop_scope(state);
        if (!type_equivalent(then_type, else_type)) {
            emit_diag(state, core::DiagId::type_mismatch, expr.rhs->range);
        }
        return then_type;
    }
    Type* else_type = check_expression(state, *expr.rhs, expected);
    if (!type_equivalent(then_type, else_type)) {
        emit_diag(state, core::DiagId::type_mismatch, expr.rhs->range);
    }
    return then_type;
}

// CEP:WHAT: Types while loops, infinite loops, for loops, break, and continue.
// CEP:WHY: Loop conditions must be bool and for patterns bind the element type of the iterable.
// CEP:STATUS: complete
// CEP:FAILURE: emits type_mismatch for bad conditions, non-iterables, and stray break/continue.
// CEP:ASSUMES: parser filled lhs/body; for loops carry bind_pattern.
// CEP:COST: O(body).
// CEP:EVIDENCE: loop tests.
// CEP:ID: SEMA-303
auto check_loop_forms(TypeCheckState& state, const ast::Expr& expr, const Type* expected) noexcept -> Type* {
    static_cast<void>(expected);
    switch (expr.kind) {
    case ast::NodeKind::expr_while: {
        const ast::Expr* condition = expr.lhs;
        if (condition != nullptr) {
            Type* condition_type = check_expression(state, *condition, primitive_scalar(state, TypeKind::bool_));
            if (condition_type == nullptr || condition_type->kind != TypeKind::bool_) {
                emit_diag(state, core::DiagId::type_mismatch, condition->range);
            }
        }
        push_scope(state);
        state.loop_depth += 1U;
        if (expr.body != nullptr) {
            static_cast<void>(check_block(state, *static_cast<const ast::Block*>(expr.body), nullptr));
        }
        state.loop_depth -= 1U;
        pop_scope(state);
        return state.unit_type;
    }
    case ast::NodeKind::expr_loop:
        push_scope(state);
        state.loop_depth += 1U;
        if (expr.body != nullptr) {
            static_cast<void>(check_block(state, *static_cast<const ast::Block*>(expr.body), nullptr));
        }
        state.loop_depth -= 1U;
        pop_scope(state);
        return state.unit_type;
    case ast::NodeKind::expr_for: {
        const ast::Expr* iterable = expr.lhs;
        Type* element = nullptr;
        if (iterable != nullptr) {
            Type* sequence = check_expression(state, *iterable, nullptr);
            if (sequence != nullptr && (sequence->kind == TypeKind::array || sequence->kind == TypeKind::slice)) {
                element = sequence->element;
            } else if (sequence != nullptr && is_integer(sequence->kind)) {
                element = sequence;
            } else {
                emit_diag(state, core::DiagId::type_mismatch, iterable->range);
            }
        }
        push_scope(state);
        state.loop_depth += 1U;
        if (expr.bind_pattern != nullptr && element != nullptr) {
            check_pattern_shape(state, *expr.bind_pattern, element);
        }
        if (expr.body != nullptr) {
            static_cast<void>(check_block(state, *static_cast<const ast::Block*>(expr.body), nullptr));
        }
        state.loop_depth -= 1U;
        pop_scope(state);
        return state.unit_type;
    }
    case ast::NodeKind::expr_break:
    case ast::NodeKind::expr_continue:
        if (state.loop_depth == 0U) {
            emit_diag(state, core::DiagId::type_mismatch, expr.range);
        }
        {
            // Break values ride lhs with rhs as fallback, matching the parser's
            // break form and the borrow/TIR lowering convention.
            const ast::Expr* payload = expr.lhs != nullptr ? expr.lhs : expr.rhs;
            if (payload != nullptr) {
                static_cast<void>(check_expression(state, *payload, nullptr));
            }
        }
        return canonical_single(state, Type{TypeKind::never});
    default:
        return state.error_type;
    }
}

// CEP:WHAT: Types a range expression used by for loops and range patterns.
// CEP:WHY: Both endpoints must share one integer type; the range carries that type.
// CEP:STATUS: complete
// CEP:FAILURE: emits type_mismatch for endpoint mismatches.
// CEP:ASSUMES: parser filled lhs and rhs endpoints.
// CEP:COST: O(1).
// CEP:EVIDENCE: range tests.
auto check_range(TypeCheckState& state, const ast::Expr& expr) noexcept -> Type* {
    Type* lower = expr.lhs != nullptr ? check_expression(state, *expr.lhs, nullptr) : nullptr;
    Type* upper = expr.rhs != nullptr ? check_expression(state, *expr.rhs, lower) : lower;
    if (lower == nullptr || upper == nullptr || !is_integer(lower->kind) || !type_equivalent(lower, upper)) {
        return mismatch_diag(state, expr.range);
    }
    return lower;
}

// CEP:WHAT: Types struct literals: every declared field exactly once, by name or tuple position.
// CEP:WHY: No shorthand and no defaulting; missing, unknown, or repeated fields are hard errors.
// CEP:STATUS: complete
// CEP:FAILURE: emits type_mismatch and name_undefined for field errors.
// CEP:ASSUMES: field arguments arrive as plain value expressions (tuple structs) or assign-shaped name/value pairs.
// CEP:COST: O(fields x supplied fields).
// CEP:EVIDENCE: struct literal tests.
// CEP:ID: SEMA-304
auto check_struct_literal(TypeCheckState& state, const ast::Expr& expr) noexcept -> Type* {
    Type* nominal = type_by_name(state, expr.name_id);
    if (nominal == nullptr || nominal->kind != TypeKind::struct_) {
        emit_diag(state, core::DiagId::name_undefined, expr.range);
        return state.error_type;
    }
    const StructInfo* info = struct_by_name(state, nominal->name_id);
    if (info == nullptr) {
        return state.error_type;
    }
    if (info->generic_count != 0U) {
        emit_diag(state, core::DiagId::type_generic_argument_required, expr.range);
        return state.error_type;
    }
    std::vector<bool> covered(info->field_name_ids.size(), false);
    std::uint32_t position = 0U;
    for (std::uint32_t index = 0U; index < expr.arg_count; index += 1U) {
        const ast::Expr* field = expr.args != nullptr ? expr.args[index] : nullptr;
        if (field == nullptr) {
            continue;
        }
        std::uint32_t field_index = static_cast<std::uint32_t>(info->field_name_ids.size());
        const ast::Expr* value = field;
        if (field->kind == ast::NodeKind::expr_assign && field->lhs != nullptr) {
            for (std::size_t probe = 0U; probe < info->field_name_ids.size(); probe += 1U) {
                if (info->field_name_ids[probe] == field->lhs->name_id) {
                    field_index = static_cast<std::uint32_t>(probe);
                }
            }
            value = field->rhs;
        } else if (position < info->field_name_ids.size()) {
            field_index = position;
        }
        position += 1U;
        if (field_index >= info->field_name_ids.size()) {
            emit_diag(state, core::DiagId::name_undefined, field->range);
            continue;
        }
        if (covered[field_index]) {
            emit_diag(state, core::DiagId::type_mismatch, field->range);
        }
        covered[field_index] = true;
        Type* expected = info->field_types[field_index];
        if (value != nullptr) {
            const Type* actual = check_expression(state, *value, expected);
            check_assignable(state, expected, actual, value->range);
        }
    }
    for (const bool flag : covered) {
        if (!flag) {
            emit_diag(state, core::DiagId::type_mismatch, expr.range);
            break;
        }
    }
    return nominal;
}

// CEP:WHAT: Types array and tuple expressions with homogeneous array elements.
// CEP:WHY: Array elements must agree on one type; tuples take each element's own type.
// CEP:STATUS: complete
// CEP:FAILURE: emits type_mismatch for mixed array elements.
// CEP:ASSUMES: none.
// CEP:COST: O(elements) plus one pool scan.
// CEP:EVIDENCE: aggregate tests.
auto check_aggregate(TypeCheckState& state, const ast::Expr& expr) noexcept -> Type* {
    Type* elements[core::k_max_generic_depth]{};
    const std::uint32_t count = expr.arg_count > core::k_max_generic_depth
        ? core::k_max_generic_depth : expr.arg_count;
    for (std::uint32_t index = 0U; index < count; index += 1U) {
        const ast::Expr* element = expr.args != nullptr ? expr.args[index] : nullptr;
        elements[index] = element != nullptr ? check_expression(state, *element, nullptr) : state.error_type;
    }
    if (expr.kind == ast::NodeKind::expr_tuple) {
        Type tuple{};
        tuple.kind = TypeKind::tuple;
        return canonical_composite(state, tuple, elements, count);
    }
    for (std::uint32_t index = 1U; index < count; index += 1U) {
        if (!type_equivalent(elements[0], elements[index])) {
            emit_diag(state, core::DiagId::type_mismatch, expr.range);
            break;
        }
    }
    Type array{};
    array.kind = TypeKind::array;
    array.element = count != 0U ? elements[0] : state.error_type;
    array.array_length = expr.arg_count;
    return canonical_single(state, array);
}

// CEP:WHAT: Types closure expressions with explicit capture modes and one optionally annotated parameter.
// CEP:WHY: Captures are declared explicitly; copy captures require copyable types and parameters need annotations.
// CEP:STATUS: complete
// CEP:FAILURE: emits name_undefined for unknown captures, type_mismatch for non-copyable copy captures, and type_no_inference for unannotated parameters.
// CEP:ASSUMES: body is a Block; bind_pattern and as_type carry the single parameter when present.
// CEP:COST: O(captures + body).
// CEP:EVIDENCE: closure tests.
// CEP:ID: SEMA-305
auto check_closure(TypeCheckState& state, const ast::Expr& expr) noexcept -> Type* {
    for (std::uint32_t index = 0U; index < expr.capture_count; index += 1U) {
        const std::uint32_t capture = expr.capture_names != nullptr ? expr.capture_names[index] : 0U;
        const LocalBinding* binding = lookup_binding(state, capture);
        if (binding == nullptr) {
            emit_diag(state, core::DiagId::name_undefined, expr.range);
            continue;
        }
        const ast::CaptureMode mode = expr.capture_modes != nullptr ? expr.capture_modes[index] : ast::CaptureMode::copy;
        if (mode == ast::CaptureMode::copy && !is_copy_type(state, binding->type)) {
            emit_diag(state, core::DiagId::type_mismatch, expr.range);
        }
    }
    push_scope(state);
    Type* parameter = nullptr;
    if (expr.bind_pattern != nullptr) {
        if (expr.as_type != nullptr) {
            parameter = canonical_type(state, *expr.as_type);
        } else {
            emit_diag(state, core::DiagId::type_no_inference, expr.range);
            parameter = state.error_type;
        }
        check_pattern_shape(state, *expr.bind_pattern, parameter);
    }
    Type* result = state.unit_type;
    if (expr.body != nullptr) {
        result = check_block(state, *static_cast<const ast::Block*>(expr.body), nullptr);
    } else if (expr.rhs != nullptr) {
        // Expression-bodied closures ride rhs, matching the parser's closure form.
        result = check_expression(state, *expr.rhs, nullptr);
    }
    pop_scope(state);
    Type fn{};
    fn.kind = TypeKind::fn_ptr;
    fn.element = result;
    Type* parts[1] = {parameter != nullptr ? parameter : state.error_type};
    return canonical_composite(state, fn, parts, expr.bind_pattern != nullptr ? 1U : 0U);
}

// CEP:WHAT: Types one literal through the base|suffix encoding of Expr::literal_kind.
// CEP:WHY: Every numeric literal carries an explicit suffix id that names its primitive type; booleans, chars, unit, and null have fixed forms.
// CEP:STATUS: complete
// CEP:FAILURE: emits type_mismatch for unknown literal bases; unsuffixed numerics and string storage (TTH-005) yield the error type without a second diagnostic.
// CEP:ASSUMES: the lexer already range-checked and suffix-checked the token; expected is ignored because no literal takes context typing.
// CEP:COST: O(1) plus one pool scan for the primitive.
// CEP:EVIDENCE: literal typing tests.
auto literal_type(TypeCheckState& state, const ast::Expr& expr, const Type* expected) noexcept -> Type* {
    static_cast<void>(expected);
    switch (builtin::literal_base(expr.literal_kind)) {
    case builtin::kLiteralBaseInteger:
    case builtin::kLiteralBaseFloat: {
        const TypeKind kind = builtin::primitive_kind_for(builtin::literal_suffix(expr.literal_kind));
        if (kind == TypeKind::error) {
            return state.error_type;
        }
        return primitive_scalar(state, kind);
    }
    case builtin::kLiteralBaseChar:
        return primitive_scalar(state, TypeKind::char_);
    case builtin::kLiteralBaseTrue:
    case builtin::kLiteralBaseFalse:
        return primitive_scalar(state, TypeKind::bool_);
    case builtin::kLiteralBaseNull: {
        Type null_pointer{};
        null_pointer.kind = TypeKind::raw_ptr;
        return canonical_single(state, null_pointer);
    }
    case builtin::kLiteralBaseUnit:
        return state.unit_type;
    default:
        return mismatch_diag(state, expr.range);
    }
}

}

// CEP:WHAT: Types one expression by dispatching on its node kind.
// CEP:WHY: The dispatcher is the single entry every statement, block, and arm funnels through.
// CEP:STATUS: complete
// CEP:FAILURE: emits the diagnostics of the dispatched form; unknown kinds yield the error type.
// CEP:ASSUMES: expected may be null; no type is ever synthesized from context beyond declared annotations.
// CEP:COST: O(expression size).
// CEP:EVIDENCE: expression tests across the suite.
// CEP:ID: SEMA-308
auto check_expression(TypeCheckState& state, const ast::Expr& expr, const Type* expected) noexcept -> Type* {
    switch (expr.kind) {
    case ast::NodeKind::expr_literal:
        return literal_type(state, expr, expected);
    case ast::NodeKind::expr_ident:
    case ast::NodeKind::expr_path:
        return resolve_value_name(state, expr.name_id, expr.range);
    case ast::NodeKind::expr_call:
        return check_call_expression(state, expr, expected);
    case ast::NodeKind::expr_method_call:
        return check_method_call_expression(state, expr, expected);
    case ast::NodeKind::expr_field:
        return check_field_expression(state, expr);
    case ast::NodeKind::expr_index:
        return check_index_expression(state, expr);
    case ast::NodeKind::expr_unary:
        return check_unary(state, expr);
    case ast::NodeKind::expr_binary: {
        Type* left = expr.lhs != nullptr ? check_expression(state, *expr.lhs, nullptr) : nullptr;
        Type* right = expr.rhs != nullptr ? check_expression(state, *expr.rhs, left) : nullptr;
        return check_binary_operands(state, expr, left, right);
    }
    case ast::NodeKind::expr_assign:
        return check_assign(state, expr);
    case ast::NodeKind::expr_cast:
        return check_cast(state, expr);
    case ast::NodeKind::expr_conversion:
        return check_cast(state, expr);
    case ast::NodeKind::expr_if:
        return check_if(state, expr, expected);
    case ast::NodeKind::expr_while:
    case ast::NodeKind::expr_loop:
    case ast::NodeKind::expr_for:
    case ast::NodeKind::expr_break:
    case ast::NodeKind::expr_continue:
        return check_loop_forms(state, expr, expected);
    case ast::NodeKind::expr_match:
        return check_match_expression(state, expr, expected);
    case ast::NodeKind::expr_return: {
        // Return values ride lhs with rhs as fallback, matching the parser's
        // return form and the borrow/TIR lowering convention.
        const ast::Expr* payload = expr.lhs != nullptr ? expr.lhs : expr.rhs;
        Type* value = payload != nullptr ? check_expression(state, *payload, nullptr) : nullptr;
        if (payload != nullptr && state.current_function != nullptr) {
            check_assignable(state, state.current_function->return_type, value, expr.range);
        }
        return canonical_single(state, Type{TypeKind::never});
    }
    case ast::NodeKind::expr_question: {
        Type* operand = expr.lhs != nullptr ? check_expression(state, *expr.lhs, nullptr) : nullptr;
        Type* unwrapped = nullptr;
        if (operand == nullptr || !is_result_like(state, operand, &unwrapped) || unwrapped == nullptr) {
            return mismatch_diag(state, expr.range);
        }
        return unwrapped;
    }
    case ast::NodeKind::expr_unsafe: {
        // Authority arrives in Expr::literal_kind per names.hpp; the parser may also
        // record it in Expr::flags, so both encodings feed the same mask.
        std::uint32_t authority = builtin::authority_mask_for(expr.literal_kind);
        if ((expr.flags & k_expr_flag_authority_memory) != 0U) {
            authority |= builtin::kEffectAuthorityMemoryBit;
        }
        if ((expr.flags & k_expr_flag_authority_hardware) != 0U) {
            authority |= builtin::kEffectAuthorityHardwareBit;
        }
        if ((expr.flags & k_expr_flag_authority_privileged) != 0U) {
            authority |= builtin::kEffectAuthorityPrivilegedBit;
        }
        const std::uint32_t previous = state.unsafe_context;
        state.unsafe_context |= builtin::kEffectBareUnsafeBit | authority;
        push_scope(state);
        Type* result = expr.body != nullptr
            ? check_block(state, *static_cast<const ast::Block*>(expr.body), expected) : state.unit_type;
        pop_scope(state);
        state.unsafe_context = previous;
        return result;
    }
    case ast::NodeKind::expr_block:
        push_scope(state);
        if (expr.body == nullptr) {
            pop_scope(state);
            return state.unit_type;
        }
        {
            Type* result = check_block(state, *static_cast<const ast::Block*>(expr.body), expected);
            pop_scope(state);
            return result;
        }
    case ast::NodeKind::expr_const_block:
        return expr.body != nullptr
            ? check_block(state, *static_cast<const ast::Block*>(expr.body), expected) : state.unit_type;
    case ast::NodeKind::expr_closure:
        return check_closure(state, expr);
    case ast::NodeKind::expr_copy: {
        const ast::Expr* operand = expr.lhs != nullptr ? expr.lhs : expr.callee;
        if (operand == nullptr) {
            return state.error_type;
        }
        Type* inner = check_expression(state, *operand, nullptr);
        if (!is_copy_type(state, inner)) {
            return mismatch_diag(state, expr.range);
        }
        return inner;
    }
    case ast::NodeKind::expr_drop: {
        const ast::Expr* operand = expr.lhs != nullptr ? expr.lhs : expr.callee;
        if (operand != nullptr) {
            static_cast<void>(check_expression(state, *operand, nullptr));
        }
        return state.unit_type;
    }
    case ast::NodeKind::expr_struct:
        return check_struct_literal(state, expr);
    case ast::NodeKind::expr_tuple:
    case ast::NodeKind::expr_array:
        return check_aggregate(state, expr);
    case ast::NodeKind::expr_range:
        return check_range(state, expr);
    case ast::NodeKind::expr_undeclared:
    case ast::NodeKind::expr_error:
        return state.error_type;
    default:
        return state.error_type;
    }
}

}

// CEP:ID: SEMA-314
