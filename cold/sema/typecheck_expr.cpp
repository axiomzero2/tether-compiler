// CEP:FILE: cold/sema/typecheck_expr.cpp
// CEP:WHAT: Statement, expression, pattern, intrinsic, method-call, and effect checking with match exhaustiveness (TTH-003, TTH-007, TTH-015, TTH-016).
// CEP:WHY: Every expression is typed explicitly from declarations; effects narrow monotonically and no type is ever invented.
// CEP:CLASS: CEP-1
// CEP:STATUS: complete
// CEP:FAILURE: emits type_*/name_*/effect_*/match_*/unsafe_* diagnostics through the state sink; unknown constructs yield the error type.
// CEP:ASSUMES: declaration registration (phase one) completed before any body is checked; state.current_function tracks the enclosing signature.
// CEP:COST: O(AST nodes) per pass; name and method resolution are linear scans bounded by module size.
// CEP:EVIDENCE: unit tests tests/unit/sema/typecheck_test.cpp.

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

// CEP:WHAT: Finds a registered function or method by name.
// CEP:WHY: Calls and method calls share one deterministic function table.
// CEP:STATUS: complete
// CEP:FAILURE: none; returns null for unknown names.
// CEP:ASSUMES: registration populated state.functions.
// CEP:COST: O(functions).
// CEP:EVIDENCE: call tests.
auto resolve_function(TypeCheckState& state, std::uint32_t name_id) noexcept -> const FunctionInfo* {
    for (const FunctionInfo& info : state.functions) {
        if (info.name_id == name_id) {
            return &info;
        }
    }
    return nullptr;
}

// CEP:WHAT: Finds a registered global constant or static by name.
// CEP:WHY: Globals resolve before functions for value positions.
// CEP:STATUS: complete
// CEP:FAILURE: none; returns null for unknown names.
// CEP:ASSUMES: registration populated state.globals.
// CEP:COST: O(globals).
// CEP:EVIDENCE: global tests.
auto resolve_global(TypeCheckState& state, std::uint32_t name_id) noexcept -> const ValueInfo* {
    for (const ValueInfo& info : state.globals) {
        if (info.name_id == name_id) {
            return &info;
        }
    }
    return nullptr;
}

// CEP:WHAT: Resolves a value name through locals, then globals, then functions, checking visibility.
// CEP:WHY: One deterministic resolution order prevents ambiguous shadowing and enforces module privacy.
// CEP:STATUS: complete
// CEP:FAILURE: emits name_visibility for private breaches and name_undefined when unresolved.
// CEP:ASSUMES: declaration registration completed.
// CEP:COST: O(scopes + globals + functions).
// CEP:EVIDENCE: resolution tests.
auto resolve_value_name(TypeCheckState& state, std::uint32_t name_id, const core::SourceRange& range) noexcept -> Type* {
    if (const LocalBinding* binding = lookup_binding(state, name_id)) {
        return binding->type;
    }
    for (const ValueInfo& global : state.globals) {
        if (global.name_id == name_id) {
            check_visible(state, global.visibility, global.module_depth, range);
            return global.type;
        }
    }
    if (const FunctionInfo* function = resolve_function(state, name_id)) {
        check_visible(state, function->visibility, function->module_depth, range);
        // A function used in value position carries its declared signature as a fn type;
        // the effects mask rides const_value exactly like spelled fn types.
        Type* parts[core::k_max_generic_depth]{};
        std::uint32_t count = 0U;
        if (function->decl != nullptr) {
            for (std::uint32_t index = 0U; index < function->decl->param_count && count < core::k_max_generic_depth; index += 1U) {
                const ast::Param* param = function->decl->params[index];
                if (param == nullptr || param->is_self) {
                    continue;
                }
                parts[count] = param->type != nullptr ? canonical_type(state, *param->type) : state.error_type;
                count += 1U;
            }
        }
        Type signature{};
        signature.kind = TypeKind::fn_ptr;
        signature.const_value = function->effects_mask & builtin::kKnownEffectMask;
        signature.element = function->return_type;
        return canonical_composite(state, signature, parts, count);
    }
    emit_diag(state, core::DiagId::name_undefined, range);
    return state.error_type;
}

// CEP:WHAT: Reports whether the current context may perform the required effect.
// CEP:WHY: Effects narrow monotonically; a call whose mask exceeds the caller's declared mask plus local unsafe grants is rejected.
// CEP:STATUS: complete
// CEP:FAILURE: emits effect_missing when a required bit is unavailable.
// CEP:ASSUMES: state.current_function and state.unsafe_context describe the enclosing context.
// CEP:COST: O(1).
// CEP:EVIDENCE: effect propagation tests.
auto check_call_effects(TypeCheckState& state, std::uint32_t required_mask, const core::SourceRange& range) noexcept -> void {
    required_mask &= builtin::kKnownEffectMask;
    std::uint32_t available = state.unsafe_context;
    if (state.current_function != nullptr) {
        available |= state.current_function->effects_mask | state.current_function->authorities_mask;
    }
    if ((required_mask & ~available) != 0U) {
        emit_diag(state, core::DiagId::effect_missing, range);
    }
}

// CEP:WHAT: Requires the panic effect for panic and abort calls.
// CEP:WHY: Aborting control flow is observable and must be declared (TTH-009 abort policy).
// CEP:STATUS: complete
// CEP:FAILURE: delegates to check_call_effects with the panic bit.
// CEP:ASSUMES: none.
// CEP:COST: O(1).
// CEP:EVIDENCE: panic effect tests.
auto require_panic_effect(TypeCheckState& state, const core::SourceRange& range) noexcept -> void {
    check_call_effects(state, effect_bit(Effect::panic), range);
}

// CEP:WHAT: Requires bare unsafe context and any demanded authority for a privileged operation.
// CEP:WHY: Raw-pointer dereference and hardware access are reachable only inside unsafe blocks or unsafe fns (TTH-010).
// CEP:STATUS: complete
// CEP:FAILURE: emits unsafe_outside_block without bare unsafe and effect_authority for missing authorities.
// CEP:ASSUMES: state.unsafe_context carries kEffectBareUnsafeBit plus granted authority bits.
// CEP:COST: O(1).
// CEP:EVIDENCE: unsafe block tests.
auto check_unsafe_operation(TypeCheckState& state, std::uint32_t required_authority,
                            const core::SourceRange& range) noexcept -> void {
    if ((state.unsafe_context & builtin::kEffectBareUnsafeBit) == 0U) {
        emit_diag(state, core::DiagId::unsafe_outside_block, range);
        return;
    }
    if (((required_authority & builtin::kKnownEffectMask) & ~state.unsafe_context) != 0U) {
        emit_diag(state, core::DiagId::effect_authority, range);
    }
}

namespace {

// CEP:WHAT: Builds a reference type over an operand with a synthetic local lifetime.
// CEP:WHY: Intrinsic borrows carry no source spelling, so they use the local region id zero.
// CEP:STATUS: complete
// CEP:FAILURE: returns the error type on arena exhaustion.
// CEP:ASSUMES: the operand type is canonical.
// CEP:COST: one pool scan.
// CEP:EVIDENCE: borrow typing tests.
auto make_reference(TypeCheckState& state, Type* element, bool is_mut) noexcept -> Type* {
    Type ref{};
    ref.kind = is_mut ? TypeKind::ref_mut : TypeKind::ref_shared;
    ref.is_mut = is_mut;
    ref.element = element;
    return canonical_single(state, ref);
}

// CEP:WHAT: Builds the tuple type used by try_from results.
// CEP:WHY: 0.1 has no builtin Option nominal, so fallible conversions carry (T, bool) pairs.
// CEP:STATUS: complete
// CEP:FAILURE: returns the error type on arena exhaustion.
// CEP:ASSUMES: the element type is canonical.
// CEP:COST: one pool scan.
// CEP:EVIDENCE: try_from tests.
auto make_tagged_pair(TypeCheckState& state, Type* value) noexcept -> Type* {
    Type* parts[2] = {value, primitive_scalar(state, TypeKind::bool_)};
    Type tuple{};
    tuple.kind = TypeKind::tuple;
    return canonical_composite(state, tuple, parts, 2U);
}

// CEP:WHAT: Types the copy, borrow, pointer, and layout intrinsics by name id with fixed arity.
// CEP:WHY: Intrinsic contracts are closed in 0.1; each form has one deterministic signature.
// CEP:STATUS: complete
// CEP:FAILURE: emits type_mismatch for arity and operand-shape violations; unsafe forms call check_unsafe_operation.
// CEP:ASSUMES: the callee name id is one of the intrinsic vocabulary ids.
// CEP:COST: O(args) plus one pool scan for produced references.
// CEP:EVIDENCE: intrinsic typing tests.
// CEP:ID: SEMA-300
auto check_intrinsic_call(TypeCheckState& state, const ast::Expr& expr, std::uint32_t name) noexcept -> Type* {
    const std::uint32_t arity = expr.arg_count;
    const ast::Expr* first = arity != 0U && expr.args != nullptr ? expr.args[0] : nullptr;
    Type* operand = first != nullptr ? check_expression(state, *first, nullptr) : nullptr;
    const auto bad = [&]() { return mismatch_diag(state, expr.range); };
    switch (name) {
    case builtin::kFnDrop:
        return arity == 1U ? state.unit_type : bad();
    case builtin::kFnCopy:
        if (arity != 1U) {
            return bad();
        }
        if (!is_copy_type(state, operand)) {
            emit_diag(state, core::DiagId::type_mismatch, expr.range);
        }
        return operand;
    case builtin::kFnMove:
        return arity == 1U ? operand : bad();
    case builtin::kFnBorrow:
        return arity == 1U && is_place_expression(*first) ? make_reference(state, operand, false) : bad();
    case builtin::kFnBorrowMut:
        return arity == 1U && is_place_expression(*first) ? make_reference(state, operand, true) : bad();
    case builtin::kFnEndBorrow:
        if (arity != 1U || (operand->kind != TypeKind::ref_shared && operand->kind != TypeKind::ref_mut)) {
            return bad();
        }
        return state.unit_type;
    case builtin::kFnReborrow:
        return arity == 1U && operand->kind == TypeKind::ref_shared
            ? make_reference(state, operand->element, false) : bad();
    case builtin::kFnReborrowMut:
        return arity == 1U && operand->kind == TypeKind::ref_mut
            ? make_reference(state, operand->element, true) : bad();
    case builtin::kFnPanic:
    case builtin::kFnAbort:
        require_panic_effect(state, expr.range);
        return canonical_single(state, Type{TypeKind::never});
    case builtin::kFnSizeOf:
    case builtin::kFnAlignOf:
        return arity == 1U ? primitive_scalar(state, TypeKind::usize) : bad();
    case builtin::kFnExposeAddr: {
        if (arity != 1U || (operand->kind != TypeKind::ref_shared && operand->kind != TypeKind::ref_mut)) {
            return bad();
        }
        Type raw{};
        raw.kind = TypeKind::raw_ptr;
        raw.element = operand->element;
        return canonical_single(state, raw);
    }
    case builtin::kFnFromExposedAddr:
        if (arity != 1U || operand->kind != TypeKind::raw_ptr) {
            return bad();
        }
        check_unsafe_operation(state, 0U, expr.range);
        return operand;
    case builtin::kFnRawPtr:
    case builtin::kTypeRawPtr: {
        if (arity != 1U) {
            return bad();
        }
        Type raw{};
        raw.kind = TypeKind::raw_ptr;
        raw.element = operand;
        return canonical_single(state, raw);
    }
    case builtin::kFnAsSlice: {
        if (arity != 1U || (operand->kind != TypeKind::array && operand->kind != TypeKind::slice)) {
            return bad();
        }
        Type slice{};
        slice.kind = TypeKind::slice;
        slice.element = operand->element;
        return canonical_single(state, slice);
    }
    case builtin::kFnAsFnPtr:
        return arity == 1U && operand->kind == TypeKind::fn_ptr ? operand : bad();
    case builtin::kFnDynamicRef: {
        if (arity != 1U || operand->kind != TypeKind::ref_shared) {
            return bad();
        }
        return canonical_single(state, Type{TypeKind::trait_object});
    }
    default:
        return state.error_type;
    }
}

// CEP:WHAT: Checks call arguments against a parameter list in order and rejects arity mismatches.
// CEP:WHY: Direct calls, fn-pointer calls, and method calls share one argument-verification path.
// CEP:STATUS: complete
// CEP:FAILURE: emits type_mismatch on arity or per-argument mismatches.
// CEP:ASSUMES: parameter types are canonical.
// CEP:COST: O(args).
// CEP:EVIDENCE: call tests.
auto check_call_arguments(TypeCheckState& state, const ast::Expr& expr, Type* const* parameters,
                          std::uint32_t parameter_count) noexcept -> void {
    const std::uint32_t supplied = expr.arg_count;
    if (supplied != parameter_count) {
        emit_diag(state, core::DiagId::type_mismatch, expr.range);
    }
    for (std::uint32_t index = 0U; index < supplied; index += 1U) {
        const ast::Expr* argument = expr.args != nullptr ? expr.args[index] : nullptr;
        if (argument == nullptr) {
            continue;
        }
        const Type* expected = index < parameter_count ? parameters[index] : nullptr;
        const Type* actual = check_expression(state, *argument, expected);
        if (index < parameter_count) {
            check_assignable(state, expected, actual, argument->range);
        }
    }
}

// CEP:WHAT: Explicit generic-argument substitution for one call site.
// CEP:WHY: Parameter and return typing at a monomorphic call must reflect the call's explicit arguments; nothing is inferred.
// CEP:STATUS: complete
// CEP:FAILURE: none; unfilled slots yield the error type at substitution time.
// CEP:ASSUMES: names and arguments are aligned type-parameter lists (lifetime and const parameters excluded).
// CEP:COST: fixed-capacity arrays; no allocation.
// CEP:EVIDENCE: generic call tests.
struct GenericSubstitution {
    std::uint32_t names[core::k_max_generic_depth]{};
    Type* arguments[core::k_max_generic_depth]{};
    std::uint32_t count = 0U;
};

// CEP:WHAT: Replaces generic-parameter type nodes inside a canonical type with the call's explicit arguments.
// CEP:WHY: check_call_expression canonicalizes parameter types inside the callee's generic scope; substitution binds them monomorphically.
// CEP:STATUS: complete
// CEP:FAILURE: an unresolvable parameter slot yields the error type.
// CEP:ASSUMES: the input type was produced by canonical_type.
// CEP:COST: O(type size) recursion bounded by the generic depth limit.
// CEP:EVIDENCE: generic call tests.
auto substitute_generic(TypeCheckState& state, const Type* type, const GenericSubstitution& substitution) noexcept -> Type* {
    if (type == nullptr) {
        return state.error_type;
    }
    if (type->kind == TypeKind::generic_param || type->kind == TypeKind::const_param) {
        for (std::uint32_t index = 0U; index < substitution.count; index += 1U) {
            if (substitution.names[index] == type->name_id) {
                return substitution.arguments[index] != nullptr ? substitution.arguments[index] : state.error_type;
            }
        }
        return state.error_type;
    }
    if (type->arg_count == 0U && type->element == nullptr) {
        Type leaf{*type};
        return canonical_composite(state, leaf, nullptr, 0U);
    }
    Type copy{*type};
    copy.element = nullptr;
    copy.args = nullptr;
    copy.arg_count = 0U;
    if (type->element != nullptr) {
        copy.element = substitute_generic(state, type->element, substitution);
    }
    if (type->arg_count == 0U) {
        return canonical_single(state, copy);
    }
    Type* children[core::k_max_generic_depth]{};
    const std::uint32_t child_count = type->arg_count > core::k_max_generic_depth
        ? core::k_max_generic_depth : type->arg_count;
    for (std::uint32_t index = 0U; index < child_count; index += 1U) {
        children[index] = substitute_generic(state, type->args[index], substitution);
    }
    return canonical_composite(state, copy, children, child_count);
}

// CEP:WHAT: Verifies explicit generic arguments against the callee's generic parameter count and bounds, filling the substitution.
// CEP:WHY: No inference means every generic call names its arguments; unsatisfied bounds fail here (TTH-003-OQ-009).
// CEP:STATUS: complete
// CEP:FAILURE: emits type_generic_argument_required for missing args and type_mismatch for unsatisfied bounds.
// CEP:ASSUMES: the caller installed the callee's generic scope and restores it afterwards; expr.as_type carries the explicit list.
// CEP:COST: O(generic parameters x bounds x impls).
// CEP:EVIDENCE: generic call tests.
auto check_generic_arguments(TypeCheckState& state, const ast::Expr& expr, const ast::FnDecl& decl,
                             GenericSubstitution& substitution) noexcept -> void {
    Type* arguments[core::k_max_generic_depth]{};
    std::uint32_t supplied = 0U;
    if (expr.as_type != nullptr) {
        for (std::uint32_t index = 0U; index < expr.as_type->arg_count && supplied < core::k_max_generic_depth; index += 1U) {
            arguments[supplied] = expr.as_type->args[index] != nullptr
                ? canonical_type(state, *expr.as_type->args[index]) : state.error_type;
            supplied += 1U;
        }
        if (supplied == 0U && expr.as_type->kind != ast::NodeKind::type_generic) {
            arguments[0] = canonical_type(state, *expr.as_type);
            supplied = 1U;
        }
    }
    const std::uint32_t wanted = static_cast<std::uint32_t>(state.generic_params.size());
    if (supplied != wanted) {
        emit_diag(state, core::DiagId::type_generic_argument_required, expr.range);
        return;
    }
    if (supplied != 0U) {
        count_instantiation(state);
        if (!bounds_satisfied(state, decl, arguments, supplied)) {
            emit_diag(state, core::DiagId::type_mismatch, expr.range);
        }
    }
    std::uint32_t type_param_index = 0U;
    for (std::uint32_t index = 0U; index < decl.generic_count; index += 1U) {
        const ast::GenericParam* param = decl.generics[index];
        if (param == nullptr || param->is_const || builtin::is_lifetime_id(param->name_id)) {
            continue;
        }
        substitution.names[type_param_index] = param->name_id;
        substitution.arguments[type_param_index] = type_param_index < supplied
            ? arguments[type_param_index] : nullptr;
        type_param_index += 1U;
    }
    substitution.count = type_param_index;
}

}

// CEP:WHAT: Types a direct or indirect call, including explicit generic arguments and effect propagation.
// CEP:WHY: Calls are the only effect boundary in 0.1 and generic calls need explicit argument lists (no inference).
// CEP:STATUS: complete
// CEP:FAILURE: emits type_generic_argument_required, type_mismatch, effect_missing, and name_undefined.
// CEP:ASSUMES: registration populated the function table; intrinsics are recognized by vocabulary ids.
// CEP:COST: O(args + functions).
// CEP:EVIDENCE: call and effect tests.
// CEP:ID: SEMA-301
auto check_call_expression(TypeCheckState& state, const ast::Expr& expr, const Type* expected) noexcept -> Type* {
    static_cast<void>(expected);
    const ast::Expr* callee = expr.callee;
    if (callee == nullptr) {
        return state.error_type;
    }
    if (callee->kind == ast::NodeKind::expr_ident || callee->kind == ast::NodeKind::expr_path) {
        const std::uint32_t name = callee->name_id;
        if (name >= builtin::kFnDrop && name <= builtin::kFnDynamicRef) {
            return check_intrinsic_call(state, expr, name);
        }
        if (const FunctionInfo* function = resolve_function(state, name)) {
            check_visible(state, function->visibility, function->module_depth, expr.range);
            const ast::FnDecl* decl = function->decl;
            GenericSubstitution substitution{};
            Type* return_type = function->return_type;
            if (decl != nullptr && decl->generic_count != 0U) {
                const std::vector<GenericParamInfo> saved = state.generic_params;
                state.generic_params.clear();
                for (std::uint32_t index = 0U; index < decl->generic_count; index += 1U) {
                    const ast::GenericParam* param = decl->generics[index];
                    if (param != nullptr) {
                        state.generic_params.push_back(GenericParamInfo{param->name_id, param->is_const});
                    }
                }
                check_generic_arguments(state, expr, *decl, substitution);
                Type* parameters[core::k_max_generic_depth]{};
                std::uint32_t count = 0U;
                for (std::uint32_t index = 0U; index < decl->param_count && count < core::k_max_generic_depth; index += 1U) {
                    const ast::Param* param = decl->params[index];
                    if (param == nullptr || param->is_self) {
                        continue;
                    }
                    parameters[count] = param->type != nullptr ? canonical_type(state, *param->type) : state.error_type;
                    count += 1U;
                }
                for (std::uint32_t index = 0U; index < count; index += 1U) {
                    parameters[index] = substitute_generic(state, parameters[index], substitution);
                }
                if (return_type != nullptr) {
                    return_type = substitute_generic(state, return_type, substitution);
                }
                state.generic_params = saved;
                check_call_arguments(state, expr, parameters, count);
                check_call_effects(state, function->effects_mask | function->authorities_mask, expr.range);
                return return_type != nullptr ? return_type : state.unit_type;
            }
            Type* parameters[core::k_max_generic_depth]{};
            std::uint32_t count = 0U;
            if (decl != nullptr) {
                for (std::uint32_t index = 0U; index < decl->param_count && count < core::k_max_generic_depth; index += 1U) {
                    const ast::Param* param = decl->params[index];
                    if (param == nullptr || param->is_self) {
                        continue;
                    }
                    parameters[count] = param->type != nullptr ? canonical_type(state, *param->type) : state.error_type;
                    count += 1U;
                }
            }
            check_call_arguments(state, expr, parameters, count);
            check_call_effects(state, function->effects_mask | function->authorities_mask, expr.range);
            return function->return_type;
        }
    }
    const Type* callee_type = check_expression(state, *callee, nullptr);
    for (std::uint32_t index = 0U; index < expr.arg_count; index += 1U) {
        if (expr.args != nullptr && expr.args[index] != nullptr) {
            static_cast<void>(check_expression(state, *expr.args[index], nullptr));
        }
    }
    if (callee_type == nullptr || callee_type->kind == TypeKind::error) {
        return state.error_type;
    }
    if (callee_type->kind == TypeKind::fn_ptr) {
        check_call_arguments(state, expr, callee_type->args, callee_type->arg_count);
        check_call_effects(state, fn_type_effects(callee_type), expr.range);
        return callee_type->element != nullptr ? callee_type->element : state.unit_type;
    }
    return mismatch_diag(state, expr.range);
}

// CEP:WHAT: Types a method call: checked-arith, explicit conversion methods, impl methods, and trait-object methods.
// CEP:WHY: Receiver forms are explicit in impl signatures; arithmetic and conversion contracts are closed vocabularies.
// CEP:STATUS: complete
// CEP:FAILURE: emits type_mismatch, type_generic_argument_required, name_undefined, and effect diagnostics.
// CEP:ASSUMES: the receiver expression was typeable; conversion targets arrive as explicit generic arguments.
// CEP:COST: O(methods x impls) per call, bounded by module size.
// CEP:EVIDENCE: method, arith, and conversion tests.
// CEP:ID: SEMA-302
auto check_method_call_expression(TypeCheckState& state, const ast::Expr& expr, const Type* expected) noexcept -> Type* {
    static_cast<void>(expected);
    const ast::Expr* receiver = expr.callee;
    if (receiver == nullptr) {
        return state.error_type;
    }
    Type* self = check_expression(state, *receiver, nullptr);
    const std::uint32_t name = expr.name_id;
    if (self == nullptr || self->kind == TypeKind::error) {
        for (std::uint32_t index = 0U; index < expr.arg_count; index += 1U) {
            if (expr.args != nullptr && expr.args[index] != nullptr) {
                static_cast<void>(check_expression(state, *expr.args[index], nullptr));
            }
        }
        return state.error_type;
    }
    if (builtin::is_arith_method(name)) {
        if (!is_integer(self->kind) || expr.arg_count != 1U) {
            return mismatch_diag(state, expr.range);
        }
        const ast::Expr* operand = expr.args != nullptr ? expr.args[0] : nullptr;
        Type* other = operand != nullptr ? check_expression(state, *operand, self) : nullptr;
        if (!type_equivalent(self, other)) {
            return mismatch_diag(state, expr.range);
        }
        // All four arith prefixes (wrapping, checked, saturating, overflowing) yield the
        // operand type; overflow reporting happens at the TIR level, so sema invents nothing.
        return self;
    }
    const ConversionKind conversion = conversion_kind_for(name);
    if (conversion != ConversionKind::none) {
        if (expr.as_type == nullptr) {
            emit_diag(state, core::DiagId::type_generic_argument_required, expr.range);
            return state.error_type;
        }
        const ast::TypeExpr* target_expr = expr.as_type->arg_count != 0U && expr.as_type->args != nullptr
            ? expr.as_type->args[0] : expr.as_type;
        Type* target = canonical_type(state, *target_expr);
        if (!check_conversion_method(state, conversion, self, target, expr.range)) {
            return state.error_type;
        }
        return conversion == ConversionKind::try_from ? make_tagged_pair(state, target) : target;
    }
    for (const FunctionInfo& method : state.functions) {
        if (!method.is_method || method.name_id != name || method.method_target == nullptr) {
            continue;
        }
        bool receiver_ok = type_equivalent(self, method.method_target);
        if (!receiver_ok && self->kind == TypeKind::ref_shared && method.self_kind != kSelfKindMutRef) {
            receiver_ok = type_equivalent(self->element, method.method_target);
        }
        if (!receiver_ok && self->kind == TypeKind::ref_mut) {
            receiver_ok = type_equivalent(self->element, method.method_target);
        }
        if (!receiver_ok) {
            continue;
        }
        Type* parameters[core::k_max_generic_depth]{};
        std::uint32_t count = 0U;
        const ast::FnDecl* decl = method.decl;
        for (std::uint32_t index = 0U; decl != nullptr && index < decl->param_count && count < core::k_max_generic_depth; index += 1U) {
            const ast::Param* param = decl->params[index];
            if (param == nullptr || param->is_self) {
                continue;
            }
            parameters[count] = param->type != nullptr ? canonical_type(state, *param->type) : state.error_type;
            count += 1U;
        }
        check_call_arguments(state, expr, parameters, count);
        check_call_effects(state, method.effects_mask | method.authorities_mask, expr.range);
        return method.return_type;
    }
    if (self->kind == TypeKind::trait_object) {
        const TraitInfo* trait = trait_by_name(state, self->name_id);
        if (trait != nullptr) {
            for (const ast::FnDecl* decl : trait->methods) {
                if (decl == nullptr || decl->name_id != name) {
                    continue;
                }
                Type* parameters[core::k_max_generic_depth]{};
                std::uint32_t count = 0U;
                for (std::uint32_t index = 0U; index < decl->param_count && count < core::k_max_generic_depth; index += 1U) {
                    const ast::Param* param = decl->params[index];
                    if (param == nullptr || param->is_self) {
                        continue;
                    }
                    parameters[count] = param->type != nullptr ? canonical_type(state, *param->type) : state.error_type;
                    count += 1U;
                }
                check_call_arguments(state, expr, parameters, count);
                check_call_effects(state, decl->effects_mask, expr.range);
                Type* result = decl->return_type != nullptr ? canonical_type(state, *decl->return_type) : state.unit_type;
                return result;
            }
        }
    }
    emit_diag(state, core::DiagId::name_undefined, expr.range);
    return state.error_type;
}

// CEP:WHAT: Types field access on structs and unions, requiring unsafe context for union reads.
// CEP:WHY: Field types come from the declaration tables; unions overlay storage and demand explicit authorization.
// CEP:STATUS: complete
// CEP:FAILURE: emits name_undefined for missing fields, type_mismatch for non-nominal receivers, and unsafe diagnostics.
// CEP:ASSUMES: none.
// CEP:COST: O(fields).
// CEP:EVIDENCE: field access tests.
auto check_field_expression(TypeCheckState& state, const ast::Expr& expr) noexcept -> Type* {
    const ast::Expr* base = expr.lhs;
    if (base == nullptr) {
        return state.error_type;
    }
    Type* object = check_expression(state, *base, nullptr);
    if (object == nullptr || object->kind == TypeKind::error) {
        return state.error_type;
    }
    if (object->kind == TypeKind::struct_) {
        const StructInfo* info = struct_by_name(state, object->name_id);
        if (info != nullptr) {
            for (std::size_t index = 0U; index < info->field_name_ids.size(); index += 1U) {
                if (info->field_name_ids[index] == expr.name_id) {
                    return info->field_types[index];
                }
            }
        }
        emit_diag(state, core::DiagId::name_undefined, expr.range);
        return state.error_type;
    }
    if (object->kind == TypeKind::union_) {
        check_unsafe_operation(state, 0U, expr.range);
        const UnionInfo* info = union_by_name(state, object->name_id);
        if (info != nullptr) {
            for (std::size_t index = 0U; index < info->field_name_ids.size(); index += 1U) {
                if (info->field_name_ids[index] == expr.name_id) {
                    return info->field_types[index];
                }
            }
        }
        emit_diag(state, core::DiagId::name_undefined, expr.range);
        return state.error_type;
    }
    return mismatch_diag(state, expr.range);
}

// CEP:WHY: Indexing resolves to the element type of arrays and slices with an integer index.
// CEP:WHAT: Types indexing expressions.
// CEP:STATUS: complete
// CEP:FAILURE: emits type_mismatch for non-indexable bases or non-integer indices.
// CEP:ASSUMES: none.
// CEP:COST: O(1).
// CEP:EVIDENCE: indexing tests.
auto check_index_expression(TypeCheckState& state, const ast::Expr& expr) noexcept -> Type* {
    const ast::Expr* base = expr.lhs;
    const ast::Expr* index = expr.rhs;
    if (base == nullptr || index == nullptr) {
        return state.error_type;
    }
    Type* object = check_expression(state, *base, nullptr);
    Type* index_type = check_expression(state, *index, primitive_scalar(state, TypeKind::usize));
    if (object == nullptr || object->kind == TypeKind::error || index_type == nullptr
        || !is_integer(index_type->kind)) {
        return state.error_type;
    }
    if (object->kind == TypeKind::array || object->kind == TypeKind::slice) {
        return object->element != nullptr ? object->element : state.error_type;
    }
    return mismatch_diag(state, expr.range);
}

namespace {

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
        if (expr.lhs != nullptr) {
            static_cast<void>(check_expression(state, *expr.lhs, nullptr));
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
    }
    pop_scope(state);
    Type fn{};
    fn.kind = TypeKind::fn_ptr;
    fn.element = result;
    Type* parts[1] = {parameter != nullptr ? parameter : state.error_type};
    return canonical_composite(state, fn, parts, expr.bind_pattern != nullptr ? 1U : 0U);
}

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

// CEP:WHAT: Verifies one pattern against the scrutinee type without registering bindings.
// CEP:WHY: Exhaustiveness and shape checking must be separable from binding registration for guards.
// CEP:STATUS: complete
// CEP:FAILURE: emits type_mismatch for shape violations and name errors for unknown variants or fields.
// CEP:ASSUMES: the scrutinee type is canonical.
// CEP:COST: O(pattern size).
// CEP:EVIDENCE: pattern tests.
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

namespace {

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
        Type* value = expr.lhs != nullptr ? check_expression(state, *expr.lhs, nullptr) : nullptr;
        if (expr.lhs != nullptr && state.current_function != nullptr) {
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
        if ((expr.flags & 0x1U) != 0U) {
            authority |= builtin::kEffectAuthorityMemoryBit;
        }
        if ((expr.flags & 0x2U) != 0U) {
            authority |= builtin::kEffectAuthorityHardwareBit;
        }
        if ((expr.flags & 0x4U) != 0U) {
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

// CEP:ID: SEMA-309
