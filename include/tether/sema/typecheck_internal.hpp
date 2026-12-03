// CEP:FILE: include/tether/sema/typecheck_internal.hpp
// CEP:WHAT: Internal analysis state, declaration tables, and cross-unit helper contracts shared by the type-checker translation units.
// CEP:WHY: The checker is split across typecheck/expr/call/effects/match translation units; they share one state object and one deterministic helper surface.
// CEP:CLASS: CC
// CEP:STATUS: complete
// CEP:FAILURE: none; the header declares contracts only; failures surface as diagnostics through the state sink.
// CEP:ASSUMES: one state per check() invocation, arena-backed and freed with the arena; vectors inside the state are bounded by the module size and the instantiation budget.
// CEP:COST: one arena allocation per state and per canonical type; vector growth bounded by module size.
// CEP:EVIDENCE: unit tests tests/unit/sema/typecheck_test.cpp.

#pragma once

#include <cstdint>
#include <vector>

#include "tether/ast/ast.hpp"
#include "tether/core/arena.hpp"
#include "tether/core/diag.hpp"
#include "tether/sema/types.hpp"

namespace tether::sema {

// Decl-index tags: two high bits name the owning declaration table.
inline constexpr std::uint32_t kDeclTagStruct = 0x0U << 30U;
inline constexpr std::uint32_t kDeclTagEnum = 0x1U << 30U;
inline constexpr std::uint32_t kDeclTagUnion = 0x2U << 30U;
inline constexpr std::uint32_t kDeclTagTrait = 0x3U << 30U;
inline constexpr std::uint32_t kDeclIndexMask = (1U << 30U) - 1U;

struct StructInfo {
    std::uint32_t name_id = 0;
    bool is_tuple = false;
    bool is_copy = false;
    bool has_repr = false;
    bool has_destructor = false;
    std::vector<std::uint32_t> field_name_ids{};
    std::vector<Type*> field_types{};
};

struct EnumVariantInfo {
    std::uint32_t name_id = 0;
    std::uint64_t discriminant = 0;
    std::vector<Type*> payload_types{};
};

struct EnumInfo {
    std::uint32_t name_id = 0;
    bool non_exhaustive = false;
    bool has_repr = false;
    std::vector<EnumVariantInfo> variants{};
};

struct UnionInfo {
    std::uint32_t name_id = 0;
    bool has_repr = false;
    std::vector<std::uint32_t> field_name_ids{};
    std::vector<Type*> field_types{};
};

struct TraitInfo {
    std::uint32_t name_id = 0;
    std::vector<const ast::FnDecl*> methods{};
};

struct ImplInfo {
    std::uint32_t trait_name_id = 0;
    bool has_trait = false;
    Type* target = nullptr;
    std::vector<const ast::FnDecl*> methods{};
};

struct AliasInfo {
    std::uint32_t name_id = 0;
    Type* target = nullptr;
};

struct ValueInfo {
    std::uint32_t name_id = 0;
    Type* type = nullptr;
    bool is_mut = false;
};

struct FunctionInfo {
    std::uint32_t name_id = 0;
    const ast::FnDecl* decl = nullptr;
    Type* return_type = nullptr;
    std::uint32_t effects_mask = 0;
    std::uint32_t authorities_mask = 0;
};

struct LocalBinding {
    std::uint32_t name_id = 0;
    Type* type = nullptr;
    bool is_mut = false;
};

struct Scope {
    std::vector<LocalBinding> bindings{};
};

struct TypeCheckState {
    tether::core::BumpArena* arena = nullptr;
    tether::core::DiagSink* sink = nullptr;
    std::uint32_t errors = 0;
    std::uint32_t instantiations = 0;
    bool capacity_reported = false;
    Type* error_type = nullptr;
    Type* unit_type = nullptr;
    std::vector<Type*> canonical_types{};
    std::vector<StructInfo> structs{};
    std::vector<EnumInfo> enums{};
    std::vector<UnionInfo> unions{};
    std::vector<TraitInfo> traits{};
    std::vector<ImplInfo> impls{};
    std::vector<AliasInfo> aliases{};
    std::vector<FunctionInfo> functions{};
    std::vector<ValueInfo> globals{};
    std::vector<const ast::VarDecl*> pending_global_inits{};
    std::vector<std::uint32_t> module_names{};
    std::vector<Scope> scopes{};
    const FunctionInfo* current_function = nullptr;
    Type* current_impl_target = nullptr;
    std::uint32_t unsafe_context = 0;
    std::uint32_t loop_depth = 0;
};

enum class ConversionKind : std::uint8_t {
    none = 0,
    from,
    try_from,
    trunc_into,
    wrap_into,
    saturate_into,
    round_into,
};

// Emission and type helpers (defined in typecheck.cpp / expr.cpp).
auto emit_diag(TypeCheckState& state, core::DiagId id, const core::SourceRange& range) noexcept -> void;
[[nodiscard]] auto type_equivalent(const Type* left, const Type* right) noexcept -> bool;
auto check_assignable(TypeCheckState& state, const Type* target, const Type* source,
                      const core::SourceRange& range) noexcept -> void;
[[nodiscard]] auto is_copy_type(TypeCheckState& state, const Type* type) noexcept -> bool;
[[nodiscard]] auto type_by_name(TypeCheckState& state, std::uint32_t name_id) noexcept -> Type*;
auto canonical_type(TypeCheckState& state, const ast::TypeExpr& type_expr) noexcept -> Type*;
[[nodiscard]] auto struct_by_name(TypeCheckState& state, std::uint32_t name_id) noexcept -> StructInfo*;
[[nodiscard]] auto enum_by_name(TypeCheckState& state, std::uint32_t name_id) noexcept -> EnumInfo*;
[[nodiscard]] auto union_by_name(TypeCheckState& state, std::uint32_t name_id) noexcept -> UnionInfo*;
[[nodiscard]] auto trait_by_name(TypeCheckState& state, std::uint32_t name_id) noexcept -> TraitInfo*;
[[nodiscard]] auto struct_by_decl_index(TypeCheckState& state, std::uint32_t decl_index) noexcept -> StructInfo*;
[[nodiscard]] auto enum_by_decl_index(TypeCheckState& state, std::uint32_t decl_index) noexcept -> EnumInfo*;
[[nodiscard]] auto union_by_decl_index(TypeCheckState& state, std::uint32_t decl_index) noexcept -> UnionInfo*;
[[nodiscard]] auto is_place_expression(const ast::Expr& expr) noexcept -> bool;

// Statements, blocks, and scopes (defined in typecheck.cpp).
auto check_statement(TypeCheckState& state, const ast::Node& statement) noexcept -> void;
auto check_block(TypeCheckState& state, const ast::Block& block, const Type* expected) noexcept -> Type*;
auto push_scope(TypeCheckState& state) noexcept -> void;
auto pop_scope(TypeCheckState& state) noexcept -> void;
[[nodiscard]] auto register_binding(TypeCheckState& state, std::uint32_t name_id, Type* type, bool is_mut,
                                    const core::SourceRange& range) noexcept -> bool;
[[nodiscard]] auto lookup_binding(TypeCheckState& state, std::uint32_t name_id) noexcept -> const LocalBinding*;

// Expressions (defined in expr.cpp and call.cpp).
[[nodiscard]] auto check_expression(TypeCheckState& state, const ast::Expr& expr, const Type* expected) noexcept -> Type*;
auto check_call_expression(TypeCheckState& state, const ast::Expr& expr, const Type* expected) noexcept -> Type*;
auto check_method_call_expression(TypeCheckState& state, const ast::Expr& expr, const Type* expected) noexcept -> Type*;
auto check_field_expression(TypeCheckState& state, const ast::Expr& expr) noexcept -> Type*;
auto check_index_expression(TypeCheckState& state, const ast::Expr& expr) noexcept -> Type*;
[[nodiscard]] auto resolve_value_name(TypeCheckState& state, std::uint32_t name_id,
                                      const core::SourceRange& range) noexcept -> Type*;

// Effects and unsafe (defined in effects.cpp).
auto check_call_effects(TypeCheckState& state, std::uint32_t required_mask, const core::SourceRange& range) noexcept -> void;
auto require_panic_effect(TypeCheckState& state, const core::SourceRange& range) noexcept -> void;
auto check_unsafe_operation(TypeCheckState& state, std::uint32_t required_authority,
                            const core::SourceRange& range) noexcept -> void;
auto check_unsafe_fn_contract(TypeCheckState& state, const ast::FnDecl& decl) noexcept -> void;
auto check_impl_effect_narrowing(TypeCheckState& state, const ast::ImplDecl& decl) noexcept -> void;
auto check_operator_effect_restriction(TypeCheckState& state, const ast::ImplDecl& decl) noexcept -> void;
[[nodiscard]] auto conversion_kind_for(std::uint32_t name_id) noexcept -> ConversionKind;
[[nodiscard]] auto check_conversion_method(TypeCheckState& state, ConversionKind kind, const Type* source,
                                           const Type* target, const core::SourceRange& range) noexcept -> bool;

// Patterns and match (defined in match.cpp).
auto check_match_expression(TypeCheckState& state, const ast::Expr& match_expr, const Type* expected) noexcept -> Type*;
auto check_pattern_shape(TypeCheckState& state, const ast::Pattern& pattern, const Type* scrutinee) noexcept -> void;

}

// CEP:ID: SEMA-002
