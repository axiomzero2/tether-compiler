// CEP:FILE: cold/sema/typecheck_types.cpp
// CEP:WHAT: Canonical type construction with pointer-identity dedup, declaration-table lookups, two-phase declaration registration, visibility, generic bounds, and explicit conversion rules (TTH-003, TTH-015).
// CEP:WHY: Nominal identity is pointer equality; every declared name, effect, and conversion is validated here before bodies are checked.
// CEP:CLASS: CEP-1
// CEP:STATUS: complete
// CEP:FAILURE: emits type_*/name_*/effect_*/parse_reserved_construct diagnostics through the state sink.
// CEP:ASSUMES: the AST comes from the parser without fatal errors; canonical types live in the caller's arena and are deduplicated against state.canonical_types.
// CEP:COST: O(AST nodes) per pass; canonical dedup is a bounded linear scan per new type; lookups are linear in their declaration table.
// CEP:EVIDENCE: unit tests tests/unit/sema/typecheck_test.cpp.

#include "tether/sema/typecheck.hpp"
#include "tether/sema/typecheck_internal.hpp"

#include "tether/core/limits.hpp"
#include "tether/sema/names.hpp"

namespace tether::sema {

// CEP:WHAT: Emits one diagnostic through the state sink and increments the error counter for errors.
// CEP:WHY: Every stage funnels findings through one place so counting stays exact.
// CEP:STATUS: complete
// CEP:FAILURE: none; unknown ids keep the types stage.
// CEP:COST: O(1) plus the sink's bounded insert.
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
    } else if (static_cast<std::uint32_t>(id) >= 3001U && static_cast<std::uint32_t>(id) <= 3006U) {
        diagnostic.stage = core::Stage::name;
    } else if (static_cast<std::uint32_t>(id) >= 6001U && static_cast<std::uint32_t>(id) <= 6003U) {
        diagnostic.stage = core::Stage::effects;
    } else if (static_cast<std::uint32_t>(id) >= 8001U && static_cast<std::uint32_t>(id) <= 8003U) {
        diagnostic.stage = core::Stage::effects;
    } else if (static_cast<std::uint32_t>(id) >= 2001U && static_cast<std::uint32_t>(id) <= 2016U) {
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
auto enum_by_name(TypeCheckState& state, std::uint32_t name_id) noexcept -> EnumInfo* {
    for (EnumInfo& info : state.enums) {
        if (info.name_id == name_id) {
            return &info;
        }
    }
    return nullptr;
}
auto union_by_name(TypeCheckState& state, std::uint32_t name_id) noexcept -> UnionInfo* {
    for (UnionInfo& info : state.unions) {
        if (info.name_id == name_id) {
            return &info;
        }
    }
    return nullptr;
}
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
// CEP:COST: O(1) indexed access.
// CEP:EVIDENCE: match exhaustiveness tests.
auto enum_by_decl_index(TypeCheckState& state, std::uint32_t decl_index) noexcept -> EnumInfo* {
    if ((decl_index & 0xC0000000U) != kDeclTagEnum) {
        return nullptr;
    }
    const std::uint32_t index = decl_index & kDeclIndexMask;
    return index < state.enums.size() ? &state.enums[index] : nullptr;
}

// CEP:WHAT: Reads the effects mask carried by a fn-pointer canonical type.
// CEP:WHY: types.hpp has no dedicated effects field, so fn types encode the mask in const_value.
// CEP:STATUS: complete
// CEP:FAILURE: none; non-fn types yield zero.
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
// CEP:COST: one bounded pool scan per new kind.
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
            return nominal(TypeKind::union_,
                           kDeclTagUnion | static_cast<std::uint32_t>(info - state.unions.data()));
        }
        for (const AliasInfo& alias : state.aliases) {
            if (alias.name_id == name) {
                check_visible(state, alias.visibility, alias.module_depth, type_expr.range);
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

// CEP:WHAT: Registers a module-level declaration name and rejects duplicates and compiler-vocabulary collisions.
// CEP:WHY: Duplicate declarations are ambiguous and user names must never occupy compiler-reserved ids.
// CEP:STATUS: complete
// CEP:FAILURE: emits parse_reserved_construct for reserved ids and name_duplicate for repeats.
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
        if (bound != nullptr && trait_by_name(state, bound->name_id) == nullptr) {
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
// CEP:COST: O(fields^2) duplicate detection.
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
// CEP:COST: O(methods) signature validation.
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
    if (decl.has_trait && trait_by_name(state, decl.trait_name_id) == nullptr) {
        emit_diag(state, core::DiagId::type_unknown, decl.range);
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
// CEP:COST: O(1) plus canonicalization of the target.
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
    info.visibility = kVisibilityPrivate;
    info.module_depth = state.module_depth;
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

// CEP:WHAT: Maps a conversion method id to its TTH-015 conversion kind.
// CEP:WHY: Method dispatch needs one deterministic vocabulary mapping.
// CEP:STATUS: complete
// CEP:FAILURE: none; unknown ids map to none.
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
// CEP:EVIDENCE: question-propagation tests.
auto is_result_like(TypeCheckState& state, const Type* type, Type** unwrapped) noexcept -> bool {
    if (unwrapped != nullptr) {
        *unwrapped = nullptr;
    }
    if (type == nullptr || type->kind != TypeKind::enum_) {
        return false;
    }
    const EnumInfo* info = enum_by_decl_index(state, type->decl_index);
    if (info == nullptr || info->variants.size() != 2U) {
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

// CEP:ID: SEMA-201
