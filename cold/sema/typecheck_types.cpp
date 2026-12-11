// CEP:FILE: cold/sema/typecheck_types.cpp
// CEP:WHAT: Canonical type machinery: diagnostics funnel, declaration-table lookups, canonical type construction with pointer-identity dedup, equivalence, copy and assignment rules, explicit conversion rules, and the result-like shape query (TTH-003, TTH-015).
// CEP:WHY: Nominal identity is pointer equality; every type rule that does not register a declaration is validated here before bodies are checked. Declaration registration and visibility live in typecheck_decl.cpp.
// CEP:CLASS: CEP-1
// CEP:STATUS: complete
// CEP:FAILURE: emits type_*/name_*/parse_reserved_construct diagnostics through the state sink; arena exhaustion degrades to the error type.
// CEP:ASSUMES: the AST comes from the parser without fatal errors; canonical types live in the caller's arena and are deduplicated against state.canonical_types; registration completed before canonicalization.
// CEP:COST: O(AST nodes) per pass; canonical dedup is a bounded linear scan per new type; lookups are linear in their declaration table.
// CEP:EVIDENCE: unit tests tests/unit/sema/typecheck_test.cpp.

#include "tether/sema/typecheck.hpp"
#include "tether/sema/typecheck_internal.hpp"

#include "tether/core/limits.hpp"
#include "tether/sema/names.hpp"

namespace tether::sema {

namespace {

// Stage ranges of the DiagId enumeration (core/diag.hpp); emit_diag assigns stages by range.
constexpr std::uint32_t k_first_name_diag_id = 3001U;    // DiagId::name_undefined
constexpr std::uint32_t k_last_name_diag_id = 3010U;     // DiagId::module_duplicate_import
constexpr std::uint32_t k_first_effect_diag_id = 6001U;  // DiagId::effect_missing
constexpr std::uint32_t k_last_effect_diag_id = 6003U;   // DiagId::effect_operator_restriction
constexpr std::uint32_t k_first_unsafe_diag_id = 8001U;  // DiagId::unsafe_outside_block
constexpr std::uint32_t k_last_unsafe_diag_id = 8003U;   // DiagId::unsafe_wrong_authority
constexpr std::uint32_t k_first_parse_diag_id = 2001U;   // DiagId::parse_missing_type_annotation
constexpr std::uint32_t k_last_parse_diag_id = 2016U;    // DiagId::parse_nested_limit

// The `?` unwrap shape: exactly two variants, one carrying the unwrapped payload (TTH-015).
constexpr std::uint32_t k_result_variant_count = 2U;

}

// CEP:WHAT: Emits one diagnostic through the state sink and increments the error counter for errors.
// CEP:WHY: Every stage funnels findings through one place so counting stays exact.
// CEP:STATUS: complete
// CEP:FAILURE: none; unknown ids keep the types stage.
// CEP:ASSUMES: the sink is non-null and accepts every diagnostic id of core/diag.hpp.
// CEP:COST: O(1) plus the sink's bounded insert.
// CEP:ID: SEMA-201
// CEP:EVIDENCE: every sema unit test asserts emitted ids.
auto emit_diag(TypeCheckState& state, core::DiagId id, const core::SourceRange& range) noexcept -> void {
    core::Diagnostic diagnostic{};
    diagnostic.id = id;
    diagnostic.range = range;
    diagnostic.stage = core::Stage::types;
    if (id == core::DiagId::shadowing || id == core::DiagId::unused_owned_value
        || id == core::DiagId::match_not_exhaustive || id == core::DiagId::match_unreachable_arm
        || id == core::DiagId::match_mixed_binding_modes || id == core::DiagId::loop_missing_break_value) {
        diagnostic.stage = core::Stage::match;
    } else if (static_cast<std::uint32_t>(id) >= k_first_name_diag_id
               && static_cast<std::uint32_t>(id) <= k_last_name_diag_id) {
        diagnostic.stage = core::Stage::name;
    } else if (static_cast<std::uint32_t>(id) >= k_first_effect_diag_id
               && static_cast<std::uint32_t>(id) <= k_last_effect_diag_id) {
        diagnostic.stage = core::Stage::effects;
    } else if (static_cast<std::uint32_t>(id) >= k_first_unsafe_diag_id
               && static_cast<std::uint32_t>(id) <= k_last_unsafe_diag_id) {
        diagnostic.stage = core::Stage::effects;
    } else if (static_cast<std::uint32_t>(id) >= k_first_parse_diag_id
               && static_cast<std::uint32_t>(id) <= k_last_parse_diag_id) {
        diagnostic.stage = core::Stage::parse;
    }
    if (diagnostic.severity == core::Severity::error) {
        state.errors += 1U;
    }
    state.sink->emit(diagnostic);
}

// CEP:WHAT: Table lookups by declared name for structs, enums, unions, and traits.
// CEP:WHY: Nominal resolution, match coverage, and impl checks all need the declaration records.
// CEP:STATUS: complete
// CEP:FAILURE: none; each returns null when absent.
// CEP:ASSUMES: table entries were registered in phase one with unique name ids.
// CEP:COST: linear scans bounded by module size.
// CEP:EVIDENCE: nominal typing and match tests.
auto struct_by_name(TypeCheckState& state, std::uint32_t name_id) noexcept -> StructInfo* {
    for (StructInfo& info : state.structs) {
        if (info.name_id == name_id) {
            return &info;
        }
    }
    return nullptr;
}

// CEP:WHAT: Finds the enum declaration record by name id.
// CEP:WHY: Match coverage, discriminant reads, and result-like queries need the variant table.
// CEP:STATUS: complete
// CEP:FAILURE: none; returns null when the name is not a declared enum.
// CEP:ASSUMES: table entries were registered in phase one with unique name ids.
// CEP:COST: linear scan bounded by module size.
// CEP:EVIDENCE: match and question-propagation tests.
auto enum_by_name(TypeCheckState& state, std::uint32_t name_id) noexcept -> EnumInfo* {
    for (EnumInfo& info : state.enums) {
        if (info.name_id == name_id) {
            return &info;
        }
    }
    return nullptr;
}

// CEP:WHAT: Finds the union declaration record by name id.
// CEP:WHY: Union field reads resolve through the overlapping field table after unsafe authorization.
// CEP:STATUS: complete
// CEP:FAILURE: none; returns null when the name is not a declared union.
// CEP:ASSUMES: table entries were registered in phase one with unique name ids.
// CEP:COST: linear scan bounded by module size.
// CEP:EVIDENCE: union field access tests.
auto union_by_name(TypeCheckState& state, std::uint32_t name_id) noexcept -> UnionInfo* {
    for (UnionInfo& info : state.unions) {
        if (info.name_id == name_id) {
            return &info;
        }
    }
    return nullptr;
}

// CEP:WHAT: Finds the trait declaration record by name id.
// CEP:WHY: Trait-object method dispatch and impl narrowing resolve through the trait method table.
// CEP:STATUS: complete
// CEP:FAILURE: none; returns null when the name is not a declared trait.
// CEP:ASSUMES: table entries were registered in phase one with unique name ids.
// CEP:COST: linear scan bounded by module size.
// CEP:EVIDENCE: trait-object and impl narrowing tests.
auto trait_by_name(TypeCheckState& state, std::uint32_t name_id) noexcept -> TraitInfo* {
    for (TraitInfo& info : state.traits) {
        if (info.name_id == name_id) {
            return &info;
        }
    }
    return nullptr;
}

// CEP:WHAT: Resolves a type name to its canonical nominal or primitive form.
// CEP:WHY: Struct literals and aggregate construction need the declared type object before field checking.
// CEP:STATUS: complete
// CEP:FAILURE: returns null for names that resolve to no type; the caller reports the diagnostic with its own range.
// CEP:ASSUMES: declaration registration preceded the lookup; generic instantiations carry explicit arguments.
// CEP:COST: linear scans bounded by module size plus one pool scan per new type.
// CEP:ID: SEMA-203
// CEP:EVIDENCE: struct-literal and aggregate tests.
auto type_by_name(TypeCheckState& state, std::uint32_t name_id) noexcept -> Type* {
    const TypeKind primitive = builtin::primitive_kind_for(name_id);
    if (primitive != TypeKind::error) {
        return primitive_scalar(state, primitive);
    }
    if (name_id == builtin::kTypeRawPtr) {
        Type ptr{};
        ptr.kind = TypeKind::raw_ptr;
        ptr.name_id = name_id;
        return canonical_single(state, ptr);
    }
    for (const GenericParamInfo& param : state.generic_params) {
        if (param.name_id != name_id) {
            continue;
        }
        Type param_type{};
        param_type.kind = param.is_const ? TypeKind::const_param : TypeKind::generic_param;
        param_type.name_id = name_id;
        return canonical_single(state, param_type);
    }
    if (name_id == builtin::kTypeSelf && state.current_impl_target != nullptr) {
        return state.current_impl_target;
    }
    if (const StructInfo* info = struct_by_name(state, name_id)) {
        Type value{};
        value.kind = TypeKind::struct_;
        value.name_id = name_id;
        value.decl_index = kDeclTagStruct | static_cast<std::uint32_t>(info - state.structs.data());
        return canonical_composite(state, value, nullptr, 0U);
    }
    if (const EnumInfo* info = enum_by_name(state, name_id)) {
        Type value{};
        value.kind = TypeKind::enum_;
        value.name_id = name_id;
        value.decl_index = kDeclTagEnum | static_cast<std::uint32_t>(info - state.enums.data());
        return canonical_composite(state, value, nullptr, 0U);
    }
    if (const UnionInfo* info = union_by_name(state, name_id)) {
        Type value{};
        value.kind = TypeKind::union_;
        value.name_id = name_id;
        value.decl_index = kDeclTagUnion | static_cast<std::uint32_t>(info - state.unions.data());
        return canonical_composite(state, value, nullptr, 0U);
    }
    for (const AliasInfo& alias : state.aliases) {
        if (alias.name_id == name_id) {
            return alias.target;
        }
    }
    return nullptr;
}

// CEP:WHAT: Resolves a tagged decl index to its enum record.
// CEP:WHY: Match coverage and `?` unwrapping need the variant list of the scrutinee type.
// CEP:STATUS: complete
// CEP:FAILURE: returns null for foreign tags or out-of-range indices.
// CEP:ASSUMES: decl_index tags were produced by the registration pass with kDeclTagEnum.
// CEP:COST: O(1) indexed access.
// CEP:EVIDENCE: match exhaustiveness tests.
auto enum_by_decl_index(TypeCheckState& state, std::uint32_t decl_index) noexcept -> EnumInfo* {
    if ((decl_index & kDeclTagMask) != kDeclTagEnum) {
        return nullptr;
    }
    const std::uint32_t index = decl_index & kDeclIndexMask;
    return index < state.enums.size() ? &state.enums[index] : nullptr;
}

// CEP:WHAT: Reads the effects mask carried by a fn-pointer canonical type.
// CEP:WHY: types.hpp has no dedicated effects field, so fn types encode the mask in const_value.
// CEP:STATUS: complete
// CEP:FAILURE: none; non-fn types yield zero.
// CEP:ASSUMES: const_value carries the effects mask only for TypeKind::fn_ptr types.
// CEP:COST: O(1).
// CEP:EVIDENCE: fn-pointer typing tests.
auto fn_type_effects(const Type* type) noexcept -> std::uint32_t {
    if (type == nullptr || type->kind != TypeKind::fn_ptr) {
        return 0U;
    }
    return static_cast<std::uint32_t>(type->const_value) & builtin::kKnownEffectMask;
}

// CEP:WHAT: Compares two canonical types for identity-level equivalence.
// CEP:WHY: Canonical dedup makes equal types pointer-identical; the structural walk covers pre-dedup assembly.
// CEP:STATUS: complete
// CEP:FAILURE: none.
// CEP:ASSUMES: nominal identity is the declared name id, never the field list.
// CEP:COST: O(type size) recursion bounded by the parse depth limit.
// CEP:ID: SEMA-204
// CEP:EVIDENCE: nominal-typing and tuple-equivalence tests.
auto type_equivalent(const Type* left, const Type* right) noexcept -> bool {
    if (left == right) {
        return true;
    }
    if (left == nullptr || right == nullptr) {
        return false;
    }
    if (left->kind != right->kind || left->name_id != right->name_id || left->is_mut != right->is_mut
        || left->lifetime_id != right->lifetime_id || left->decl_index != right->decl_index
        || left->array_length != right->array_length || left->const_value != right->const_value) {
        return false;
    }
    if (left->kind == TypeKind::struct_ || left->kind == TypeKind::enum_ || left->kind == TypeKind::union_
        || left->kind == TypeKind::generic_param || left->kind == TypeKind::const_param) {
        return true;
    }
    if ((left->element == nullptr) != (right->element == nullptr)) {
        return false;
    }
    if (left->element != nullptr && !type_equivalent(left->element, right->element)) {
        return false;
    }
    if (left->arg_count != right->arg_count) {
        return false;
    }
    for (std::uint32_t index = 0U; index < left->arg_count; index += 1U) {
        if (!type_equivalent(left->args[index], right->args[index])) {
            return false;
        }
    }
    return true;
}

// CEP:WHAT: Allocates a canonical type in the arena and registers it for dedup.
// CEP:WHY: Pointer identity of types is the equivalence contract of the whole checker.
// CEP:STATUS: complete
// CEP:FAILURE: returns the error type on arena exhaustion.
// CEP:ASSUMES: the candidate is fully populated; single types carry no argument list.
// CEP:COST: one bump allocation plus one bounded vector push.
// CEP:EVIDENCE: canonical dedup tests.
auto canonical_single(TypeCheckState& state, Type candidate) noexcept -> Type* {
    for (Type* existing : state.canonical_types) {
        if (existing != nullptr && type_equivalent(existing, &candidate)) {
            return existing;
        }
    }
    Type* stored = state.arena->make<Type>();
    if (stored == nullptr) {
        return state.error_type;
    }
    *stored = candidate;
    state.canonical_types.push_back(stored);
    return stored;
}

// CEP:WHAT: Deduplicates a composite type against the canonical pool and interns it with an owned argument list.
// CEP:WHY: Composite types must reuse the exact Type pointer of an equal existing type so identity checks hold.
// CEP:STATUS: complete
// CEP:FAILURE: arena exhaustion degrades to the error type.
// CEP:ASSUMES: argument types were already canonicalized.
// CEP:COST: O(pool) scan per new composite; bounded by the instantiation budget.
// CEP:ID: SEMA-205
// CEP:EVIDENCE: tuple and array identity tests.
auto canonical_composite(TypeCheckState& state, Type candidate, Type* const* arguments,
                         std::uint32_t argument_count) noexcept -> Type* {
    for (Type* existing : state.canonical_types) {
        if (existing == nullptr || existing->kind != candidate.kind || existing->arg_count != argument_count) {
            continue;
        }
        bool same = existing->name_id == candidate.name_id && existing->decl_index == candidate.decl_index
            && existing->array_length == candidate.array_length && existing->const_value == candidate.const_value
            && ((existing->element == nullptr) == (candidate.element == nullptr))
            && (existing->element == nullptr || type_equivalent(existing->element, candidate.element));
        for (std::uint32_t index = 0U; same && index < argument_count; index += 1U) {
            same = type_equivalent(existing->args[index], arguments[index]);
        }
        if (same) {
            return existing;
        }
    }
    Type* stored = state.arena->make<Type>();
    if (stored == nullptr) {
        return state.error_type;
    }
    *stored = candidate;
    stored->args = nullptr;
    stored->arg_count = argument_count;
    if (argument_count != 0U) {
        Type** slots = static_cast<Type**>(state.arena->allocate(
            static_cast<std::size_t>(argument_count) * sizeof(Type*), alignof(Type*)));
        if (slots == nullptr) {
            return state.error_type;
        }
        for (std::uint32_t index = 0U; index < argument_count; index += 1U) {
            slots[index] = arguments[index];
        }
        stored->args = slots;
    }
    state.canonical_types.push_back(stored);
    return stored;
}

// CEP:WHAT: Emits type_mismatch and yields the error type.
// CEP:WHY: Shape violations recur across every expression form; one funnel keeps the diagnostic id exact.
// CEP:STATUS: complete
// CEP:FAILURE: none.
// CEP:ASSUMES: the caller reports the offending source range; state.error_type is non-null.
// CEP:COST: O(1).
// CEP:EVIDENCE: shape tests across the suite.
auto mismatch_diag(TypeCheckState& state, const core::SourceRange& range) noexcept -> Type* {
    emit_diag(state, core::DiagId::type_mismatch, range);
    return state.error_type;
}

namespace {

// CEP:WHAT: Maps a scalar TypeKind to its builtin interner vocabulary id.
// CEP:WHY: Canonical primitive types must carry their vocabulary name id so lowering can resolve literal kinds.
// CEP:STATUS: complete
// CEP:FAILURE: none; non-scalar kinds yield zero.
// CEP:COST: O(1).
// CEP:EVIDENCE: literal typing tests.
auto primitive_name_for_kind(TypeKind kind) noexcept -> std::uint32_t {
    switch (kind) {
    case TypeKind::u8: return builtin::kTypeU8;
    case TypeKind::u16: return builtin::kTypeU16;
    case TypeKind::u32: return builtin::kTypeU32;
    case TypeKind::u64: return builtin::kTypeU64;
    case TypeKind::usize: return builtin::kTypeUsize;
    case TypeKind::i8: return builtin::kTypeI8;
    case TypeKind::i16: return builtin::kTypeI16;
    case TypeKind::i32: return builtin::kTypeI32;
    case TypeKind::i64: return builtin::kTypeI64;
    case TypeKind::isize: return builtin::kTypeIsize;
    case TypeKind::f32: return builtin::kTypeF32;
    case TypeKind::f64: return builtin::kTypeF64;
    case TypeKind::bool_: return builtin::kTypeBool;
    case TypeKind::char_: return builtin::kTypeChar;
    default: return 0U;
    }
}

}

// CEP:WHAT: Builds or reuses the canonical primitive type for a scalar kind with its vocabulary name id.
// CEP:WHY: Literal typing and intrinsic results share one primitive factory so lowering can map kinds back to names.
// CEP:STATUS: complete
// CEP:FAILURE: returns the error type on arena exhaustion.
// CEP:ASSUMES: kind is a scalar TypeKind; non-scalar kinds yield the null name id.
// CEP:COST: one bounded pool scan per new kind.
// CEP:ID: SEMA-206
// CEP:EVIDENCE: literal typing tests.
auto primitive_scalar(TypeCheckState& state, TypeKind kind) noexcept -> Type* {
    const std::uint32_t name = primitive_name_for_kind(kind);
    for (Type* existing : state.canonical_types) {
        if (existing != nullptr && existing->kind == kind && existing->name_id == name
            && existing->element == nullptr && existing->arg_count == 0U) {
            return existing;
        }
    }
    Type* stored = state.arena->make<Type>();
    if (stored == nullptr) {
        return state.error_type;
    }
    stored->kind = kind;
    stored->name_id = name;
    state.canonical_types.push_back(stored);
    return stored;
}

// CEP:WHAT: Counts one generic instantiation against the bounded budget.
// CEP:WHY: TTH-014-OQ-052 bounds monomorphization pressure deterministically.
// CEP:STATUS: complete
// CEP:FAILURE: emits driver_capacity_exceeded once when core::k_max_instantiations is exceeded.
// CEP:ASSUMES: core::k_max_instantiations bounds the per-check budget.
// CEP:COST: O(1).
// CEP:EVIDENCE: instantiation budget tests.
auto count_instantiation(TypeCheckState& state) noexcept -> void {
    state.instantiations += 1U;
    if (state.instantiations > core::k_max_instantiations && !state.capacity_reported) {
        state.capacity_reported = true;
        emit_diag(state, core::DiagId::driver_capacity_exceeded, core::SourceRange{});
    }
}

namespace {

// CEP:WHAT: Evaluates an array-size expression that must be an integer literal.
// CEP:WHY: Array lengths are compile-time constants; no-inference means only literal sizes are accepted.
// CEP:STATUS: complete
// CEP:FAILURE: emits type_mismatch for non-literal sizes.
// CEP:COST: O(1).
// CEP:EVIDENCE: array typing tests.
auto array_size_value(TypeCheckState& state, const ast::TypeExpr& expr) noexcept -> std::uint64_t {
    if (expr.const_value != 0U) {
        return expr.const_value;
    }
    if (expr.size_expr == nullptr) {
        return 0U;
    }
    const std::uint32_t base = builtin::literal_base(expr.size_expr->literal_kind);
    if (base == builtin::kLiteralBaseInteger
        || (expr.size_expr->literal_kind != 0U && expr.size_expr->literal_kind < builtin::kLiteralKindShift)) {
        return expr.size_expr->integer_value;
    }
    emit_diag(state, core::DiagId::type_mismatch, expr.size_expr->range);
    return 0U;
}

// CEP:WHAT: Canonicalizes up to k_max_generic_depth generic argument expressions.
// CEP:WHY: Nominal instantiations and fn types share one bounded argument canonicalization loop.
// CEP:STATUS: complete
// CEP:FAILURE: missing arguments yield the error type.
// CEP:COST: O(arguments).
// CEP:EVIDENCE: generic instantiation tests.
auto canonical_arg_list(TypeCheckState& state, const ast::TypeExpr& type_expr, Type** arguments) noexcept -> std::uint32_t {
    const std::uint32_t count = type_expr.arg_count > core::k_max_generic_depth
        ? core::k_max_generic_depth : type_expr.arg_count;
    for (std::uint32_t index = 0U; index < count; index += 1U) {
        arguments[index] = type_expr.args[index] != nullptr
            ? canonical_type(state, *type_expr.args[index]) : state.error_type;
    }
    return count;
}

}

// CEP:WHAT: Builds the canonical Type for a type expression with pointer-identity dedup and the bounded instantiation budget.
// CEP:WHY: Every declared type must resolve to one arena object; generic instantiations are counted against core/limits.hpp.
// CEP:STATUS: complete
// CEP:FAILURE: emits type_unknown, type_generic_argument_required, and type_mismatch.
// CEP:ASSUMES: declaration registration preceded canonicalization so nominal lookups resolve.
// CEP:COST: O(type nodes) with one bounded pool scan per node.
// CEP:EVIDENCE: canonical-type unit tests.
// CEP:ID: SEMA-200
auto canonical_type(TypeCheckState& state, const ast::TypeExpr& type_expr) noexcept -> Type* {
    Type* arguments[core::k_max_generic_depth]{};
    switch (type_expr.kind) {
    case ast::NodeKind::type_unit:
        return state.unit_type;
    case ast::NodeKind::type_never:
        return canonical_single(state, Type{TypeKind::never});
    case ast::NodeKind::type_error:
        return state.error_type;
    case ast::NodeKind::type_ref: {
        Type ref{};
        ref.kind = type_expr.is_mut ? TypeKind::ref_mut : TypeKind::ref_shared;
        ref.is_mut = type_expr.is_mut;
        ref.lifetime_id = type_expr.lifetime_id;
        ref.element = type_expr.element != nullptr ? canonical_type(state, *type_expr.element) : state.error_type;
        return canonical_single(state, ref);
    }
    case ast::NodeKind::type_ptr: {
        Type ptr{};
        ptr.kind = TypeKind::raw_ptr;
        ptr.element = type_expr.element != nullptr ? canonical_type(state, *type_expr.element) : state.error_type;
        return canonical_single(state, ptr);
    }
    case ast::NodeKind::type_slice: {
        Type slice{};
        slice.kind = TypeKind::slice;
        slice.element = type_expr.element != nullptr ? canonical_type(state, *type_expr.element) : state.error_type;
        return canonical_single(state, slice);
    }
    case ast::NodeKind::type_array: {
        Type array{};
        array.kind = TypeKind::array;
        array.element = type_expr.element != nullptr ? canonical_type(state, *type_expr.element) : state.error_type;
        array.array_length = array_size_value(state, type_expr);
        return canonical_single(state, array);
    }
    case ast::NodeKind::type_tuple: {
        const std::uint32_t count = canonical_arg_list(state, type_expr, arguments);
        return canonical_composite(state, Type{TypeKind::tuple}, arguments, count);
    }
    case ast::NodeKind::type_fn_ptr: {
        const std::uint32_t count = canonical_arg_list(state, type_expr, arguments);
        Type fn{};
        fn.kind = TypeKind::fn_ptr;
        fn.const_value = type_expr.effects_mask & builtin::kKnownEffectMask;
        fn.element = type_expr.element != nullptr ? canonical_type(state, *type_expr.element) : state.unit_type;
        return canonical_composite(state, fn, arguments, count);
    }
    case ast::NodeKind::type_path:
    case ast::NodeKind::type_generic: {
        const std::uint32_t name = type_expr.name_id;
        const TypeKind primitive = builtin::primitive_kind_for(name);
        if (primitive != TypeKind::error) {
            return primitive_scalar(state, primitive);
        }
        if (name == builtin::kTypeRawPtr) {
            const std::uint32_t pointee_count = canonical_arg_list(state, type_expr, arguments);
            Type ptr{};
            ptr.kind = TypeKind::raw_ptr;
            ptr.name_id = name;
            ptr.element = pointee_count != 0U ? arguments[0] : nullptr;
            return canonical_single(state, ptr);
        }
        for (const GenericParamInfo& param : state.generic_params) {
            if (param.name_id != name) {
                continue;
            }
            Type param_type{};
            param_type.kind = param.is_const ? TypeKind::const_param : TypeKind::generic_param;
            param_type.name_id = name;
            return canonical_single(state, param_type);
        }
        if (name == builtin::kTypeSelf && state.current_impl_target != nullptr) {
            return state.current_impl_target;
        }
        const std::uint32_t count = canonical_arg_list(state, type_expr, arguments);
        const auto nominal = [&](TypeKind kind, std::uint32_t decl_index) {
            Type value{};
            value.kind = kind;
            value.name_id = name;
            value.decl_index = decl_index;
            return canonical_composite(state, value, arguments, count);
        };
        if (const StructInfo* info = struct_by_name(state, name)) {
            check_visible(state, info->visibility, info->module_depth, type_expr.range);
            check_cross_file_access(state, info->file_id, info->visibility, type_expr.range);
            if (info->generic_count > 0U && count == 0U) {
                emit_diag(state, core::DiagId::type_generic_argument_required, type_expr.range);
                return state.error_type;
            }
            if (count != 0U) {
                count_instantiation(state);
            }
            return nominal(TypeKind::struct_,
                           kDeclTagStruct | static_cast<std::uint32_t>(info - state.structs.data()));
        }
        if (const EnumInfo* info = enum_by_name(state, name)) {
            check_visible(state, info->visibility, info->module_depth, type_expr.range);
            check_cross_file_access(state, info->file_id, info->visibility, type_expr.range);
            if (info->generic_count > 0U && count == 0U) {
                emit_diag(state, core::DiagId::type_generic_argument_required, type_expr.range);
                return state.error_type;
            }
            if (count != 0U) {
                count_instantiation(state);
            }
            return nominal(TypeKind::enum_, kDeclTagEnum | static_cast<std::uint32_t>(info - state.enums.data()));
        }
        if (const UnionInfo* info = union_by_name(state, name)) {
            check_visible(state, info->visibility, info->module_depth, type_expr.range);
            check_cross_file_access(state, info->file_id, info->visibility, type_expr.range);
            return nominal(TypeKind::union_,
                           kDeclTagUnion | static_cast<std::uint32_t>(info - state.unions.data()));
        }
        for (const AliasInfo& alias : state.aliases) {
            if (alias.name_id == name) {
                check_visible(state, alias.visibility, alias.module_depth, type_expr.range);
                check_cross_file_access(state, alias.file_id, alias.visibility, type_expr.range);
                return alias.target != nullptr ? alias.target : state.error_type;
            }
        }
        emit_diag(state, core::DiagId::type_unknown, type_expr.range);
        return state.error_type;
    }
    default:
        return state.error_type;
    }
}

// CEP:WHAT: Reports whether a copy obligation is dischargeable for a type.
// CEP:WHY: copy(x) and copy-captures require trivially-copyable or #[derive(Copy)] types.
// CEP:STATUS: complete
// CEP:FAILURE: none; unknown and error types copy freely to suppress cascades.
// CEP:ASSUMES: declaration tables are populated.
// CEP:COST: O(type size) recursion.
// CEP:ID: SEMA-207
// CEP:EVIDENCE: copy tests.
auto is_copy_type(TypeCheckState& state, const Type* type) noexcept -> bool {
    if (type == nullptr || type->kind == TypeKind::error || is_trivially_copyable(type->kind)) {
        return true;
    }
    switch (type->kind) {
    case TypeKind::tuple:
        for (std::uint32_t index = 0U; index < type->arg_count; index += 1U) {
            if (!is_copy_type(state, type->args[index])) {
                return false;
            }
        }
        return true;
    case TypeKind::array:
        return is_copy_type(state, type->element);
    case TypeKind::struct_: {
        const StructInfo* info = struct_by_name(state, type->name_id);
        return info != nullptr && info->is_copy;
    }
    case TypeKind::enum_: {
        const EnumInfo* info = enum_by_name(state, type->name_id);
        if (info == nullptr) {
            return false;
        }
        for (const EnumVariantInfo& variant : info->variants) {
            if (!variant.payload_types.empty()) {
                return false;
            }
        }
        return true;
    }
    default:
        return false;
    }
}

// CEP:WHAT: Rejects assignments that would require an implicit conversion or a nominal substitution.
// CEP:WHY: Tether performs no implicit numeric conversion and no structural substitution between distinct nominals.
// CEP:STATUS: complete
// CEP:FAILURE: emits type_implicit_conversion for numeric mismatches and type_mismatch otherwise.
// CEP:ASSUMES: null-pointer sources only flow into raw-pointer targets.
// CEP:COST: O(1) plus equivalence walk.
// CEP:ID: SEMA-208
// CEP:EVIDENCE: assignment and nominal-substitution tests.
auto check_assignable(TypeCheckState& state, const Type* target, const Type* source,
                      const core::SourceRange& range) noexcept -> void {
    if (target == nullptr || source == nullptr || target->kind == TypeKind::error
        || source->kind == TypeKind::error || source->kind == TypeKind::never
        || type_equivalent(target, source)) {
        return;
    }
    if (source->kind == TypeKind::raw_ptr && source->element == nullptr
        && target->kind == TypeKind::raw_ptr) {
        return;
    }
    if ((is_integer(target->kind) || is_floating(target->kind))
        && (is_integer(source->kind) || is_floating(source->kind))) {
        emit_diag(state, core::DiagId::type_implicit_conversion, range);
        return;
    }
    emit_diag(state, core::DiagId::type_mismatch, range);
}

// CEP:WHAT: Maps a conversion method id to its TTH-015 conversion kind.
// CEP:WHY: Method dispatch needs one deterministic vocabulary mapping.
// CEP:STATUS: complete
// CEP:FAILURE: none; unknown ids map to none.
// CEP:ASSUMES: name ids come from the names.hpp conversion-method vocabulary.
// CEP:COST: O(1).
// CEP:EVIDENCE: conversion tests.
auto conversion_kind_for(std::uint32_t name_id) noexcept -> ConversionKind {
    switch (name_id) {
    case builtin::kMethodFrom: return ConversionKind::from;
    case builtin::kMethodTryFrom: return ConversionKind::try_from;
    case builtin::kMethodTruncInto: return ConversionKind::trunc_into;
    case builtin::kMethodWrapInto: return ConversionKind::wrap_into;
    case builtin::kMethodSaturateInto: return ConversionKind::saturate_into;
    case builtin::kMethodRoundInto: return ConversionKind::round_into;
    default: return ConversionKind::none;
    }
}

// CEP:WHAT: Applies the TTH-015 explicit conversion rules for one method call shape.
// CEP:WHY: from is lossless, try_from is fallible, trunc/wrap/saturate are narrowing, round is float-to-int.
// CEP:STATUS: complete
// CEP:FAILURE: emits type_mismatch for forbidden source/target combinations.
// CEP:ASSUMES: both operands are canonical scalar types.
// CEP:COST: O(1).
// CEP:EVIDENCE: conversion tests.
// CEP:ID: SEMA-202
auto check_conversion_method(TypeCheckState& state, ConversionKind kind, const Type* source,
                             const Type* target, const core::SourceRange& range) noexcept -> bool {
    if (source == nullptr || target == nullptr || source->kind == TypeKind::error
        || target->kind == TypeKind::error) {
        return true;
    }
    const auto width = [](const Type* type) { return static_cast<std::uint32_t>(bit_width(type->kind)); };
    const bool source_int = is_integer(source->kind);
    const bool target_int = is_integer(target->kind);
    const bool source_float = is_floating(source->kind);
    const bool target_float = is_floating(target->kind);
    bool ok = false;
    switch (kind) {
    case ConversionKind::from:
        ok = (source_int && target_int && width(target) > width(source)
              && is_signed_integer(source->kind) == is_signed_integer(target->kind))
            || (source_float && target_float && width(target) > width(source));
        break;
    case ConversionKind::try_from:
        ok = (source_int && target_int && !(source->kind == target->kind))
            || (source_float && target_float && width(target) < width(source));
        break;
    case ConversionKind::trunc_into:
    case ConversionKind::wrap_into:
        ok = source_int && target_int && width(target) <= width(source);
        break;
    case ConversionKind::saturate_into:
        ok = source_int && target_int;
        break;
    case ConversionKind::round_into:
        ok = source_float && target_int;
        break;
    default:
        ok = false;
        break;
    }
    if (!ok) {
        emit_diag(state, core::DiagId::type_mismatch, range);
    }
    return ok;
}

// CEP:WHAT: Reports whether an enum type is the two-variant unwrap shape used by `?` propagation.
// CEP:WHY: Result/Option spellings are user declarations, so `?` is typed structurally: one variant carries the unwrapped payload.
// CEP:STATUS: complete
// CEP:FAILURE: none; non-enums and wrong shapes report false.
// CEP:ASSUMES: the type was produced by canonical_type.
// CEP:COST: O(1) per variant pair.
// CEP:ID: SEMA-217
// CEP:EVIDENCE: question-propagation tests.
auto is_result_like(TypeCheckState& state, const Type* type, Type** unwrapped) noexcept -> bool {
    if (unwrapped != nullptr) {
        *unwrapped = nullptr;
    }
    if (type == nullptr || type->kind != TypeKind::enum_) {
        return false;
    }
    const EnumInfo* info = enum_by_decl_index(state, type->decl_index);
    if (info == nullptr || info->variants.size() != k_result_variant_count) {
        return false;
    }
    const EnumVariantInfo& first = info->variants[0];
    const EnumVariantInfo& second = info->variants[1];
    if (first.payload_types.size() > 1U || second.payload_types.size() > 1U) {
        return false;
    }
    if (first.payload_types.empty() && second.payload_types.empty()) {
        return false;
    }
    const auto resolve_payload = [&](const std::vector<Type*>& payloads) noexcept -> Type* {
        if (payloads.empty() || payloads[0] == nullptr) {
            return nullptr;
        }
        const Type* payload = payloads[0];
        if (payload->kind != TypeKind::generic_param && payload->kind != TypeKind::const_param) {
            return const_cast<Type*>(payload);
        }
        for (std::size_t index = 0U; index < info->generic_names.size() && index < type->arg_count; index += 1U) {
            if (info->generic_names[index] == payload->name_id) {
                return type->args[index];
            }
        }
        return state.error_type;
    };
    Type* resolved = resolve_payload(first.payload_types);
    if (resolved == nullptr) {
        resolved = resolve_payload(second.payload_types);
    }
    if (resolved == nullptr) {
        return false;
    }
    if (unwrapped != nullptr) {
        *unwrapped = resolved;
    }
    return true;
}

}

// CEP:ID: SEMA-218
