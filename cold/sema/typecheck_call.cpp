// CEP:FILE: cold/sema/typecheck_call.cpp
// CEP:WHAT: Name resolution (locals, globals, functions), effect and unsafe gates, and call typing: intrinsics, direct calls with explicit generic substitution, method calls, field access, and indexing (TTH-003, TTH-007, TTH-015).
// CEP:WHY: Calls are the only effect boundary in 0.1 and every callee resolves through one deterministic table; keeping resolution, effects, and call forms in one unit isolates the boundary rules from the expression dispatcher.
// CEP:CLASS: CEP-1
// CEP:STATUS: complete
// CEP:FAILURE: emits name_*/effect_*/type_* diagnostics through the state sink; unknown callees yield the error type.
// CEP:ASSUMES: declaration registration (phase one) completed before any body is checked; intrinsics are recognized by their names.hpp vocabulary ids.
// CEP:COST: O(globals + functions + args) per call; name and method resolution are linear scans bounded by module size.
// CEP:EVIDENCE: unit tests tests/unit/sema/typecheck_test.cpp call, intrinsic, generic, method, and effect cases.

#include "tether/sema/typecheck.hpp"
#include "tether/sema/typecheck_internal.hpp"

#include "tether/sema/names.hpp"

#include "tether/core/limits.hpp"

#include <vector>

namespace tether::sema {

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
// CEP:ID: SEMA-309
auto resolve_value_name(TypeCheckState& state, std::uint32_t name_id, const core::SourceRange& range) noexcept -> Type* {
    if (const LocalBinding* binding = lookup_binding(state, name_id)) {
        return binding->type;
    }
    for (const ValueInfo& global : state.globals) {
        if (global.name_id == name_id) {
            check_visible(state, global.visibility, global.module_depth, range);
            check_cross_file_access(state, global.file_id, global.visibility, range);
            return global.type;
        }
    }
    if (const FunctionInfo* function = resolve_function(state, name_id)) {
        check_visible(state, function->visibility, function->module_depth, range);
        check_cross_file_access(state, function->file_id, function->visibility, range);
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

// Arity of the (value, bool) tuple that fallible try_from-style conversions return.
constexpr std::uint32_t k_try_from_pair_arity = 2U;

// CEP:WHAT: Builds the tuple type used by try_from results.
// CEP:WHY: 0.1 has no builtin Option nominal, so fallible conversions carry (T, bool) pairs.
// CEP:STATUS: complete
// CEP:FAILURE: returns the error type on arena exhaustion.
// CEP:ASSUMES: the element type is canonical.
// CEP:COST: one pool scan.
// CEP:EVIDENCE: try_from tests.
auto make_tagged_pair(TypeCheckState& state, Type* value) noexcept -> Type* {
    Type* parts[k_try_from_pair_arity] = {value, primitive_scalar(state, TypeKind::bool_)};
    Type tuple{};
    tuple.kind = TypeKind::tuple;
    return canonical_composite(state, tuple, parts, k_try_from_pair_arity);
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
            check_cross_file_access(state, function->file_id, function->visibility, expr.range);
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
        check_cross_file_access(state, method.file_id, method.visibility, expr.range);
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
// CEP:ID: SEMA-310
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
// CEP:ID: SEMA-311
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

}
