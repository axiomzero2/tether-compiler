// CEP:FILE: cold/sema/typecheck_decl.cpp
// CEP:WHAT: Two-phase declaration registration and validation: module names and visibility, lifetimes and sized positions, function signatures, struct, enum, union, trait, impl, and alias registration, global values, generic bounds, unsafe contracts, and effect narrowing (TTH-003, TTH-007, TTH-010).
// CEP:WHY: Two-phase resolution requires every signature registered and validated before any body is checked; implementations may narrow trait effects but never widen them.
// CEP:CLASS: CEP-1
// CEP:STATUS: complete
// CEP:FAILURE: emits type_*/name_*/effect_*/parse_reserved_construct/unsafe_* diagnostics through the state sink; invalid declarations register with their offending parts reported.
// CEP:ASSUMES: called during phase one in declaration order; canonical type construction arrives through typecheck_internal.hpp from typecheck_types.cpp.
// CEP:COST: O(declarations x fields) for duplicate detection plus table inserts bounded by module size.
// CEP:EVIDENCE: unit tests tests/unit/sema/typecheck_test.cpp signature, visibility, bounds, and effect-lattice cases.

#include "tether/sema/typecheck.hpp"
#include "tether/sema/typecheck_internal.hpp"

#include "tether/core/limits.hpp"
#include "tether/sema/names.hpp"

namespace tether::sema {

// CEP:WHAT: Checks a reference against the visibility form and declaring depth of its target.
// CEP:WHY: Private items are visible only at or below their declaring module depth; pub(super) adds one level of reach.
// CEP:STATUS: complete
// CEP:FAILURE: emits name_visibility for private and pub(super) breaches; best effort for the single-module tree.
// CEP:ASSUMES: state.module_depth tracks the checking context inside mod blocks.
// CEP:COST: O(1).
// CEP:EVIDENCE: visibility tests.
auto check_visible(TypeCheckState& state, std::uint32_t visibility, std::uint32_t decl_depth,
                   const core::SourceRange& range) noexcept -> void {
    const std::uint32_t form = visibility & kVisibilityFormMask;
    if ((form == kVisibilityPrivate && state.module_depth < decl_depth)
        || (form == kVisibilityPubSuper && state.module_depth + 1U < decl_depth)) {
        emit_diag(state, core::DiagId::name_visibility, range);
    }
}

// CEP:WHAT: Gates one resolved declaration on the cross-file visibility rules: same-file references keep the module-depth rules, cross-file references require pub or pub(crate) and an explicit import of the defining module.
// CEP:WHY: TTH-002 section 2.3 makes imports the only cross-module visibility channel; a deterministic single gate keeps every cross-file reference site identical.
// CEP:STATUS: complete
// CEP:FAILURE: emits name_visibility for non-pub targets and name_not_imported for pub targets whose module is not imported.
// CEP:ASSUMES: state.cross_file is null for the single-module legacy entry, which keeps every reference same-file.
// CEP:COST: O(imports) per cross-file reference.
// CEP:EVIDENCE: tests/unit/sema/multifile_test.cpp.
auto check_cross_file_access(TypeCheckState& state, std::uint32_t decl_file_id, std::uint32_t visibility,
                             const core::SourceRange& range) noexcept -> void {
    if (state.cross_file == nullptr || decl_file_id == state.current_file_id) {
        return;
    }
    const std::uint32_t form = visibility & kVisibilityFormMask;
    if (form != kVisibilityPub && form != kVisibilityPubCrate) {
        emit_diag(state, core::DiagId::name_visibility, range);
        return;
    }
    if (!state.cross_file->is_imported(state.current_file_id, decl_file_id)) {
        emit_diag(state, core::DiagId::name_not_imported, range);
    }
}

// CEP:WHAT: Registers a module-level declaration name and rejects duplicates and compiler-vocabulary collisions.
// CEP:WHY: Duplicate declarations are ambiguous and user names must never occupy compiler-reserved ids.
// CEP:STATUS: complete
// CEP:FAILURE: emits parse_reserved_construct for reserved ids and name_duplicate for repeats.
// CEP:ASSUMES: module-level names are unique per module and accumulate in declaration order.
// CEP:COST: O(module declarations) linear scan.
// CEP:EVIDENCE: duplicate and reserved-name tests.
auto add_module_name(TypeCheckState& state, std::uint32_t name_id, const core::SourceRange& range) noexcept -> void {
    if (name_id < builtin::kFirstUserNameId) {
        emit_diag(state, core::DiagId::parse_reserved_construct, range);
    }
    for (const std::uint32_t existing : state.module_names) {
        if (existing == name_id) {
            emit_diag(state, core::DiagId::name_duplicate, range);
            return;
        }
    }
    state.module_names.push_back(name_id);
}

// CEP:WHAT: Verifies every reference inside a type expression names a declared lifetime.
// CEP:WHY: Elision is prohibited; an undeclared region is a hard error (TTH-002-OQ-002).
// CEP:STATUS: complete
// CEP:FAILURE: emits type_missing_lifetime.
// CEP:ASSUMES: the lifetime mask was collected from the enclosing declaration.
// CEP:COST: O(type expression nodes).
// CEP:EVIDENCE: lifetime tests.
auto check_lifetime_declarations(TypeCheckState& state, const ast::TypeExpr* type_expr,
                                 std::uint32_t lifetime_mask) noexcept -> void {
    if (type_expr == nullptr) {
        return;
    }
    if (type_expr->kind == ast::NodeKind::type_ref
        && (!type_expr->has_lifetime || !builtin::is_lifetime_id(type_expr->lifetime_id)
            || (lifetime_mask & (1U << (type_expr->lifetime_id - builtin::kLifetimeA))) == 0U)) {
        emit_diag(state, core::DiagId::type_missing_lifetime, type_expr->range);
    }
    check_lifetime_declarations(state, type_expr->element, lifetime_mask);
    for (std::uint32_t index = 0U; type_expr->args != nullptr && index < type_expr->arg_count; index += 1U) {
        check_lifetime_declarations(state, type_expr->args[index], lifetime_mask);
    }
}

// CEP:WHAT: Rejects unsized types in directly-owned storage positions.
// CEP:WHY: Dynamically sized types exist only behind pointers (TTH-003-OQ-012).
// CEP:STATUS: complete
// CEP:FAILURE: emits type_unsized_local.
// CEP:COST: O(1).
// CEP:EVIDENCE: unsized local tests.
auto check_sized_position(TypeCheckState& state, const Type* type, const core::SourceRange& range) noexcept -> void {
    if (type != nullptr && (type->kind == TypeKind::slice || type->kind == TypeKind::trait_object)) {
        emit_diag(state, core::DiagId::type_unsized_local, range);
    }
}

// CEP:WHAT: Validates a function parameter list for duplicates, reserved names, lifetimes, and sized positions.
// CEP:WHY: Signatures are the ABI surface; every rule violation must be named here.
// CEP:STATUS: complete
// CEP:FAILURE: emits name_duplicate, parse_reserved_construct, type_missing_lifetime, type_unsized_local.
// CEP:ASSUMES: the function's generics were checked already.
// CEP:COST: O(parameters x parameters) for duplicate detection, bounded by the parameter limit.
// CEP:ID: SEMA-209
// CEP:EVIDENCE: signature tests.
auto check_function_params(TypeCheckState& state, const ast::FnDecl& decl, std::uint32_t lifetime_mask) noexcept -> void {
    for (std::uint32_t outer = 0U; outer < decl.param_count; outer += 1U) {
        const ast::Param* param = decl.params[outer];
        if (param == nullptr) {
            continue;
        }
        if (builtin::is_reserved_name(param->name_id)) {
            emit_diag(state, core::DiagId::parse_reserved_construct, param->range);
        }
        for (std::uint32_t inner = outer + 1U; inner < decl.param_count; inner += 1U) {
            const ast::Param* other = decl.params[inner];
            if (other != nullptr && other->name_id == param->name_id) {
                emit_diag(state, core::DiagId::name_duplicate, param->range);
            }
        }
        check_lifetime_declarations(state, param->type, lifetime_mask);
        if (param->type != nullptr) {
            check_sized_position(state, canonical_type(state, *param->type), param->range);
        }
    }
}

// CEP:WHAT: Requires a layout attribute for nominal types used at an extern ABI boundary.
// CEP:WHY: Layout is unspecified without #[repr(...)] and foreign code cannot guess it (TTH-003-OQ-008).
// CEP:STATUS: complete
// CEP:FAILURE: emits type_layout_attribute_required.
// CEP:ASSUMES: the struct table was populated in phase one before extern signatures are checked.
// CEP:COST: O(1) plus table lookup.
// CEP:EVIDENCE: ABI boundary tests.
auto check_layout_at_abi_boundary(TypeCheckState& state, const Type* type, const core::SourceRange& range) noexcept -> void {
    if (type == nullptr || (type->kind != TypeKind::struct_ && type->kind != TypeKind::enum_
                            && type->kind != TypeKind::union_)) {
        return;
    }
    const StructInfo* info = struct_by_name(state, type->name_id);
    if (info == nullptr || !info->is_copy) {
        emit_diag(state, core::DiagId::type_layout_attribute_required, range);
    }
}

namespace {

// CEP:WHAT: Validates one generic parameter and its bound list against the reserved, shadowing, and trait rules.
// CEP:WHY: Variance annotations and reserved spellings are rejected in 0.1; bounds must name declared traits (TTH-003-OQ-006).
// CEP:STATUS: complete
// CEP:FAILURE: emits type_variance_reserved, parse_reserved_construct, shadowing, and type_unknown.
// CEP:COST: O(bounds + module names).
// CEP:EVIDENCE: variance and bounds tests.
auto check_generic_param(TypeCheckState& state, const ast::GenericParam& param) noexcept -> void {
    if (builtin::is_variance_name(param.name_id)) {
        emit_diag(state, core::DiagId::type_variance_reserved, param.range);
        return;
    }
    if (builtin::is_reserved_name(param.name_id)) {
        emit_diag(state, core::DiagId::parse_reserved_construct, param.range);
        return;
    }
    for (const std::uint32_t module_name : state.module_names) {
        if (module_name == param.name_id) {
            emit_diag(state, core::DiagId::shadowing, param.range);
            return;
        }
    }
    for (std::uint32_t index = 0U; index < param.bound_count; index += 1U) {
        const ast::TypeExpr* bound = param.bounds != nullptr ? param.bounds[index] : nullptr;
        if (bound == nullptr) {
            continue;
        }
        if (const TraitInfo* bound_trait = trait_by_name(state, bound->name_id)) {
            check_cross_file_access(state, bound_trait->file_id, bound_trait->visibility, bound->range);
        } else {
            emit_diag(state, core::DiagId::type_unknown, bound->range);
        }
    }
}

// CEP:WHAT: Installs a declaration's generic parameters as the active canonicalization scope.
// CEP:WHY: Type expressions inside a generic declaration must resolve T and const params structurally.
// CEP:STATUS: complete
// CEP:FAILURE: none.
// CEP:ASSUMES: callers restore state.generic_params from the returned snapshot.
// CEP:COST: O(generic parameters).
// CEP:EVIDENCE: generic declaration tests.
auto enter_generic_scope(TypeCheckState& state, ast::GenericParam** generics,
                         std::uint32_t generic_count) noexcept -> void {
    for (std::uint32_t index = 0U; index < generic_count; index += 1U) {
        const ast::GenericParam* param = generics[index];
        if (param != nullptr) {
            check_generic_param(state, *param);
            state.generic_params.push_back(GenericParamInfo{param->name_id, param->is_const});
        }
    }
}

}

// CEP:WHAT: Validates a function declaration signature, registers it in the declaration tables, and appends its model entry.
// CEP:WHY: Two-phase resolution requires every signature registered before any body is checked.
// CEP:STATUS: complete
// CEP:FAILURE: emits reserved, duplicate, lifetime, unsized, contract, layout, and effect diagnostics.
// CEP:ASSUMES: called during phase one for every function-shaped declaration.
// CEP:COST: O(parameters) plus table inserts.
// CEP:EVIDENCE: signature and model tests.
// CEP:ID: SEMA-100
auto register_function_declaration(TypeCheckState& state, const ast::FnDecl& decl, bool register_global_name) noexcept -> void {
    if (register_global_name) {
        add_module_name(state, decl.name_id, decl.range);
    }
    if (builtin::is_reserved_name(decl.name_id)) {
        emit_diag(state, core::DiagId::parse_reserved_construct, decl.range);
    }
    std::uint32_t lifetime_mask = 0U;
    for (std::uint32_t index = 0U; index < decl.generic_count; index += 1U) {
        const ast::GenericParam* param = decl.generics[index];
        if (param != nullptr && builtin::is_lifetime_id(param->name_id)) {
            lifetime_mask |= 1U << (param->name_id - builtin::kLifetimeA);
        }
    }
    const std::size_t generic_base = state.generic_params.size();
    enter_generic_scope(state, decl.generics, decl.generic_count);
    check_function_params(state, decl, lifetime_mask);
    check_lifetime_declarations(state, decl.return_type, lifetime_mask);
    Type* return_type = state.unit_type;
    if (decl.return_type != nullptr) {
        return_type = canonical_type(state, *decl.return_type);
        check_sized_position(state, return_type, decl.range);
    }
    if (decl.is_extern && (decl.effects_mask & builtin::kKnownEffectMask) == 0U) {
        emit_diag(state, core::DiagId::effect_missing, decl.range);
    }
    if (decl.is_extern) {
        check_layout_at_abi_boundary(state, return_type, decl.range);
        for (std::uint32_t index = 0U; index < decl.param_count; index += 1U) {
            const ast::Param* param = decl.params[index];
            if (param != nullptr && param->type != nullptr) {
                check_layout_at_abi_boundary(state, canonical_type(state, *param->type), param->range);
            }
        }
    }
    if (decl.is_unsafe) {
        check_unsafe_fn_contract(state, decl);
    }
    FunctionInfo info{};
    info.name_id = decl.name_id;
    info.decl = &decl;
    info.return_type = return_type;
    info.effects_mask = decl.effects_mask & builtin::kKnownEffectMask;
    info.authorities_mask = decl.unsafe_authorities_mask & builtin::kKnownEffectMask;
    info.file_id = state.current_file_id;
    // Extern declarations are global ABI symbols; module privacy does not apply to them.
    info.visibility = decl.is_extern ? kVisibilityPub : decl.visibility;
    info.module_depth = state.module_depth;
    if (state.current_impl_target != nullptr) {
        info.is_method = true;
        info.method_target = state.current_impl_target;
        const ast::Param* first = decl.param_count != 0U ? decl.params[0] : nullptr;
        info.self_kind = (first != nullptr && first->is_self) ? first->self_kind : kSelfKindByValue;
    }
    state.generic_params.resize(generic_base);
    state.functions.push_back(info);
}

// CEP:WHAT: Validates a struct declaration: names, generics, fields, self-reference, and copy attribute.
// CEP:WHY: Nominal identity, layout recursion, and self-referential storage are rejected here (TTH-004-OQ-003).
// CEP:STATUS: complete
// CEP:FAILURE: emits parse_reserved_construct, name_duplicate, shadowing, type_missing_lifetime, type_unsized_local, self_referential_struct, type_recursive_indirection.
// CEP:ASSUMES: called once per struct in phase one.
// CEP:COST: O(fields^2) for duplicate detection plus O(fields) canonicalization.
// CEP:EVIDENCE: nominal typing and recursion tests.
// CEP:ID: SEMA-101
auto register_struct_declaration(TypeCheckState& state, const ast::StructDecl& decl) noexcept -> void {
    add_module_name(state, decl.name_id, decl.range);
    if (builtin::is_reserved_name(decl.name_id)) {
        emit_diag(state, core::DiagId::parse_reserved_construct, decl.range);
    }
    std::uint32_t lifetime_mask = 0U;
    for (std::uint32_t index = 0U; index < decl.generic_count; index += 1U) {
        const ast::GenericParam* param = decl.generics[index];
        if (param != nullptr && builtin::is_lifetime_id(param->name_id)) {
            lifetime_mask |= 1U << (param->name_id - builtin::kLifetimeA);
        }
    }
    const std::size_t generic_base = state.generic_params.size();
    enter_generic_scope(state, decl.generics, decl.generic_count);
    StructInfo info{};
    info.name_id = decl.name_id;
    info.is_tuple = decl.is_tuple_struct;
    info.visibility = decl.visibility;
    info.module_depth = state.module_depth;
    info.file_id = state.current_file_id;
    info.generic_count = decl.generic_count;
    for (std::uint32_t index = 0U; index < decl.attributes.count; index += 1U) {
        const ast::Attribute* attribute = decl.attributes.items[index];
        if (attribute != nullptr && attribute->name_id == builtin::kAttrCopy) {
            info.is_copy = true;
        }
    }
    for (std::uint32_t outer = 0U; outer < decl.field_count; outer += 1U) {
        const ast::Field* field = decl.fields[outer];
        if (field == nullptr) {
            continue;
        }
        for (std::uint32_t inner = outer + 1U; inner < decl.field_count; inner += 1U) {
            const ast::Field* other = decl.fields[inner];
            if (other != nullptr && other->name_id == field->name_id) {
                emit_diag(state, core::DiagId::name_duplicate, field->range);
            }
        }
        check_lifetime_declarations(state, field->type, lifetime_mask);
        Type* field_type = state.error_type;
        if (field->type != nullptr) {
            field_type = canonical_type(state, *field->type);
            check_sized_position(state, field_type, field->range);
            const ast::TypeExpr* probe = field->type;
            if (probe->kind == ast::NodeKind::type_ref || probe->kind == ast::NodeKind::type_ptr) {
                for (const ast::TypeExpr* inner = probe->element; inner != nullptr; inner = inner->element) {
                    if (inner->name_id == decl.name_id) {
                        emit_diag(state, core::DiagId::self_referential_struct, field->range);
                    }
                }
            } else if (probe->name_id == decl.name_id) {
                emit_diag(state, core::DiagId::type_recursive_indirection, field->range);
            }
        }
        info.field_name_ids.push_back(field->name_id);
        info.field_types.push_back(field_type);
    }
    state.generic_params.resize(generic_base);
    state.structs.push_back(info);
}

// CEP:WHAT: Validates an enum declaration and assigns deterministic discriminants.
// CEP:WHY: Variant tables drive construction, conversion, and match coverage.
// CEP:STATUS: complete
// CEP:FAILURE: emits duplicate, reserved, variance, and lifetime diagnostics.
// CEP:ASSUMES: called once per enum in phase one.
// CEP:COST: O(variants x variants) for duplicate detection plus canonicalization.
// CEP:EVIDENCE: enum and match tests.
// CEP:ID: SEMA-102
auto register_enum_declaration(TypeCheckState& state, const ast::EnumDecl& decl) noexcept -> void {
    add_module_name(state, decl.name_id, decl.range);
    if (builtin::is_reserved_name(decl.name_id)) {
        emit_diag(state, core::DiagId::parse_reserved_construct, decl.range);
    }
    const std::size_t generic_base = state.generic_params.size();
    enter_generic_scope(state, decl.generics, decl.generic_count);
    EnumInfo info{};
    info.name_id = decl.name_id;
    info.visibility = decl.visibility;
    info.module_depth = state.module_depth;
    info.file_id = state.current_file_id;
    info.generic_count = decl.generic_count;
    for (std::uint32_t index = 0U; index < decl.generic_count; index += 1U) {
        const ast::GenericParam* param = decl.generics[index];
        if (param != nullptr) {
            info.generic_names.push_back(param->name_id);
        }
    }
    for (std::uint32_t index = 0U; index < decl.attributes.count; index += 1U) {
        const ast::Attribute* attribute = decl.attributes.items[index];
        if (attribute != nullptr && attribute->name_id == builtin::kAttrNonExhaustive) {
            info.non_exhaustive = true;
        }
    }
    std::uint64_t next_discriminant = 0U;
    for (std::uint32_t outer = 0U; outer < decl.variant_count; outer += 1U) {
        const ast::EnumVariant* variant = decl.variants[outer];
        if (variant == nullptr) {
            continue;
        }
        for (std::uint32_t inner = outer + 1U; inner < decl.variant_count; inner += 1U) {
            const ast::EnumVariant* other = decl.variants[inner];
            if (other != nullptr && other->name_id == variant->name_id) {
                emit_diag(state, core::DiagId::name_duplicate, variant->range);
            }
        }
        EnumVariantInfo variant_info{};
        variant_info.name_id = variant->name_id;
        variant_info.discriminant = variant->discriminant_explicit ? variant->discriminant : next_discriminant;
        for (std::uint32_t payload = 0U; payload < variant->payload_count; payload += 1U) {
            const ast::TypeExpr* payload_type = variant->payload_types[payload];
            if (payload_type != nullptr) {
                variant_info.payload_types.push_back(canonical_type(state, *payload_type));
            }
        }
        next_discriminant = variant_info.discriminant + 1U;
        info.variants.push_back(variant_info);
    }
    state.generic_params.resize(generic_base);
    state.enums.push_back(info);
}

// CEP:WHAT: Validates a union declaration and records its overlapping fields.
// CEP:WHY: Union reads require unsafe authorization and the field table downstream.
// CEP:STATUS: complete
// CEP:FAILURE: emits duplicate and reserved diagnostics.
// CEP:ASSUMES: called once per union in phase one declaration order.
// CEP:COST: O(fields^2) duplicate detection.
// CEP:ID: SEMA-210
// CEP:EVIDENCE: union tests.
auto register_union_declaration(TypeCheckState& state, const ast::UnionDecl& decl) noexcept -> void {
    add_module_name(state, decl.name_id, decl.range);
    if (builtin::is_reserved_name(decl.name_id)) {
        emit_diag(state, core::DiagId::parse_reserved_construct, decl.range);
    }
    UnionInfo info{};
    info.name_id = decl.name_id;
    info.visibility = decl.visibility;
    info.module_depth = state.module_depth;
    info.file_id = state.current_file_id;
    for (std::uint32_t outer = 0U; outer < decl.field_count; outer += 1U) {
        const ast::Field* field = decl.fields[outer];
        if (field == nullptr) {
            continue;
        }
        for (std::uint32_t inner = outer + 1U; inner < decl.field_count; inner += 1U) {
            const ast::Field* other = decl.fields[inner];
            if (other != nullptr && other->name_id == field->name_id) {
                emit_diag(state, core::DiagId::name_duplicate, field->range);
            }
        }
        info.field_name_ids.push_back(field->name_id);
        info.field_types.push_back(field->type != nullptr ? canonical_type(state, *field->type) : state.error_type);
    }
    state.unions.push_back(info);
}

// CEP:WHAT: Registers a trait declaration with its method signatures.
// CEP:WHY: Trait methods are the contract that implementations may narrow but never widen.
// CEP:STATUS: complete
// CEP:FAILURE: emits reserved and duplicate diagnostics; method signatures validate like functions.
// CEP:ASSUMES: called once per trait in phase one; methods register through the function path.
// CEP:COST: O(methods) signature validation.
// CEP:ID: SEMA-211
// CEP:EVIDENCE: impl narrowing tests.
auto register_trait_declaration(TypeCheckState& state, const ast::TraitDecl& decl) noexcept -> void {
    add_module_name(state, decl.name_id, decl.range);
    if (builtin::is_reserved_name(decl.name_id)) {
        emit_diag(state, core::DiagId::parse_reserved_construct, decl.range);
    }
    TraitInfo info{};
    info.name_id = decl.name_id;
    info.visibility = decl.visibility;
    info.module_depth = state.module_depth;
    info.file_id = state.current_file_id;
    for (std::uint32_t index = 0U; index < decl.method_count; index += 1U) {
        const ast::FnDecl* method = decl.methods[index];
        if (method != nullptr) {
            register_function_declaration(state, *method, false);
            info.methods.push_back(method);
        }
    }
    state.traits.push_back(info);
}

// CEP:WHAT: Validates an impl declaration: target typing, trait existence, duplicate rejection, method signatures, effect narrowing, and operator restrictions.
// CEP:WHY: Implementations may narrow a trait's effects, never widen; operator impls may not declare io or block (TTH-007-OQ-001, TTH-015-OQ-017).
// CEP:STATUS: complete
// CEP:FAILURE: emits type_unknown, name_duplicate, effect_missing, effect_operator_restriction, and signature diagnostics.
// CEP:ASSUMES: called once per impl in phase one; Self resolves to the target while signatures are checked.
// CEP:COST: O(methods) signature validation plus table lookups.
// CEP:EVIDENCE: effect lattice and operator restriction tests.
// CEP:ID: SEMA-103
auto register_impl_declaration(TypeCheckState& state, const ast::ImplDecl& decl) noexcept -> void {
    const std::size_t generic_base = state.generic_params.size();
    enter_generic_scope(state, decl.generics, decl.generic_count);
    Type* target = state.error_type;
    if (decl.target_type != nullptr) {
        target = canonical_type(state, *decl.target_type);
    }
    if (decl.has_trait) {
        if (const TraitInfo* trait = trait_by_name(state, decl.trait_name_id)) {
            check_cross_file_access(state, trait->file_id, trait->visibility, decl.range);
        } else {
            emit_diag(state, core::DiagId::type_unknown, decl.range);
        }
    }
    for (const ImplInfo& existing : state.impls) {
        if (existing.has_trait == decl.has_trait && existing.trait_name_id == decl.trait_name_id
            && type_equivalent(existing.target, target)) {
            emit_diag(state, core::DiagId::name_duplicate, decl.range);
        }
    }
    ImplInfo info{};
    info.trait_name_id = decl.trait_name_id;
    info.has_trait = decl.has_trait;
    info.target = target;
    info.module_depth = state.module_depth;
    Type* previous_target = state.current_impl_target;
    state.current_impl_target = target;
    for (std::uint32_t index = 0U; index < decl.method_count; index += 1U) {
        const ast::FnDecl* method = decl.methods[index];
        if (method != nullptr) {
            register_function_declaration(state, *method, false);
            info.methods.push_back(method);
        }
    }
    state.current_impl_target = previous_target;
    state.generic_params.resize(generic_base);
    state.impls.push_back(info);
    if (decl.has_trait) {
        check_impl_effect_narrowing(state, decl);
        check_operator_effect_restriction(state, decl);
    }
}

// CEP:WHAT: Registers a type alias as a transparent name.
// CEP:WHY: Aliases resolve to their target for equivalence; they introduce no new nominal identity.
// CEP:STATUS: complete
// CEP:FAILURE: emits reserved and duplicate diagnostics.
// CEP:ASSUMES: called once per alias in phase one; targets resolve inside the alias generic scope.
// CEP:COST: O(1) plus canonicalization of the target.
// CEP:ID: SEMA-212
// CEP:EVIDENCE: alias tests.
auto register_alias_declaration(TypeCheckState& state, const ast::TypeAliasDecl& decl) noexcept -> void {
    add_module_name(state, decl.name_id, decl.range);
    if (builtin::is_reserved_name(decl.name_id)) {
        emit_diag(state, core::DiagId::parse_reserved_construct, decl.range);
    }
    const std::size_t generic_base = state.generic_params.size();
    enter_generic_scope(state, decl.generics, decl.generic_count);
    AliasInfo info{};
    info.name_id = decl.name_id;
    info.visibility = decl.visibility;
    info.module_depth = state.module_depth;
    info.file_id = state.current_file_id;
    info.generic_count = decl.generic_count;
    info.target = decl.target != nullptr ? canonical_type(state, *decl.target) : state.error_type;
    state.generic_params.resize(generic_base);
    state.aliases.push_back(info);
}

// CEP:WHAT: Registers a module-level constant or static value.
// CEP:WHY: Globals participate in name resolution and shadowing checks.
// CEP:STATUS: complete
// CEP:FAILURE: emits type_no_inference when the annotation is missing.
// CEP:ASSUMES: initializers are checked in declaration order; forward references are rejected by name resolution.
// CEP:COST: O(1) plus initializer checking.
// CEP:ID: SEMA-213
// CEP:EVIDENCE: global value tests.
auto register_global_value(TypeCheckState& state, const ast::VarDecl& decl) noexcept -> void {
    add_module_name(state, decl.name_id, decl.range);
    if (builtin::is_reserved_name(decl.name_id)) {
        emit_diag(state, core::DiagId::parse_reserved_construct, decl.range);
    }
    if (decl.declared_type == nullptr) {
        emit_diag(state, core::DiagId::type_no_inference, decl.range);
        return;
    }
    ValueInfo info{};
    info.name_id = decl.name_id;
    info.type = canonical_type(state, *decl.declared_type);
    info.is_mut = decl.is_mut;
    // VarDecl carries no visibility form in 0.1 (the parser drops it), so
    // globals stay file-local: cross-file references to globals report
    // name_visibility pending the TTH-002-OQ-001 visibility freeze.
    info.visibility = kVisibilityPrivate;
    info.module_depth = state.module_depth;
    info.file_id = state.current_file_id;
    state.globals.push_back(info);
    if (decl.initializer != nullptr) {
        const Type* initializer_type = check_expression(state, *decl.initializer, info.type);
        check_assignable(state, info.type, initializer_type, decl.initializer->range);
    }
}

// CEP:WHAT: Verifies explicit generic call arguments against each parameter's declared trait bounds.
// CEP:WHY: Unsatisfied bounds must fail at the call site even without monomorphization (TTH-003-OQ-009).
// CEP:STATUS: complete
// CEP:FAILURE: returns false when any bound lacks a matching impl; caller emits the diagnostic.
// CEP:ASSUMES: arguments are canonical; declaration tables are populated.
// CEP:COST: O(params x bounds x impls).
// CEP:ID: SEMA-214
// CEP:EVIDENCE: bounds tests.
auto bounds_satisfied(TypeCheckState& state, const ast::FnDecl& decl, Type* const* arguments,
                      std::uint32_t argument_count) noexcept -> bool {
    std::uint32_t type_param_index = 0U;
    for (std::uint32_t index = 0U; index < decl.generic_count; index += 1U) {
        const ast::GenericParam* param = decl.generics[index];
        if (param == nullptr || param->is_const || builtin::is_lifetime_id(param->name_id)) {
            continue;
        }
        if (type_param_index >= argument_count || arguments[type_param_index] == nullptr) {
            return param->bound_count == 0U;
        }
        const Type* argument = arguments[type_param_index];
        type_param_index += 1U;
        if (argument->kind == TypeKind::generic_param || param->bound_count == 0U) {
            continue;
        }
        for (std::uint32_t bound = 0U; bound < param->bound_count; bound += 1U) {
            const ast::TypeExpr* bound_expr = param->bounds != nullptr ? param->bounds[bound] : nullptr;
            if (bound_expr == nullptr) {
                continue;
            }
            bool satisfied = false;
            for (const ImplInfo& impl : state.impls) {
                if (impl.has_trait && impl.trait_name_id == bound_expr->name_id
                    && type_equivalent(impl.target, argument)) {
                    satisfied = true;
                }
            }
            if (!satisfied) {
                return false;
            }
        }
    }
    return true;
}

// CEP:WHAT: Requires an unsafe fn declaration to carry at least one contract clause.
// CEP:WHY: TTH-010 unsafe contracts are mandatory documentation of caller obligations.
// CEP:STATUS: complete
// CEP:FAILURE: emits unsafe_missing_contract.
// CEP:COST: O(1).
// CEP:EVIDENCE: unsafe contract tests.
auto check_unsafe_fn_contract(TypeCheckState& state, const ast::FnDecl& decl) noexcept -> void {
    if (decl.contract_count == 0U) {
        emit_diag(state, core::DiagId::unsafe_missing_contract, decl.range);
    }
}

// CEP:WHAT: Rejects impl methods whose effect or authority masks exceed the trait method's declared masks.
// CEP:WHY: Implementations narrow effects; widening breaks the caller's effect reasoning (TTH-007).
// CEP:STATUS: complete
// CEP:FAILURE: emits effect_missing for effect widening and effect_authority for authority widening.
// CEP:ASSUMES: the trait is registered; methods are matched by name id.
// CEP:COST: O(impl methods x trait methods).
// CEP:ID: SEMA-215
// CEP:EVIDENCE: effect lattice tests.
auto check_impl_effect_narrowing(TypeCheckState& state, const ast::ImplDecl& decl) noexcept -> void {
    const TraitInfo* trait = trait_by_name(state, decl.trait_name_id);
    if (trait == nullptr) {
        return;
    }
    for (std::uint32_t index = 0U; index < decl.method_count; index += 1U) {
        const ast::FnDecl* method = decl.methods[index];
        if (method == nullptr) {
            continue;
        }
        for (const ast::FnDecl* contract : trait->methods) {
            if (contract == nullptr || contract->name_id != method->name_id) {
                continue;
            }
            const std::uint32_t declared = method->effects_mask & 0x7FU;
            const std::uint32_t allowed = contract->effects_mask & 0x7FU;
            if ((declared & ~allowed) != 0U) {
                emit_diag(state, core::DiagId::effect_missing, method->range);
            }
            if (((method->unsafe_authorities_mask & builtin::kKnownEffectMask)
                 & ~(contract->unsafe_authorities_mask & builtin::kKnownEffectMask)) != 0U) {
                emit_diag(state, core::DiagId::effect_authority, method->range);
            }
        }
    }
}

// CEP:WHAT: Rejects io or block effects on operator-trait implementations.
// CEP:WHY: Operator syntax must stay effect-transparent for callers (TTH-015-OQ-017).
// CEP:STATUS: complete
// CEP:FAILURE: emits effect_operator_restriction.
// CEP:ASSUMES: the impl targets one of the operator trait spellings.
// CEP:COST: O(impl methods).
// CEP:ID: SEMA-216
// CEP:EVIDENCE: operator restriction tests.
auto check_operator_effect_restriction(TypeCheckState& state, const ast::ImplDecl& decl) noexcept -> void {
    const bool is_operator = (decl.trait_name_id >= builtin::kTraitAdd && decl.trait_name_id <= builtin::kTraitShr)
        || decl.trait_name_id == builtin::kTraitNeg || decl.trait_name_id == builtin::kTraitNot
        || decl.trait_name_id == builtin::kTraitEq || decl.trait_name_id == builtin::kTraitOrd
        || decl.trait_name_id == builtin::kTraitIndex || decl.trait_name_id == builtin::kTraitDeref;
    if (!is_operator) {
        return;
    }
    for (std::uint32_t index = 0U; index < decl.method_count; index += 1U) {
        const ast::FnDecl* method = decl.methods[index];
        if (method == nullptr) {
            continue;
        }
        const std::uint32_t mask = method->effects_mask & builtin::kKnownEffectMask;
        if ((mask & (effect_bit(Effect::io) | effect_bit(Effect::block))) != 0U) {
            emit_diag(state, core::DiagId::effect_operator_restriction, method->range);
        }
    }
}

}
