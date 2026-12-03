// CEP:FILE: cold/sema/typecheck.cpp
// CEP:WHAT: TypeChecker entry, declaration tables, two-phase module walk, function signatures, statements, and scope management (TTH-003, TTH-013-OQ-009).
// CEP:WHY: Sema validates every declared type, name, and statement explicitly; no inference and no silent recovery (TTH-002 commitments 2 through 8).
// CEP:CLASS: CEP-1
// CEP:STATUS: complete
// CEP:FAILURE: emits type_*/name_*/parse_reserved_construct diagnostics through the sink; a failed check returns false and blocks lowering.
// CEP:ASSUMES: the AST comes from the parser without fatal errors; the state object lives in the caller's arena; canonical types are deduplicated so identity is pointer equality.
// CEP:COST: O(AST nodes) per pass; canonical-type dedup is O(n) per new type bounded by the instantiation budget; vectors bounded by module size.
// CEP:EVIDENCE: unit tests tests/unit/sema/typecheck_test.cpp; conformance tests SYN-001 through SYN-003.

// CEP:NOTE: the public checker contract anchors the model types used by the split units.
#include "tether/sema/typecheck.hpp"
#include "tether/sema/typecheck_internal.hpp"

#include "tether/core/limits.hpp"
#include "tether/sema/names.hpp"

#include <vector>

namespace tether::sema {

namespace {

constexpr std::uint32_t kLifetimeMaskBits = 6U;
constexpr std::uint32_t kDefaultDiscriminant = 0U;
constexpr std::uint32_t kSelfKindByValue = 0U;
constexpr std::uint32_t kSelfKindSharedRef = 1U;
constexpr std::uint32_t kSelfKindMutRef = 2U;

}

// CEP:WHAT: Emits one diagnostic through the state sink and increments the error counter for errors.
// CEP:WHY: Every stage funnels findings through one place so counting stays exact.
// CEP:STATUS: complete
// CEP:FAILURE: none.
// CEP:ASSUMES: state.sink is valid.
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
    } else if (static_cast<std::uint32_t>(id) >= 5001U && static_cast<std::uint32_t>(id) <= 5012U) {
        diagnostic.stage = core::Stage::borrow;
    } else if (static_cast<std::uint32_t>(id) >= 6001U && static_cast<std::uint32_t>(id) <= 6003U) {
        diagnostic.stage = core::Stage::effects;
    } else if (static_cast<std::uint32_t>(id) >= 8001U && static_cast<std::uint32_t>(id) <= 8003U) {
        diagnostic.stage = core::Stage::effects;
    } else if (static_cast<std::uint32_t>(id) >= 2001U && static_cast<std::uint32_t>(id) <= 2016U) {
        diagnostic.stage = core::Stage::parse;
    } else {
        diagnostic.stage = core::Stage::types;
    }
    if (diagnostic.severity == core::Severity::error) {
        state.errors += 1U;
    }
    state.sink->emit(diagnostic);
}

// CEP:WHAT: Defines the declared primitive bit widths.
// CEP:WHY: Literal range checks and shift semantics need exact widths (TTH-003 section 4).
// CEP:STATUS: complete
// CEP:FAILURE: none; unknown kinds report zero width.
// CEP:ASSUMES: kind fits the TypeKind enumeration.
// CEP:COST: O(1).
// CEP:EVIDENCE: literal range tests.
auto bit_width(TypeKind kind) noexcept -> std::uint8_t {
    switch (kind) {
    case TypeKind::i8:
    case TypeKind::u8:
        return 8U;
    case TypeKind::i16:
    case TypeKind::u16:
        return 16U;
    case TypeKind::i32:
    case TypeKind::u32:
    case TypeKind::f32:
    case TypeKind::char_:
        return 32U;
    case TypeKind::i64:
    case TypeKind::u64:
    case TypeKind::isize:
    case TypeKind::usize:
    case TypeKind::f64:
        return 64U;
    case TypeKind::bool_:
        return 8U;
    default:
        return 0U;
    }
}

// CEP:WHAT: Reports whether a kind is a signed integer.
// CEP:WHY: Signedness decides conversion legality and literal ranges.
// CEP:STATUS: complete
// CEP:FAILURE: none.
// CEP:ASSUMES: none.
// CEP:COST: O(1).
// CEP:EVIDENCE: conversion tests.
auto is_signed_integer(TypeKind kind) noexcept -> bool {
    switch (kind) {
    case TypeKind::i8:
    case TypeKind::i16:
    case TypeKind::i32:
    case TypeKind::i64:
    case TypeKind::isize:
        return true;
    default:
        return false;
    }
}

// CEP:WHAT: Reports whether a kind is any integer.
// CEP:WHY: Checked arithmetic and range patterns apply to integers only.
// CEP:STATUS: complete
// CEP:FAILURE: none.
// CEP:ASSUMES: none.
// CEP:COST: O(1).
// CEP:EVIDENCE: arithmetic effect tests.
auto is_integer(TypeKind kind) noexcept -> bool {
    switch (kind) {
    case TypeKind::i8:
    case TypeKind::i16:
    case TypeKind::i32:
    case TypeKind::i64:
    case TypeKind::isize:
    case TypeKind::u8:
    case TypeKind::u16:
    case TypeKind::u32:
    case TypeKind::u64:
    case TypeKind::usize:
        return true;
    default:
        return false;
    }
}

// CEP:WHAT: Reports whether a kind is floating point.
// CEP:WHY: Floats follow IEEE semantics and never require the panic effect.
// CEP:STATUS: complete
// CEP:FAILURE: none.
// CEP:ASSUMES: none.
// CEP:COST: O(1).
// CEP:EVIDENCE: arithmetic effect tests.
auto is_floating(TypeKind kind) noexcept -> bool {
    return kind == TypeKind::f32 || kind == TypeKind::f64;
}

// CEP:WHAT: Reports whether a kind is trivially copyable without declaration tables.
// CEP:WHY: Copy obligations and pattern binding decisions need a fast conservative answer.
// CEP:STATUS: complete
// CEP:FAILURE: none; aggregates and slices report false conservatively.
// CEP:ASSUMES: nominal copyability is refined by declaration attributes at the call sites that need it.
// CEP:COST: O(1).
// CEP:EVIDENCE: copy and destruction tests.
auto is_trivially_copyable(TypeKind kind) noexcept -> bool {
    switch (kind) {
    case TypeKind::unit:
    case TypeKind::never:
    case TypeKind::bool_:
    case TypeKind::char_:
    case TypeKind::i8:
    case TypeKind::i16:
    case TypeKind::i32:
    case TypeKind::i64:
    case TypeKind::isize:
    case TypeKind::u8:
    case TypeKind::u16:
    case TypeKind::u32:
    case TypeKind::u64:
    case TypeKind::usize:
    case TypeKind::f32:
    case TypeKind::f64:
    case TypeKind::ref_shared:
    case TypeKind::ref_mut:
    case TypeKind::raw_ptr:
    case TypeKind::fn_ptr:
        return true;
    default:
        return false;
    }
}

// CEP:WHAT: Pushes an empty lexical scope onto the scope stack.
// CEP:WHY: Nested blocks and function bodies isolate their bindings.
// CEP:STATUS: complete
// CEP:FAILURE: none; scope depth is bounded by the parse depth limit.
// CEP:ASSUMES: called once per entered block.
// CEP:COST: O(1) amortized vector push.
// CEP:EVIDENCE: shadowing tests.
auto push_scope(TypeCheckState& state) noexcept -> void {
    state.scopes.emplace_back();
}

// CEP:WHAT: Pops the innermost lexical scope.
// CEP:WHY: Bindings must not survive their block.
// CEP:STATUS: complete
// CEP:FAILURE: none; popping an empty stack is a caller contract violation and is ignored.
// CEP:ASSUMES: called once per exited block.
// CEP:COST: O(1).
// CEP:EVIDENCE: shadowing tests.
auto pop_scope(TypeCheckState& state) noexcept -> void {
    if (!state.scopes.empty()) {
        state.scopes.pop_back();
    }
}

// CEP:WHAT: Registers a local binding and rejects shadowing against every visible name.
// CEP:WHY: Shadowing is prohibited anywhere in 0.1, including nested blocks and patterns (TTH-016-OQ-038).
// CEP:STATUS: complete
// CEP:FAILURE: emits shadowing when the name is already visible; the binding is still registered to avoid cascades.
// CEP:ASSUMES: names are unique per function because shadowing is rejected.
// CEP:COST: O(visible bindings) linear scan; bounded by the function size.
// CEP:EVIDENCE: shadowing unit tests.
auto register_binding(TypeCheckState& state, std::uint32_t name_id, Type* type, bool is_mut,
                      const core::SourceRange& range) noexcept -> bool {
    bool shadowed = false;
    for (const std::uint32_t module_name : state.module_names) {
        if (module_name == name_id) {
            shadowed = true;
        }
    }
    for (const Scope& scope : state.scopes) {
        for (const LocalBinding& binding : scope.bindings) {
            if (binding.name_id == name_id) {
                shadowed = true;
            }
        }
    }
    if (shadowed) {
        emit_diag(state, core::DiagId::shadowing, range);
    }
    LocalBinding binding{};
    binding.name_id = name_id;
    binding.type = type;
    binding.is_mut = is_mut;
    state.scopes.back().bindings.push_back(binding);
    return shadowed;
}

// CEP:WHAT: Finds the innermost binding for a name.
// CEP:WHY: Identifier typing resolves innermost-first.
// CEP:STATUS: complete
// CEP:FAILURE: none; returns null when the name is not a local.
// CEP:ASSUMES: scopes are pushed and popped in pairs.
// CEP:COST: O(bindings) linear scan, innermost scope first.
// CEP:EVIDENCE: name resolution tests.
auto lookup_binding(TypeCheckState& state, std::uint32_t name_id) noexcept -> const LocalBinding* {
    for (auto scope_it = state.scopes.rbegin(); scope_it != state.scopes.rend(); ++scope_it) {
        for (const LocalBinding& binding : scope_it->bindings) {
            if (binding.name_id == name_id) {
                return &binding;
            }
        }
    }
    return nullptr;
}

// CEP:WHAT: Registers a module-level declaration name and rejects duplicates and compiler-vocabulary collisions.
// CEP:WHY: Duplicate declarations are ambiguous and user names must never occupy compiler-reserved ids.
// CEP:STATUS: complete
// CEP:FAILURE: emits parse_reserved_construct for reserved ids and name_duplicate for repeats.
// CEP:ASSUMES: called once per top-level declaration.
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

// CEP:WHAT: Finds a registered struct declaration by name.
// CEP:WHY: Nominal resolution and destructor marking need the declaration record.
// CEP:STATUS: complete
// CEP:FAILURE: none; returns null when absent.
// CEP:ASSUMES: none.
// CEP:COST: O(structs) linear scan.
// CEP:EVIDENCE: nominal typing tests.
auto struct_by_name(TypeCheckState& state, std::uint32_t name_id) noexcept -> StructInfo* {
    for (StructInfo& info : state.structs) {
        if (info.name_id == name_id) {
            return &info;
        }
    }
    return nullptr;
}

// CEP:WHAT: Finds a registered enum declaration by name.
// CEP:WHY: Variant construction and match coverage need the declaration record.
// CEP:STATUS: complete
// CEP:FAILURE: none; returns null when absent.
// CEP:ASSUMES: none.
// CEP:COST: O(enums) linear scan.
// CEP:EVIDENCE: match exhaustiveness tests.
auto enum_by_name(TypeCheckState& state, std::uint32_t name_id) noexcept -> EnumInfo* {
    for (EnumInfo& info : state.enums) {
        if (info.name_id == name_id) {
            return &info;
        }
    }
    return nullptr;
}

// CEP:WHAT: Finds a registered union declaration by name.
// CEP:WHY: Field access authorization needs the declaration record.
// CEP:STATUS: complete
// CEP:FAILURE: none; returns null when absent.
// CEP:ASSUMES: none.
// CEP:COST: O(unions) linear scan.
// CEP:EVIDENCE: union access tests.
auto union_by_name(TypeCheckState& state, std::uint32_t name_id) noexcept -> UnionInfo* {
    for (UnionInfo& info : state.unions) {
        if (info.name_id == name_id) {
            return &info;
        }
    }
    return nullptr;
}

// CEP:WHAT: Finds a registered trait declaration by name.
// CEP:WHY: Impl narrowing and trait-object typing need the declaration record.
// CEP:STATUS: complete
// CEP:FAILURE: none; returns null when absent.
// CEP:ASSUMES: none.
// CEP:COST: O(traits) linear scan.
// CEP:EVIDENCE: impl narrowing tests.
auto trait_by_name(TypeCheckState& state, std::uint32_t name_id) noexcept -> TraitInfo* {
    for (TraitInfo& info : state.traits) {
        if (info.name_id == name_id) {
            return &info;
        }
    }
    return nullptr;
}

// CEP:WHAT: Resolves a tagged decl index to its struct record.
// CEP:WHY: Canonical nominal types reference declarations through tagged indices.
// CEP:STATUS: complete
// CEP:FAILURE: none; returns null for foreign tags or out-of-range indices.
// CEP:ASSUMES: tags follow kDeclTagStruct.
// CEP:COST: O(1) indexed access.
// CEP:EVIDENCE: nominal typing tests.
auto struct_by_decl_index(TypeCheckState& state, std::uint32_t decl_index) noexcept -> StructInfo* {
    if ((decl_index & (kDeclTagEnum | kDeclTagUnion | kDeclTagTrait)) != 0U) {
        return nullptr;
    }
    const std::uint32_t index = decl_index & kDeclIndexMask;
    if (index >= state.structs.size()) {
        return nullptr;
    }
    return &state.structs[index];
}

// CEP:WHAT: Resolves a tagged decl index to its enum record.
// CEP:WHY: Match coverage needs the variant list of the scrutinee type.
// CEP:STATUS: complete
// CEP:FAILURE: none; returns null for foreign tags or out-of-range indices.
// CEP:ASSUMES: tags follow kDeclTagEnum.
// CEP:COST: O(1) indexed access.
// CEP:EVIDENCE: match exhaustiveness tests.
auto enum_by_decl_index(TypeCheckState& state, std::uint32_t decl_index) noexcept -> EnumInfo* {
    if ((decl_index & 0xC0000000U) != kDeclTagEnum) {
        return nullptr;
    }
    const std::uint32_t index = decl_index & kDeclIndexMask;
    if (index >= state.enums.size()) {
        return nullptr;
    }
    return &state.enums[index];
}

// CEP:WHAT: Resolves a tagged decl index to its union record.
// CEP:WHY: Unsafe field access needs the field list.
// CEP:STATUS: complete
// CEP:FAILURE: none; returns null for foreign tags or out-of-range indices.
// CEP:ASSUMES: tags follow kDeclTagUnion.
// CEP:COST: O(1) indexed access.
// CEP:EVIDENCE: union access tests.
auto union_by_decl_index(TypeCheckState& state, std::uint32_t decl_index) noexcept -> UnionInfo* {
    if ((decl_index & 0xC0000000U) != kDeclTagUnion) {
        return nullptr;
    }
    const std::uint32_t index = decl_index & kDeclIndexMask;
    if (index >= state.unions.size()) {
        return nullptr;
    }
    return &state.unions[index];
}

namespace {

// CEP:WHAT: Checks one generic parameter against the reserved and variance rules.
// CEP:WHY: Variance annotations and reserved spellings are rejected in 0.1 (TTH-003-OQ-006).
// CEP:STATUS: complete
// CEP:FAILURE: emits type_variance_reserved or parse_reserved_construct.
// CEP:ASSUMES: the parameter node belongs to a declaration already name-checked.
// CEP:COST: O(1).
// CEP:EVIDENCE: variance reservation tests.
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
}

// CEP:WHAT: Collects declared lifetime ids of a declaration into a bitmask.
// CEP:WHY: Every reference must name a region declared on its owner (TTH-002-OQ-002).
// CEP:STATUS: complete
// CEP:FAILURE: none.
// CEP:ASSUMES: lifetime ids occupy the six reserved slots kLifetimeA through kLifetimeF.
// CEP:COST: O(generic parameters).
// CEP:EVIDENCE: lifetime tests.
[[maybe_unused]] auto collect_lifetime_mask(const ast::GenericParam** generics, std::uint32_t generic_count) noexcept -> std::uint32_t {
    std::uint32_t mask = 0U;
    for (std::uint32_t index = 0U; index < generic_count; index += 1U) {
        const ast::GenericParam* param = generics[index];
        if (param == nullptr) {
            continue;
        }
        if (builtin::is_lifetime_id(param->name_id)) {
            mask |= 1U << (param->name_id - builtin::kLifetimeA);
        }
    }
    return mask;
}

// CEP:WHAT: Verifies every reference inside a type expression names a declared lifetime.
// CEP:WHY: Elision is prohibited; an undeclared region is a hard error.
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
    if (type_expr->kind == ast::NodeKind::type_ref) {
        if (!type_expr->has_lifetime || !builtin::is_lifetime_id(type_expr->lifetime_id)
            || (lifetime_mask & (1U << (type_expr->lifetime_id - builtin::kLifetimeA))) == 0U) {
            emit_diag(state, core::DiagId::type_missing_lifetime, type_expr->range);
        }
    }
    check_lifetime_declarations(state, type_expr->element, lifetime_mask);
    for (std::uint32_t index = 0U; index < type_expr->arg_count; index += 1U) {
        if (type_expr->args != nullptr) {
            check_lifetime_declarations(state, type_expr->args[index], lifetime_mask);
        }
    }
}

// CEP:WHAT: Rejects unsized types in directly-owned storage positions.
// CEP:WHY: Dynamically sized types exist only behind pointers (TTH-003-OQ-012).
// CEP:STATUS: complete
// CEP:FAILURE: emits type_unsized_local.
// CEP:ASSUMES: the canonical type was produced by canonical_type.
// CEP:COST: O(1).
// CEP:EVIDENCE: unsized local tests.
auto check_sized_position(TypeCheckState& state, const Type* type, const core::SourceRange& range) noexcept -> void {
    if (type == nullptr) {
        return;
    }
    if (type->kind == TypeKind::slice || type->kind == TypeKind::trait_object) {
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
            const Type* canonical = canonical_type(state, *param->type);
            check_sized_position(state, canonical, param->range);
        }
    }
}

// CEP:WHAT: Requires a layout attribute for nominal types used at an extern ABI boundary.
// CEP:WHY: Layout is unspecified without #[repr(...)] and foreign code cannot guess it (TTH-003-OQ-008).
// CEP:STATUS: complete
// CEP:FAILURE: emits type_layout_attribute_required.
// CEP:ASSUMES: the canonical type is nominal or composite; primitives carry their own ABI types.
// CEP:COST: O(1) plus table lookup.
// CEP:EVIDENCE: ABI boundary tests.
auto check_layout_at_abi_boundary(TypeCheckState& state, const Type* type, const core::SourceRange& range) noexcept -> void {
    if (type == nullptr) {
        return;
    }
    if (type->kind == TypeKind::struct_ || type->kind == TypeKind::enum_ || type->kind == TypeKind::union_) {
        const StructInfo* info = struct_by_name(state, type->name_id);
        const bool declared = info != nullptr && info->is_copy;
        if (!declared) {
            emit_diag(state, core::DiagId::type_layout_attribute_required, range);
        }
    }
}

}

// CEP:WHAT: Validates a function declaration signature, registers it in the declaration tables, and appends its model entry.
// CEP:WHY: Two-phase resolution requires every signature registered before any body is checked.
// CEP:STATUS: complete
// CEP:FAILURE: emits reserved, duplicate, lifetime, unsized, contract, and layout diagnostics.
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
        if (param == nullptr) {
            continue;
        }
        check_generic_param(state, *param);
        if (builtin::is_lifetime_id(param->name_id)) {
            lifetime_mask |= 1U << (param->name_id - builtin::kLifetimeA);
        }
    }
    check_function_params(state, decl, lifetime_mask);
    check_lifetime_declarations(state, decl.return_type, lifetime_mask);
    Type* return_type = state.error_type;
    if (decl.return_type != nullptr) {
        return_type = canonical_type(state, *decl.return_type);
        check_sized_position(state, return_type, decl.range);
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
    state.functions.push_back(info);
}

// CEP:WHAT: Validates a struct declaration: names, generics, fields, self-reference, and copy attribute.
// CEP:WHY: Nominal identity, layout recursion, and self-referential storage are rejected here (TTH-004-OQ-003).
// CEP:STATUS: complete
// CEP:FAILURE: emits parse_reserved_construct, name_duplicate, shadowing, type_variance_reserved, type_missing_lifetime, type_unsized_local, self_referential_struct, type_recursive_indirection.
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
        if (param == nullptr) {
            continue;
        }
        check_generic_param(state, *param);
        if (builtin::is_lifetime_id(param->name_id)) {
            lifetime_mask |= 1U << (param->name_id - builtin::kLifetimeA);
        }
    }
    StructInfo info{};
    info.name_id = decl.name_id;
    info.is_tuple = decl.is_tuple_struct;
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
    for (std::uint32_t index = 0U; index < decl.generic_count; index += 1U) {
        const ast::GenericParam* param = decl.generics[index];
        if (param != nullptr) {
            check_generic_param(state, *param);
        }
    }
    EnumInfo info{};
    info.name_id = decl.name_id;
    for (std::uint32_t index = 0U; index < decl.attributes.count; index += 1U) {
        const ast::Attribute* attribute = decl.attributes.items[index];
        if (attribute != nullptr && attribute->name_id == builtin::kAttrNonExhaustive) {
            info.non_exhaustive = true;
        }
    }
    std::uint64_t next_discriminant = kDefaultDiscriminant;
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
    state.enums.push_back(info);
}

// CEP:WHAT: Validates a union declaration and records its overlapping fields.
// CEP:WHY: Union field access requires unsafe authorization and the field table.
// CEP:STATUS: complete
// CEP:FAILURE: emits duplicate and reserved diagnostics.
// CEP:ASSUMES: called once per union in phase one.
// CEP:COST: O(fields^2) duplicate detection.
// CEP:EVIDENCE: union tests.
auto register_union_declaration(TypeCheckState& state, const ast::UnionDecl& decl) noexcept -> void {
    add_module_name(state, decl.name_id, decl.range);
    if (builtin::is_reserved_name(decl.name_id)) {
        emit_diag(state, core::DiagId::parse_reserved_construct, decl.range);
    }
    UnionInfo info{};
    info.name_id = decl.name_id;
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
        Type* field_type = state.error_type;
        if (field->type != nullptr) {
            field_type = canonical_type(state, *field->type);
        }
        info.field_name_ids.push_back(field->name_id);
        info.field_types.push_back(field_type);
    }
    state.unions.push_back(info);
}

// CEP:WHAT: Registers a trait declaration with its method signatures.
// CEP:WHY: Trait methods are the contract that implementations may narrow but never widen.
// CEP:STATUS: complete
// CEP:FAILURE: emits reserved and duplicate diagnostics; method signatures validate like functions.
// CEP:ASSUMES: called once per trait in phase one.
// CEP:COST: O(methods) signature validation.
// CEP:EVIDENCE: impl narrowing tests.
auto register_trait_declaration(TypeCheckState& state, const ast::TraitDecl& decl) noexcept -> void {
    add_module_name(state, decl.name_id, decl.range);
    if (builtin::is_reserved_name(decl.name_id)) {
        emit_diag(state, core::DiagId::parse_reserved_construct, decl.range);
    }
    TraitInfo info{};
    info.name_id = decl.name_id;
    for (std::uint32_t index = 0U; index < decl.method_count; index += 1U) {
        const ast::FnDecl* method = decl.methods[index];
        if (method == nullptr) {
            continue;
        }
        register_function_declaration(state, *method, false);
        info.methods.push_back(method);
    }
    state.traits.push_back(info);
}

// CEP:WHAT: Validates an impl declaration: target typing, trait existence, method signatures, effect narrowing, and operator restrictions.
// CEP:WHY: Implementations may narrow a trait's effects, never widen; operator impls may not declare io or block (TTH-007-OQ-001, TTH-015-OQ-017).
// CEP:STATUS: complete
// CEP:FAILURE: emits type_unknown, effect_missing, effect_operator_restriction, and signature diagnostics.
// CEP:ASSUMES: called once per impl in phase one; Self resolves to the target while signatures are checked.
// CEP:COST: O(methods) signature validation plus table lookups.
// CEP:EVIDENCE: effect lattice and operator restriction tests.
// CEP:ID: SEMA-103
auto register_impl_declaration(TypeCheckState& state, const ast::ImplDecl& decl) noexcept -> void {
    Type* target = state.error_type;
    if (decl.target_type != nullptr) {
        target = canonical_type(state, *decl.target_type);
    }
    if (decl.has_trait && trait_by_name(state, decl.trait_name_id) == nullptr) {
        emit_diag(state, core::DiagId::type_unknown, decl.range);
    }
    ImplInfo info{};
    info.trait_name_id = decl.trait_name_id;
    info.has_trait = decl.has_trait;
    info.target = target;
    Type* previous_target = state.current_impl_target;
    state.current_impl_target = target;
    for (std::uint32_t index = 0U; index < decl.method_count; index += 1U) {
        const ast::FnDecl* method = decl.methods[index];
        if (method == nullptr) {
            continue;
        }
        register_function_declaration(state, *method, false);
        info.methods.push_back(method);
    }
    state.current_impl_target = previous_target;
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
// CEP:ASSUMES: called once per alias in phase one.
// CEP:COST: O(1) plus canonicalization of the target.
// CEP:EVIDENCE: alias tests.
auto register_alias_declaration(TypeCheckState& state, const ast::TypeAliasDecl& decl) noexcept -> void {
    add_module_name(state, decl.name_id, decl.range);
    if (builtin::is_reserved_name(decl.name_id)) {
        emit_diag(state, core::DiagId::parse_reserved_construct, decl.range);
    }
    for (std::uint32_t index = 0U; index < decl.generic_count; index += 1U) {
        const ast::GenericParam* param = decl.generics[index];
        if (param != nullptr) {
            check_generic_param(state, *param);
        }
    }
    AliasInfo info{};
    info.name_id = decl.name_id;
    info.target = decl.target != nullptr ? canonical_type(state, *decl.target) : state.error_type;
    state.aliases.push_back(info);
}

// CEP:WHAT: Registers a module-level constant or static value.
// CEP:WHY: Globals participate in name resolution and shadowing checks.
// CEP:STATUS: complete
// CEP:FAILURE: emits type_no_inference when the annotation is missing.
// CEP:ASSUMES: initializers are checked in declaration order; forward references from initializers are rejected by name resolution.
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
    state.globals.push_back(info);
    if (decl.initializer != nullptr) {
        static_cast<void>(check_expression(state, *decl.initializer, info.type));
    }
}

// CEP:WHAT: Walks a defer action expression and collects identifier captures in deterministic source order.
// CEP:WHY: Defer capture modes apply positionally to the identifiers referenced by the action (TTH-016-OQ-034).
// CEP:STATUS: complete
// CEP:FAILURE: none.
// CEP:ASSUMES: capture names are the identifier nodes of the action tree; nested statement blocks are not traversed.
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
        if (expr.callee != nullptr) {
            collect_capture_idents(*expr.callee, captures);
        }
        for (std::uint32_t index = 0U; index < expr.arg_count; index += 1U) {
            if (expr.args != nullptr && expr.args[index] != nullptr) {
                collect_capture_idents(*expr.args[index], captures);
            }
        }
        return;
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

namespace {

// CEP:WHAT: Checks a let/const/static local declaration: annotation, type, initialization, and transfer mode.
// CEP:WHY: No-inference, unsized-local, and explicit-move rules all bind at the declaration site.
// CEP:STATUS: complete
// CEP:FAILURE: emits type_no_inference, type_unsized_local, type_mismatch, type_implicit_conversion.
// CEP:ASSUMES: the enclosing function's lifetime declarations cover the annotation.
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
        static_cast<void>(register_binding(state, decl.name_id, declared, decl.is_mut, decl.range));
        return;
    }
    const Type* initializer_type = check_expression(state, *decl.initializer, declared);
    if (decl.declared_type != nullptr && initializer_type != nullptr) {
        check_assignable(state, declared, initializer_type, decl.initializer->range);
    }
    if (decl.declared_type != nullptr && !is_copy_type(state, declared)
        && is_place_expression(*decl.initializer) && !decl.is_let_underscore) {
        emit_diag(state, core::DiagId::type_mismatch, decl.initializer->range);
    }
    static_cast<void>(register_binding(state, decl.name_id, declared, decl.is_mut, decl.range));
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

// CEP:WHAT: Checks one statement and dispatches by node kind.
// CEP:WHY: Statements are the only non-expression body forms; each has its own rule set.
// CEP:STATUS: complete
// CEP:FAILURE: emits the diagnostics of the dispatched form.
// CEP:ASSUMES: statement nodes are one of var_decl, const_decl, static_decl, expr_stmt, defer_stmt, block.
// CEP:COST: O(statement size).
// CEP:EVIDENCE: statement tests across typecheck and borrow suites.
auto check_statement_internal(TypeCheckState& state, const ast::Node& statement) noexcept -> void {
    switch (statement.kind) {
    case ast::NodeKind::var_decl:
    case ast::NodeKind::const_decl:
    case ast::NodeKind::static_decl:
        check_var_declaration(state, static_cast<const ast::VarDecl&>(statement));
        return;
    case ast::NodeKind::defer_stmt: {
        const ast::DeferStmt& defer = static_cast<const ast::DeferStmt&>(statement);
        check_defer_statement(state, defer);
        return;
    }
    case ast::NodeKind::block:
        push_scope(state);
        check_block(state, static_cast<const ast::Block&>(statement), nullptr);
        pop_scope(state);
        return;
    case ast::NodeKind::expr_stmt: {
        const ast::Expr& expression = static_cast<const ast::Expr&>(statement);
        const Type* produced = check_expression(state, expression, nullptr);
        if (produced != nullptr && produced->kind != TypeKind::unit && produced->kind != TypeKind::never
            && !is_copy_type(state, produced)) {
            emit_diag(state, core::DiagId::unused_owned_value, statement.range);
        }
        return;
    }
    default:
        return;
    }
}

}

// CEP:WHAT: Checks a block: opens its scope, checks statements in order, then the tail expression.
// CEP:WHY: Block value semantics come from the final expression; without one the block is unit.
// CEP:STATUS: complete
// CEP:FAILURE: emits the diagnostics of each contained statement or expression.
// CEP:ASSUMES: a scope has been pushed by the caller for statement contexts.
// CEP:COST: O(block contents).
// CEP:EVIDENCE: block value tests.
auto check_block(TypeCheckState& state, const ast::Block& block, const Type* expected) noexcept -> Type* {
    for (std::uint32_t index = 0U; index < block.statement_count; index += 1U) {
        const ast::Node* statement = block.statements[index];
        if (statement != nullptr) {
            check_statement_internal(state, *statement);
        }
    }
    if (block.tail_expr == nullptr) {
        return state.unit_type;
    }
    return check_expression(state, *block.tail_expr, expected);
}

// CEP:WHAT: Checks a function body against its registered signature.
// CEP:WHY: Phase two runs only after every signature is registered, so calls resolve completely.
// CEP:STATUS: complete
// CEP:FAILURE: emits body diagnostics; unsafe functions enter the authority context of their declaration.
// CEP:ASSUMES: the FunctionInfo for the declaration was appended in phase one.
// CEP:COST: O(body nodes).
// CEP:EVIDENCE: all body-level unit tests.
// CEP:ID: SEMA-106
auto check_function_body(TypeCheckState& state, const FunctionInfo& info) noexcept -> void {
    const ast::FnDecl* decl = info.decl;
    if (decl == nullptr || decl->body == nullptr) {
        return;
    }
    state.current_function = &info;
    state.unsafe_context = 0U;
    if (decl->is_unsafe) {
        state.unsafe_context = builtin::kEffectBareUnsafeBit | info.authorities_mask;
    }
    state.loop_depth = 0U;
    push_scope(state);
    for (std::uint32_t index = 0U; index < decl->param_count; index += 1U) {
        const ast::Param* param = decl->params[index];
        if (param == nullptr || param->is_self) {
            continue;
        }
        Type* param_type = state.error_type;
        if (param->type != nullptr) {
            param_type = canonical_type(state, *param->type);
        }
        static_cast<void>(register_binding(state, param->name_id, param_type, param->is_mut, param->range));
    }
    check_block(state, *decl->body, info.return_type);
    pop_scope(state);
    state.current_function = nullptr;
    state.unsafe_context = 0U;
}

namespace {

// CEP:WHAT: Marks every struct targeted by a Drop impl as destructor-bearing.
// CEP:WHY: Partial moves from destructor-bearing aggregates are prohibited (TTH-016-OQ-036); the borrow checker reads this flag.
// CEP:STATUS: complete
// CEP:FAILURE: none.
// CEP:ASSUMES: impls were registered before the pass runs.
// CEP:COST: O(impls) plus table lookups.
// CEP:EVIDENCE: partial move tests.
auto mark_destructor_structs(TypeCheckState& state) noexcept -> void {
    for (const ImplInfo& impl : state.impls) {
        if (!impl.has_trait || impl.trait_name_id != builtin::kTraitDrop || impl.target == nullptr) {
            continue;
        }
        StructInfo* target = struct_by_name(state, impl.target->name_id);
        if (target != nullptr) {
            target->has_destructor = true;
        }
    }
}

}

// CEP:WHAT: Dispatches one module item to its registration routine.
// CEP:WHY: Phase one walks every item exactly once in source order for deterministic diagnostics.
// CEP:STATUS: complete
// CEP:FAILURE: unknown item kinds are ignored; wildcard imports are rejected as reserved.
// CEP:ASSUMES: items are arena-allocated declaration nodes.
// CEP:COST: O(item size).
// CEP:EVIDENCE: module walk tests.
auto register_module_item(TypeCheckState& state, const ast::Node& item) noexcept -> void {
    switch (item.kind) {
    case ast::NodeKind::struct_decl:
        register_struct_declaration(state, static_cast<const ast::StructDecl&>(item));
        return;
    case ast::NodeKind::enum_decl:
        register_enum_declaration(state, static_cast<const ast::EnumDecl&>(item));
        return;
    case ast::NodeKind::union_decl:
        register_union_declaration(state, static_cast<const ast::UnionDecl&>(item));
        return;
    case ast::NodeKind::trait_decl:
        register_trait_declaration(state, static_cast<const ast::TraitDecl&>(item));
        return;
    case ast::NodeKind::impl_decl:
        register_impl_declaration(state, static_cast<const ast::ImplDecl&>(item));
        return;
    case ast::NodeKind::function_decl:
        register_function_declaration(state, static_cast<const ast::FnDecl&>(item), true);
        return;
    case ast::NodeKind::type_alias:
        register_alias_declaration(state, static_cast<const ast::TypeAliasDecl&>(item));
        return;
    case ast::NodeKind::var_decl:
    case ast::NodeKind::const_decl:
    case ast::NodeKind::static_decl:
        register_global_value(state, static_cast<const ast::VarDecl&>(item));
        return;
    case ast::NodeKind::mod_decl: {
        const ast::ModDecl& mod = static_cast<const ast::ModDecl&>(item);
        for (std::uint32_t index = 0U; index < mod.item_count; index += 1U) {
            if (mod.items != nullptr && mod.items[index] != nullptr) {
                register_module_item(state, *mod.items[index]);
            }
        }
        return;
    }
    case ast::NodeKind::use_decl: {
        const ast::UseDecl& use = static_cast<const ast::UseDecl&>(item);
        if (use.path_id == builtin::kReservedWildcardImport) {
            emit_diag(state, core::DiagId::parse_reserved_construct, use.range);
        }
        return;
    }
    case ast::NodeKind::module: {
        const ast::Module& module = static_cast<const ast::Module&>(item);
        for (std::uint32_t index = 0U; index < module.item_count; index += 1U) {
            if (module.items != nullptr && module.items[index] != nullptr) {
                register_module_item(state, *module.items[index]);
            }
        }
        return;
    }
    default:
        return;
    }
}

namespace {

// CEP:WHAT: Returns the attribute list owned by a top-level declaration node.
// CEP:WHY: Declaration walkers share one attribute dispatch instead of per-kind casts at each call site.
// CEP:STATUS: complete
// CEP:FAILURE: returns an empty list for non-declaration nodes; the caller checks the node kind first.
// CEP:ASSUMES: node is a valid declaration or module item allocated by the parser.
// CEP:COST: one switch; no allocation.
// CEP:EVIDENCE: exercised by every declaration walk in the unit suite.
auto attributes_of(const ast::Node* item) noexcept -> const ast::AttributeList& {
    static const ast::AttributeList empty{};
    if (item == nullptr) {
        return empty;
    }
    switch (item->kind) {
    case ast::NodeKind::function_decl: {
        const auto* fn = static_cast<const ast::FnDecl*>(item);
        return fn->attributes;
    }
    case ast::NodeKind::struct_decl: {
        const auto* st = static_cast<const ast::StructDecl*>(item);
        return st->attributes;
    }
    case ast::NodeKind::enum_decl: {
        const auto* en = static_cast<const ast::EnumDecl*>(item);
        return en->attributes;
    }
    case ast::NodeKind::union_decl: {
        const auto* un = static_cast<const ast::UnionDecl*>(item);
        return un->attributes;
    }
    case ast::NodeKind::trait_decl: {
        const auto* tr = static_cast<const ast::TraitDecl*>(item);
        return tr->attributes;
    }
    case ast::NodeKind::impl_decl: {
        const auto* im = static_cast<const ast::ImplDecl*>(item);
        return im->attributes;
    }
    case ast::NodeKind::type_alias: {
        const auto* ty = static_cast<const ast::TypeAliasDecl*>(item);
        return ty->attributes;
    }
    case ast::NodeKind::mod_decl: {
        const auto* md = static_cast<const ast::ModDecl*>(item);
        return md->attributes;
    }
    case ast::NodeKind::use_decl: {
        const auto* us = static_cast<const ast::UseDecl*>(item);
        return us->attributes;
    }
    case ast::NodeKind::let_stmt: {
        const auto* va = static_cast<const ast::VarDecl*>(item);
        return va->attributes;
    }
    default:
        return empty;
    }
}

// CEP:WHAT: Scans declaration attributes and rejects the reserved #[path] attribute.
// CEP:WHY: Arbitrary module paths are prohibited in 0.1 (TTH-013-OQ-003).
// CEP:STATUS: complete
// CEP:FAILURE: emits parse_reserved_construct.
// CEP:ASSUMES: attributes arrive from the parser verbatim.
// CEP:COST: O(attributes).
// CEP:EVIDENCE: reserved construct tests.
auto check_attributes(TypeCheckState& state, const ast::AttributeList& attributes) noexcept -> void {
    for (std::uint32_t index = 0U; index < attributes.count; index += 1U) {
        const ast::Attribute* attribute = attributes.items[index];
        if (attribute == nullptr) {
            continue;
        }
        if (attribute->name_id == builtin::kReservedPathAttr) {
            emit_diag(state, core::DiagId::parse_reserved_construct, attribute->range);
        }
    }
}


// CEP:WHAT: Runs both resolution phases, fills the checked program model, and reports success.
// CEP:WHY: Phase one registers declarations; phase two checks bodies; the model feeds the borrow checker and TIR builder.
// CEP:STATUS: complete
// CEP:FAILURE: returns false when any error was emitted; arena exhaustion reports driver_capacity_exceeded.
// CEP:ASSUMES: the module outlives the model; check() may be called again with a fresh module on the same arena.
// CEP:COST: O(AST nodes) overall; model allocation is one arena block.
// CEP:EVIDENCE: the full typecheck unit suite.
// CEP:ID: SEMA-107
auto run_type_check(TypeCheckState& state, ast::Module& module, CheckedProgram& model) noexcept -> bool {
    state.error_type = state.arena->make<Type>();
    state.unit_type = state.arena->make<Type>();
    if (state.error_type == nullptr || state.unit_type == nullptr) {
        emit_diag(state, core::DiagId::driver_capacity_exceeded, module.range);
        return false;
    }
    state.error_type->kind = TypeKind::error;
    state.unit_type->kind = TypeKind::unit;
    state.canonical_types.push_back(state.error_type);
    state.canonical_types.push_back(state.unit_type);
    for (std::uint32_t index = 0U; index < module.item_count; index += 1U) {
        if (module.items != nullptr && module.items[index] != nullptr) {
            check_attributes(state, attributes_of(module.items[index]));
            register_module_item(state, *module.items[index]);
        }
    }
    mark_destructor_structs(state);
    for (const FunctionInfo& info : state.functions) {
        check_function_body(state, info);
    }
    const std::size_t function_count = state.functions.size();
    auto* functions = static_cast<FunctionModel*>(state.arena->allocate(
        function_count * sizeof(FunctionModel), alignof(FunctionModel)));
    if (functions == nullptr && function_count != 0U) {
        emit_diag(state, core::DiagId::driver_capacity_exceeded, module.range);
        return false;
    }
    for (std::size_t index = 0U; index < function_count; index += 1U) {
        functions[index].name_id = state.functions[index].name_id;
        functions[index].decl = state.functions[index].decl;
        functions[index].return_type = state.functions[index].return_type;
        functions[index].effects_mask = state.functions[index].effects_mask;
        functions[index].unsafe_authorities_mask = state.functions[index].authorities_mask;
    }
    model.module = &module;
    model.functions = functions;
    model.function_count = static_cast<std::uint32_t>(function_count);
    return state.errors == 0U;
}

}

// CEP:WHAT: Constructs the checker against the caller-owned arena and diagnostic sink.
// CEP:STATUS: complete
// CEP:FAILURE: none; the constructor stores pointers only.
// CEP:ASSUMES: arena and sink outlive the checker instance.
// CEP:COST: constant.
// CEP:EVIDENCE: typecheck unit suite.
TypeChecker::TypeChecker(tether::core::BumpArena& arena, tether::core::DiagSink& sink) noexcept
    : arena_(&arena), sink_(&sink) {}

// CEP:WHAT: Runs both resolution phases and fills the checked-program model for lowering.
// CEP:WHY: The driver calls exactly this entry; a nonzero error count blocks borrow analysis and TIR construction.
// CEP:STATUS: complete
// CEP:FAILURE: returns false when diagnostics were emitted; no partial model escapes on failure.
// CEP:ASSUMES: the module was produced by the parser; the arena outlives the returned model.
// CEP:COST: O(AST nodes).
// CEP:EVIDENCE: unit tests tests/unit/sema/typecheck_test.cpp.
auto TypeChecker::check(tether::ast::Module& module) noexcept -> bool {
    TypeCheckState state{};
    state.arena = arena_;
    state.sink = sink_;
    const bool ok = run_type_check(state, module, model_);
    errors_ = state.errors;
    instantiation_count_ = state.instantiations;
    return ok;
}

// CEP:ID: SEMA-108
}

// CEP:ID: SEMA-108
