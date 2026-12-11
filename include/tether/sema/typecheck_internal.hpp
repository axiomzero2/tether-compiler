// CEP:FILE: include/tether/sema/typecheck_internal.hpp
// CEP:WHAT: Internal analysis state, declaration tables, and cross-unit helper contracts shared by the three type-checker translation units.
// CEP:WHY: The checker is split across typecheck.cpp (entry, walk, model, scopes), typecheck_types.cpp (canonical types, decl registration, visibility, conversions), and typecheck_expr.cpp (statements, expressions, patterns, effects); they share one state object and one deterministic helper surface.
// CEP:CLASS: CC
// CEP:STATUS: complete
// CEP:FAILURE: none; the header declares contracts only; failures surface as diagnostics through the state sink.
// CEP:ASSUMES: one state per check() invocation, arena-backed and freed with the arena; vectors inside the state are bounded by the module size and the instantiation budget (core/limits.hpp).
// CEP:COST: one arena allocation per state and per canonical type; vector growth bounded by module size.
// CEP:EVIDENCE: unit tests tests/unit/sema/typecheck_test.cpp.

#pragma once

#include <cstdint>
#include <vector>

#include "tether/ast/ast.hpp"
#include "tether/core/arena.hpp"
#include "tether/core/diag.hpp"
#include "tether/sema/multifile.hpp"
#include "tether/sema/types.hpp"

namespace tether::sema {

// Decl-index tags: two high bits name the owning declaration table.
inline constexpr std::uint32_t kDeclTagStruct = 0x0U << 30U;
inline constexpr std::uint32_t kDeclTagEnum = 0x1U << 30U;
inline constexpr std::uint32_t kDeclTagUnion = 0x2U << 30U;
inline constexpr std::uint32_t kDeclTagTrait = 0x3U << 30U;
inline constexpr std::uint32_t kDeclTagMask = 0x3U << 30U;
inline constexpr std::uint32_t kDeclIndexMask = (1U << 30U) - 1U;

// Canonical types carry the fn effects mask in const_value (types.hpp has no
// dedicated field); consumers must read it only for TypeKind::fn_ptr.
inline constexpr std::uint32_t kFnTypeEffectsShift = 0U;

// Receiver forms (Param::self_kind); shared with the parser's encoding.
inline constexpr std::uint8_t kSelfKindByValue = 0U;
inline constexpr std::uint8_t kSelfKindSharedRef = 1U;
inline constexpr std::uint8_t kSelfKindMutRef = 2U;

// Visibility forms (low byte of FnDecl/StructDecl/... visibility), shared with
// the parser: private=0, pub=1, pub(crate)=2, pub(super)=3, pub(in path)=4.
inline constexpr std::uint32_t kVisibilityFormMask = 0xFFU;
inline constexpr std::uint32_t kVisibilityPrivate = 0U;
inline constexpr std::uint32_t kVisibilityPub = 1U;
inline constexpr std::uint32_t kVisibilityPubCrate = 2U;
inline constexpr std::uint32_t kVisibilityPubSuper = 3U;
inline constexpr std::uint32_t kVisibilityPubIn = 4U;

struct StructInfo {
    std::uint32_t name_id = 0;
    std::uint32_t file_id = 0;
    bool is_tuple = false;
    bool is_copy = false;
    bool has_repr = false;
    bool has_destructor = false;
    std::uint32_t visibility = 0;
    std::uint32_t module_depth = 0;
    std::uint32_t generic_count = 0;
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
    std::uint32_t file_id = 0;
    bool non_exhaustive = false;
    bool has_repr = false;
    std::uint32_t visibility = 0;
    std::uint32_t module_depth = 0;
    std::uint32_t generic_count = 0;
    std::vector<std::uint32_t> generic_names{};
    std::vector<EnumVariantInfo> variants{};
};

struct UnionInfo {
    std::uint32_t name_id = 0;
    std::uint32_t file_id = 0;
    bool has_repr = false;
    std::uint32_t visibility = 0;
    std::uint32_t module_depth = 0;
    std::vector<std::uint32_t> field_name_ids{};
    std::vector<Type*> field_types{};
};

struct TraitInfo {
    std::uint32_t name_id = 0;
    std::uint32_t file_id = 0;
    std::uint32_t visibility = 0;
    std::uint32_t module_depth = 0;
    std::vector<const ast::FnDecl*> methods{};
};

struct ImplInfo {
    std::uint32_t trait_name_id = 0;
    bool has_trait = false;
    Type* target = nullptr;
    std::uint32_t module_depth = 0;
    std::vector<const ast::FnDecl*> methods{};
};

struct AliasInfo {
    std::uint32_t name_id = 0;
    std::uint32_t file_id = 0;
    Type* target = nullptr;
    std::uint32_t visibility = 0;
    std::uint32_t module_depth = 0;
    std::uint32_t generic_count = 0;
};

struct ValueInfo {
    std::uint32_t name_id = 0;
    std::uint32_t file_id = 0;
    Type* type = nullptr;
    bool is_mut = false;
    std::uint32_t visibility = 0;
    std::uint32_t module_depth = 0;
};

struct FunctionInfo {
    std::uint32_t name_id = 0;
    std::uint32_t file_id = 0;
    const ast::FnDecl* decl = nullptr;
    Type* return_type = nullptr;
    std::uint32_t effects_mask = 0;
    std::uint32_t authorities_mask = 0;
    // Method context: null target for free functions; methods resolve through
    // their owner target type and declared receiver form.
    Type* method_target = nullptr;
    std::uint8_t self_kind = kSelfKindByValue;
    bool is_method = false;
    std::uint32_t visibility = 0;
    std::uint32_t module_depth = 0;
};

struct GenericParamInfo {
    std::uint32_t name_id = 0;
    bool is_const = false;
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
    std::vector<GenericParamInfo> generic_params{};
    const FunctionInfo* current_function = nullptr;
    Type* current_impl_target = nullptr;
    // Multi-file program context: the validated CrossFileModel and the file
    // currently being registered or checked; cross-file visibility gates
    // compare declaration file ids against it.
    const CrossFileModel* cross_file = nullptr;
    std::uint32_t current_file_id = 0;
    std::uint32_t unsafe_context = 0;
    std::uint32_t loop_depth = 0;
    std::uint32_t module_depth = 0;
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

// Emission, equivalence, and type helpers (defined in typecheck.cpp / typecheck_types.cpp).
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
[[nodiscard]] auto fn_type_effects(const Type* type) noexcept -> std::uint32_t;
[[nodiscard]] auto is_result_like(TypeCheckState& state, const Type* type, Type** unwrapped) noexcept -> bool;
auto check_visible(TypeCheckState& state, std::uint32_t visibility, std::uint32_t decl_depth,
                   const core::SourceRange& range) noexcept -> void;
auto check_cross_file_access(TypeCheckState& state, std::uint32_t decl_file_id, std::uint32_t visibility,
                             const core::SourceRange& range) noexcept -> void;
[[nodiscard]] auto canonical_single(TypeCheckState& state, Type candidate) noexcept -> Type*;
[[nodiscard]] auto canonical_composite(TypeCheckState& state, Type candidate, Type* const* arguments,
                                       std::uint32_t argument_count) noexcept -> Type*;
[[nodiscard]] auto primitive_scalar(TypeCheckState& state, TypeKind kind) noexcept -> Type*;
[[nodiscard]] auto mismatch_diag(TypeCheckState& state, const core::SourceRange& range) noexcept -> Type*;
auto count_instantiation(TypeCheckState& state) noexcept -> void;

// Statements, blocks, and scopes (defined in typecheck.cpp and typecheck_expr.cpp).
auto check_statement(TypeCheckState& state, const ast::Node& statement) noexcept -> void;
auto check_block(TypeCheckState& state, const ast::Block& block, const Type* expected) noexcept -> Type*;
auto push_scope(TypeCheckState& state) noexcept -> void;
auto pop_scope(TypeCheckState& state) noexcept -> void;
[[nodiscard]] auto register_binding(TypeCheckState& state, std::uint32_t name_id, Type* type, bool is_mut,
                                    const core::SourceRange& range) noexcept -> bool;
[[nodiscard]] auto lookup_binding(TypeCheckState& state, std::uint32_t name_id) noexcept -> const LocalBinding*;

// Expressions, calls, and intrinsics (defined in typecheck_expr.cpp).
[[nodiscard]] auto check_expression(TypeCheckState& state, const ast::Expr& expr, const Type* expected) noexcept -> Type*;
auto check_call_expression(TypeCheckState& state, const ast::Expr& expr, const Type* expected) noexcept -> Type*;
auto check_method_call_expression(TypeCheckState& state, const ast::Expr& expr, const Type* expected) noexcept -> Type*;
auto check_field_expression(TypeCheckState& state, const ast::Expr& expr) noexcept -> Type*;
auto check_index_expression(TypeCheckState& state, const ast::Expr& expr) noexcept -> Type*;
[[nodiscard]] auto resolve_value_name(TypeCheckState& state, std::uint32_t name_id,
                                      const core::SourceRange& range) noexcept -> Type*;
[[nodiscard]] auto resolve_function(TypeCheckState& state, std::uint32_t name_id) noexcept -> const FunctionInfo*;
[[nodiscard]] auto resolve_global(TypeCheckState& state, std::uint32_t name_id) noexcept -> const ValueInfo*;

// Effects, unsafe, and explicit conversions (defined in typecheck.cpp and typecheck_expr.cpp).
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

// Patterns and match (defined in typecheck.cpp and typecheck_expr.cpp).
auto check_match_expression(TypeCheckState& state, const ast::Expr& match_expr, const Type* expected) noexcept -> Type*;
auto check_pattern_shape(TypeCheckState& state, const ast::Pattern& pattern, Type* scrutinee) noexcept -> void;

// Declaration registration (defined in typecheck_types.cpp).
auto register_function_declaration(TypeCheckState& state, const ast::FnDecl& decl, bool register_global_name) noexcept -> void;
auto register_struct_declaration(TypeCheckState& state, const ast::StructDecl& decl) noexcept -> void;
auto register_enum_declaration(TypeCheckState& state, const ast::EnumDecl& decl) noexcept -> void;
auto register_union_declaration(TypeCheckState& state, const ast::UnionDecl& decl) noexcept -> void;
auto register_trait_declaration(TypeCheckState& state, const ast::TraitDecl& decl) noexcept -> void;
auto register_impl_declaration(TypeCheckState& state, const ast::ImplDecl& decl) noexcept -> void;
auto register_alias_declaration(TypeCheckState& state, const ast::TypeAliasDecl& decl) noexcept -> void;
auto register_global_value(TypeCheckState& state, const ast::VarDecl& decl) noexcept -> void;
auto add_module_name(TypeCheckState& state, std::uint32_t name_id, const core::SourceRange& range) noexcept -> void;
auto check_lifetime_declarations(TypeCheckState& state, const ast::TypeExpr* type_expr,
                                 std::uint32_t lifetime_mask) noexcept -> void;
auto check_sized_position(TypeCheckState& state, const Type* type,
                          const core::SourceRange& range) noexcept -> void;
[[nodiscard]] auto bounds_satisfied(TypeCheckState& state, const ast::FnDecl& decl,
                                    Type* const* arguments, std::uint32_t argument_count) noexcept -> bool;

}

// CEP:ID: SEMA-002
