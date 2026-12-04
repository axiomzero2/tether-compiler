// CEP:FILE: tests/unit/sema/typecheck_harness.hpp
// CEP:WHAT: Shared AST-building harness for the sema typecheck unit programs: stable user-name interning, an arena fixture with a counting sink, builders for every type, expression, pattern, statement, and declaration node the cases need, and the accept/reject verdicts that drive the real TypeChecker pipeline.
// CEP:WHY: typecheck_test.cpp and typecheck_reserved_test.cpp pin the same sema rules through the same in-memory AST vocabulary (TTH-003/TTH-007/TTH-015/TTH-016); one header keeps both programs' fixtures identical so their evidence stays comparable while each program keeps its own case table and main.
// CEP:CLASS: CC
// CEP:STATUS: complete
// CEP:FAILURE: verdicts abort through the standard assert path (-UNDEBUG); builders return a null pointer array only for empty input lists, which is the AST contract for "no elements".
// CEP:ASSUMES: each test program includes this header exactly once; user name ids start at kFirstUserNameId per names.hpp; the parser front end is a separate stage with its own suite, so cases assemble modules directly through the arena.
// CEP:COST: one arena allocation per built node; the whole harness adds microseconds per case.
// CEP:EVIDENCE: both typecheck unit programs compile warning-clean under the repository flag set and pass every registered case.

#pragma once

#include <cassert>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <string>
#include <utility>
#include <vector>

#include "tether/core/arena.hpp"
#include "tether/core/diag.hpp"
#include "tether/core/diag_sink.hpp"
#include "tether/core/limits.hpp"
#include "tether/sema/names.hpp"
#include "tether/sema/typecheck.hpp"
#include "tether/sema/typecheck_internal.hpp"

namespace tether::sema_test {

namespace ast = tether::ast;
namespace core = tether::core;
namespace sema = tether::sema;
namespace builtin = tether::sema::builtin;

// User identifiers intern at kFirstUserNameId and above (names.hpp); the table
// hands out one stable id per spelling for the whole process run.
inline auto user_id(const std::string& spelling) -> std::uint32_t {
    static std::vector<std::pair<std::string, std::uint32_t>> table;
    for (const std::pair<std::string, std::uint32_t>& entry : table) {
        if (entry.first == spelling) {
            return entry.second;
        }
    }
    const std::uint32_t fresh = builtin::kFirstUserNameId + static_cast<std::uint32_t>(table.size());
    table.emplace_back(spelling, fresh);
    return fresh;
}

constexpr std::size_t kFixtureArenaBytes = 1U << 22U;
constexpr std::size_t kBudgetArenaBytes = 1U << 25U;
constexpr std::uint32_t kBudgetLetCount = core::k_max_instantiations + 1U;

struct Fixture {
    std::vector<std::byte> storage{};
    core::BumpArena arena{};
    core::CountingSink sink{};

    explicit Fixture(std::size_t bytes = kFixtureArenaBytes) : storage(bytes) {
        arena.reserve(std::span<std::byte>(storage.data(), storage.size()));
    }

    [[nodiscard]] auto seen(core::DiagId id) const -> bool {
        for (const core::Diagnostic& diagnostic : sink.diagnostics()) {
            if (diagnostic.id == id) {
                return true;
            }
        }
        return false;
    }
};

template <typename T>
auto pointer_array(core::BumpArena& arena, const std::vector<T*>& items) noexcept -> T** {
    if (items.empty()) {
        return nullptr;
    }
    auto** out = static_cast<T**>(arena.allocate(items.size() * sizeof(T*), alignof(T*)));
    for (std::size_t index = 0U; index < items.size(); index += 1U) {
        out[index] = items[index];
    }
    return out;
}

// --- type expressions.

inline auto t_path(core::BumpArena& arena, std::uint32_t name) -> ast::TypeExpr* {
    ast::TypeExpr* type = arena.make<ast::TypeExpr>();
    type->kind = ast::NodeKind::type_path;
    type->name_id = name;
    return type;
}

inline auto t_generic(core::BumpArena& arena, std::uint32_t name, const std::vector<ast::TypeExpr*>& args) -> ast::TypeExpr* {
    ast::TypeExpr* type = arena.make<ast::TypeExpr>();
    type->kind = ast::NodeKind::type_generic;
    type->name_id = name;
    type->args = pointer_array(arena, args);
    type->arg_count = static_cast<std::uint32_t>(args.size());
    return type;
}

inline auto t_ref(core::BumpArena& arena, ast::TypeExpr* element, bool is_mut) -> ast::TypeExpr* {
    ast::TypeExpr* type = arena.make<ast::TypeExpr>();
    type->kind = ast::NodeKind::type_ref;
    type->element = element;
    type->is_mut = is_mut;
    return type;
}

inline auto t_array(core::BumpArena& arena, ast::TypeExpr* element, std::uint64_t length) -> ast::TypeExpr* {
    ast::TypeExpr* type = arena.make<ast::TypeExpr>();
    type->kind = ast::NodeKind::type_array;
    type->element = element;
    type->const_value = length;
    return type;
}

inline auto t_tuple(core::BumpArena& arena, const std::vector<ast::TypeExpr*>& elements) -> ast::TypeExpr* {
    ast::TypeExpr* type = arena.make<ast::TypeExpr>();
    type->kind = ast::NodeKind::type_tuple;
    type->args = pointer_array(arena, elements);
    type->arg_count = static_cast<std::uint32_t>(elements.size());
    return type;
}

inline auto t_fn(core::BumpArena& arena, ast::TypeExpr* result, const std::vector<ast::TypeExpr*>& params) -> ast::TypeExpr* {
    ast::TypeExpr* type = arena.make<ast::TypeExpr>();
    type->kind = ast::NodeKind::type_fn_ptr;
    type->element = result;
    type->args = pointer_array(arena, params);
    type->arg_count = static_cast<std::uint32_t>(params.size());
    return type;
}

// --- expressions.

inline auto e_node(core::BumpArena& arena, ast::NodeKind kind) -> ast::Expr* {
    ast::Expr* expr = arena.make<ast::Expr>();
    expr->kind = kind;
    return expr;
}

inline auto e_literal(core::BumpArena& arena, std::uint64_t value, std::uint32_t suffix_id) -> ast::Expr* {
    ast::Expr* expr = e_node(arena, ast::NodeKind::expr_literal);
    expr->literal_kind = builtin::kLiteralBaseInteger | (suffix_id << builtin::kLiteralKindShift);
    expr->integer_value = value;
    return expr;
}

inline auto e_bool(core::BumpArena& arena, bool value) -> ast::Expr* {
    ast::Expr* expr = e_node(arena, ast::NodeKind::expr_literal);
    expr->literal_kind = value ? builtin::kLiteralBaseTrue : builtin::kLiteralBaseFalse;
    return expr;
}

inline auto e_null(core::BumpArena& arena) -> ast::Expr* {
    ast::Expr* expr = e_node(arena, ast::NodeKind::expr_literal);
    expr->literal_kind = builtin::kLiteralBaseNull;
    return expr;
}

inline auto e_ident(core::BumpArena& arena, std::uint32_t name_id) -> ast::Expr* {
    ast::Expr* expr = e_node(arena, ast::NodeKind::expr_ident);
    expr->name_id = name_id;
    return expr;
}

inline auto e_binary(core::BumpArena& arena, ast::BinaryOp op, ast::Expr* lhs, ast::Expr* rhs) -> ast::Expr* {
    ast::Expr* expr = e_node(arena, ast::NodeKind::expr_binary);
    expr->binary_op = static_cast<std::uint8_t>(op);
    expr->lhs = lhs;
    expr->rhs = rhs;
    return expr;
}

inline auto e_call(core::BumpArena& arena, ast::Expr* callee, const std::vector<ast::Expr*>& args) -> ast::Expr* {
    ast::Expr* expr = e_node(arena, ast::NodeKind::expr_call);
    expr->callee = callee;
    expr->args = pointer_array(arena, args);
    expr->arg_count = static_cast<std::uint32_t>(args.size());
    return expr;
}

inline auto e_call_named(core::BumpArena& arena, std::uint32_t callee_id, const std::vector<ast::Expr*>& args) -> ast::Expr* {
    return e_call(arena, e_ident(arena, callee_id), args);
}

inline auto e_generic_call(core::BumpArena& arena, std::uint32_t callee_id, const std::vector<ast::Expr*>& args,
                           const std::vector<ast::TypeExpr*>& generic_args) -> ast::Expr* {
    ast::Expr* expr = e_call_named(arena, callee_id, args);
    expr->as_type = t_generic(arena, callee_id, generic_args);
    return expr;
}

inline auto e_method(core::BumpArena& arena, ast::Expr* receiver, std::uint32_t method_id,
                     const std::vector<ast::Expr*>& args) -> ast::Expr* {
    ast::Expr* expr = e_node(arena, ast::NodeKind::expr_method_call);
    expr->callee = receiver;
    expr->name_id = method_id;
    expr->args = pointer_array(arena, args);
    expr->arg_count = static_cast<std::uint32_t>(args.size());
    return expr;
}

// Conversion methods carry their target type as the explicit generic argument.
inline auto e_conversion(core::BumpArena& arena, ast::Expr* receiver, std::uint32_t method_id,
                         ast::TypeExpr* target) -> ast::Expr* {
    ast::Expr* expr = e_method(arena, receiver, method_id, {});
    expr->as_type = target;
    return expr;
}

inline auto e_field(core::BumpArena& arena, ast::Expr* base, std::uint32_t field_id) -> ast::Expr* {
    ast::Expr* expr = e_node(arena, ast::NodeKind::expr_field);
    expr->lhs = base;
    expr->name_id = field_id;
    return expr;
}

inline auto e_index(core::BumpArena& arena, ast::Expr* base, ast::Expr* index) -> ast::Expr* {
    ast::Expr* expr = e_node(arena, ast::NodeKind::expr_index);
    expr->lhs = base;
    expr->rhs = index;
    return expr;
}

inline auto e_unary(core::BumpArena& arena, ast::UnaryOp op, ast::Expr* operand) -> ast::Expr* {
    ast::Expr* expr = e_node(arena, ast::NodeKind::expr_unary);
    expr->unary_op = static_cast<std::uint8_t>(op);
    expr->lhs = operand;
    return expr;
}

inline auto e_return(core::BumpArena& arena, ast::Expr* value) -> ast::Expr* {
    ast::Expr* expr = e_node(arena, ast::NodeKind::expr_return);
    expr->lhs = value;
    return expr;
}

inline auto e_unsafe_block(core::BumpArena& arena, ast::Block* body) -> ast::Expr* {
    ast::Expr* expr = e_node(arena, ast::NodeKind::expr_unsafe);
    expr->body = body;
    return expr;
}

inline auto e_question(core::BumpArena& arena, ast::Expr* operand) -> ast::Expr* {
    ast::Expr* expr = e_node(arena, ast::NodeKind::expr_question);
    expr->lhs = operand;
    return expr;
}

inline auto e_struct_literal(core::BumpArena& arena, std::uint32_t struct_id,
                             const std::vector<std::pair<std::uint32_t, ast::Expr*>>& fields) -> ast::Expr* {
    ast::Expr* expr = e_node(arena, ast::NodeKind::expr_struct);
    expr->name_id = struct_id;
    std::vector<ast::Expr*> args{};
    for (const std::pair<std::uint32_t, ast::Expr*>& field : fields) {
        ast::Expr* pair = e_node(arena, ast::NodeKind::expr_assign);
        pair->lhs = e_ident(arena, field.first);
        pair->rhs = field.second;
        args.push_back(pair);
    }
    expr->args = pointer_array(arena, args);
    expr->arg_count = static_cast<std::uint32_t>(args.size());
    return expr;
}

inline auto e_tuple(core::BumpArena& arena, const std::vector<ast::Expr*>& elements) -> ast::Expr* {
    ast::Expr* expr = e_node(arena, ast::NodeKind::expr_tuple);
    expr->args = pointer_array(arena, elements);
    expr->arg_count = static_cast<std::uint32_t>(elements.size());
    return expr;
}

inline auto e_array(core::BumpArena& arena, const std::vector<ast::Expr*>& elements) -> ast::Expr* {
    ast::Expr* expr = e_node(arena, ast::NodeKind::expr_array);
    expr->args = pointer_array(arena, elements);
    expr->arg_count = static_cast<std::uint32_t>(elements.size());
    return expr;
}

inline auto e_match(core::BumpArena& arena, ast::Expr* scrutinee,
                    const std::vector<std::pair<ast::Pattern*, ast::Expr*>>& arms) -> ast::Expr* {
    ast::Expr* expr = e_node(arena, ast::NodeKind::expr_match);
    expr->lhs = scrutinee;
    std::vector<ast::MatchArm*> arm_nodes{};
    for (const std::pair<ast::Pattern*, ast::Expr*>& arm : arms) {
        ast::MatchArm* node = arena.make<ast::MatchArm>();
        node->pattern = arm.first;
        node->body = arm.second;
        arm_nodes.push_back(node);
    }
    expr->arms = pointer_array(arena, arm_nodes);
    expr->arm_count = static_cast<std::uint32_t>(arm_nodes.size());
    return expr;
}

// --- patterns.

inline auto p_wildcard(core::BumpArena& arena) -> ast::Pattern* {
    ast::Pattern* pattern = arena.make<ast::Pattern>();
    pattern->kind = ast::NodeKind::pattern_wildcard;
    return pattern;
}

inline auto p_binding(core::BumpArena& arena, std::uint32_t name_id, bool is_mut = false) -> ast::Pattern* {
    ast::Pattern* pattern = arena.make<ast::Pattern>();
    pattern->kind = ast::NodeKind::pattern_binding;
    pattern->name_id = name_id;
    pattern->is_mut = is_mut;
    return pattern;
}

inline auto p_path(core::BumpArena& arena, std::uint32_t variant_id) -> ast::Pattern* {
    ast::Pattern* pattern = arena.make<ast::Pattern>();
    pattern->kind = ast::NodeKind::pattern_path;
    pattern->name_id = variant_id;
    return pattern;
}

inline auto p_struct(core::BumpArena& arena, const std::vector<std::pair<std::uint32_t, ast::Pattern*>>& fields) -> ast::Pattern* {
    ast::Pattern* pattern = arena.make<ast::Pattern>();
    pattern->kind = ast::NodeKind::pattern_struct;
    std::vector<ast::Pattern*> subs{};
    std::vector<std::uint32_t> names{};
    for (const std::pair<std::uint32_t, ast::Pattern*>& field : fields) {
        names.push_back(field.first);
        subs.push_back(field.second);
    }
    pattern->fields = pointer_array(arena, subs);
    pattern->field_count = static_cast<std::uint32_t>(subs.size());
    if (!names.empty()) {
        auto* stored = static_cast<std::uint32_t*>(arena.allocate(names.size() * sizeof(std::uint32_t), alignof(std::uint32_t)));
        for (std::size_t index = 0U; index < names.size(); index += 1U) {
            stored[index] = names[index];
        }
        pattern->field_names = stored;
    }
    return pattern;
}

// --- statements and declarations.

inline auto s_block(core::BumpArena& arena, const std::vector<ast::Node*>& statements,
                    ast::Expr* tail = nullptr) -> ast::Block* {
    ast::Block* block = arena.make<ast::Block>();
    block->kind = ast::NodeKind::block;
    block->statements = pointer_array(arena, statements);
    block->statement_count = static_cast<std::uint32_t>(statements.size());
    block->tail_expr = tail;
    return block;
}

inline auto s_let(core::BumpArena& arena, std::uint32_t name_id, ast::TypeExpr* declared,
                  ast::Expr* initializer, bool is_mut = false) -> ast::Node* {
    ast::VarDecl* decl = arena.make<ast::VarDecl>();
    decl->kind = ast::NodeKind::var_decl;
    decl->name_id = name_id;
    decl->declared_type = declared;
    decl->initializer = initializer;
    decl->is_mut = is_mut;
    return decl;
}

inline auto s_let_pattern(core::BumpArena& arena, ast::Pattern* pattern, ast::TypeExpr* declared,
                          ast::Expr* initializer) -> ast::Node* {
    ast::VarDecl* decl = arena.make<ast::VarDecl>();
    decl->kind = ast::NodeKind::var_decl;
    decl->pattern = pattern;
    decl->declared_type = declared;
    decl->initializer = initializer;
    return decl;
}

inline auto d_param(core::BumpArena& arena, std::uint32_t name_id, ast::TypeExpr* type, bool is_mut = false) -> ast::Param* {
    ast::Param* param = arena.make<ast::Param>();
    param->kind = ast::NodeKind::param;
    param->name_id = name_id;
    param->type = type;
    param->is_mut = is_mut;
    return param;
}

inline auto d_self_param(core::BumpArena& arena) -> ast::Param* {
    ast::Param* param = arena.make<ast::Param>();
    param->kind = ast::NodeKind::param;
    param->name_id = builtin::kValueSelf;
    param->is_self = true;
    return param;
}

inline auto d_generic(core::BumpArena& arena, std::uint32_t name_id,
                      const std::vector<ast::TypeExpr*>& bounds = {}, bool is_const = false) -> ast::GenericParam* {
    ast::GenericParam* param = arena.make<ast::GenericParam>();
    param->kind = ast::NodeKind::param;
    param->name_id = name_id;
    param->bounds = pointer_array(arena, bounds);
    param->bound_count = static_cast<std::uint32_t>(bounds.size());
    param->is_const = is_const;
    return param;
}

inline auto d_fn(core::BumpArena& arena, std::uint32_t name_id, const std::vector<ast::Param*>& params,
                 ast::TypeExpr* return_type, ast::Block* body, std::uint32_t effects_mask = 0U,
                 bool is_extern = false, const std::vector<ast::GenericParam*>& generics = {}) -> ast::Node* {
    ast::FnDecl* decl = arena.make<ast::FnDecl>();
    decl->kind = ast::NodeKind::function_decl;
    decl->name_id = name_id;
    decl->params = pointer_array(arena, params);
    decl->param_count = static_cast<std::uint32_t>(params.size());
    decl->return_type = return_type;
    decl->generics = pointer_array(arena, generics);
    decl->generic_count = static_cast<std::uint32_t>(generics.size());
    decl->body = body;
    decl->effects_mask = effects_mask;
    decl->is_extern = is_extern;
    return decl;
}

inline auto d_field(core::BumpArena& arena, std::uint32_t name_id, ast::TypeExpr* type) -> ast::Field* {
    ast::Field* field = arena.make<ast::Field>();
    field->kind = ast::NodeKind::field;
    field->name_id = name_id;
    field->type = type;
    return field;
}

inline auto d_copy_attribute(core::BumpArena& arena) -> ast::AttributeList {
    ast::Attribute* attribute = arena.make<ast::Attribute>();
    attribute->kind = ast::NodeKind::module;
    attribute->name_id = builtin::kAttrCopy;
    ast::AttributeList list{};
    auto** items = static_cast<ast::Attribute**>(arena.allocate(sizeof(ast::Attribute*), alignof(ast::Attribute*)));
    items[0] = attribute;
    list.items = items;
    list.count = 1U;
    return list;
}

inline auto d_struct(core::BumpArena& arena, std::uint32_t name_id,
                     const std::vector<std::pair<std::uint32_t, ast::TypeExpr*>>& fields,
                     bool is_copy = false, bool is_tuple = false) -> ast::Node* {
    ast::StructDecl* decl = arena.make<ast::StructDecl>();
    decl->kind = ast::NodeKind::struct_decl;
    decl->name_id = name_id;
    std::vector<ast::Field*> field_nodes{};
    for (const std::pair<std::uint32_t, ast::TypeExpr*>& field : fields) {
        field_nodes.push_back(d_field(arena, field.first, field.second));
    }
    decl->fields = pointer_array(arena, field_nodes);
    decl->field_count = static_cast<std::uint32_t>(field_nodes.size());
    decl->is_tuple_struct = is_tuple;
    if (is_copy) {
        decl->attributes = d_copy_attribute(arena);
    }
    return decl;
}

inline auto d_variant(core::BumpArena& arena, std::uint32_t name_id,
                      const std::vector<ast::TypeExpr*>& payloads) -> ast::EnumVariant* {
    ast::EnumVariant* variant = arena.make<ast::EnumVariant>();
    variant->kind = ast::NodeKind::enum_variant;
    variant->name_id = name_id;
    variant->payload_types = pointer_array(arena, payloads);
    variant->payload_count = static_cast<std::uint32_t>(payloads.size());
    return variant;
}

inline auto d_enum(core::BumpArena& arena, std::uint32_t name_id,
                   const std::vector<ast::EnumVariant*>& variants,
                   const std::vector<ast::GenericParam*>& generics = {}) -> ast::Node* {
    ast::EnumDecl* decl = arena.make<ast::EnumDecl>();
    decl->kind = ast::NodeKind::enum_decl;
    decl->name_id = name_id;
    decl->variants = pointer_array(arena, variants);
    decl->variant_count = static_cast<std::uint32_t>(variants.size());
    decl->generics = pointer_array(arena, generics);
    decl->generic_count = static_cast<std::uint32_t>(generics.size());
    return decl;
}

inline auto d_alias(core::BumpArena& arena, std::uint32_t name_id, ast::TypeExpr* target) -> ast::Node* {
    ast::TypeAliasDecl* decl = arena.make<ast::TypeAliasDecl>();
    decl->kind = ast::NodeKind::type_alias;
    decl->name_id = name_id;
    decl->target = target;
    return decl;
}

inline auto d_impl(core::BumpArena& arena, std::uint32_t trait_id, ast::TypeExpr* target,
                   const std::vector<ast::Node*>& methods) -> ast::Node* {
    ast::ImplDecl* decl = arena.make<ast::ImplDecl>();
    decl->kind = ast::NodeKind::impl_decl;
    decl->trait_name_id = trait_id;
    decl->target_type = target;
    decl->has_trait = trait_id != 0U;
    std::vector<ast::FnDecl*> method_decls{};
    for (ast::Node* method : methods) {
        method_decls.push_back(static_cast<ast::FnDecl*>(method));
    }
    decl->methods = pointer_array(arena, method_decls);
    decl->method_count = static_cast<std::uint32_t>(method_decls.size());
    return decl;
}

inline auto d_trait(core::BumpArena& arena, std::uint32_t name_id) -> ast::Node* {
    ast::TraitDecl* decl = arena.make<ast::TraitDecl>();
    decl->kind = ast::NodeKind::trait_decl;
    decl->name_id = name_id;
    return decl;
}

inline auto d_mod(core::BumpArena& arena, std::uint32_t name_id, const std::vector<ast::Node*>& items) -> ast::Node* {
    ast::ModDecl* decl = arena.make<ast::ModDecl>();
    decl->kind = ast::NodeKind::mod_decl;
    decl->name_id = name_id;
    decl->items = pointer_array(arena, items);
    decl->item_count = static_cast<std::uint32_t>(items.size());
    return decl;
}

inline auto d_const(core::BumpArena& arena, std::uint32_t name_id, ast::TypeExpr* declared, ast::Expr* init) -> ast::Node* {
    ast::VarDecl* decl = arena.make<ast::VarDecl>();
    decl->kind = ast::NodeKind::const_decl;
    decl->name_id = name_id;
    decl->declared_type = declared;
    decl->initializer = init;
    decl->is_const = true;
    return decl;
}

inline auto d_static(core::BumpArena& arena, std::uint32_t name_id, ast::TypeExpr* declared, ast::Expr* init) -> ast::Node* {
    ast::VarDecl* decl = arena.make<ast::VarDecl>();
    decl->kind = ast::NodeKind::static_decl;
    decl->name_id = name_id;
    decl->declared_type = declared;
    decl->initializer = init;
    decl->is_static = true;
    return decl;
}

inline auto make_module(core::BumpArena& arena, const std::vector<ast::Node*>& items) -> ast::Module* {
    ast::Module* module = arena.make<ast::Module>();
    module->kind = ast::NodeKind::module;
    module->items = pointer_array(arena, items);
    module->item_count = static_cast<std::uint32_t>(items.size());
    return module;
}

// --- verdicts.

inline auto expect_accept(Fixture& fixture, ast::Module& module) -> void {
    sema::TypeChecker checker(fixture.arena, fixture.sink);
    const bool accepted = checker.check(module);
    if (!accepted || !fixture.sink.diagnostics().empty()) {
        for (const core::Diagnostic& diagnostic : fixture.sink.diagnostics()) {
            std::printf("      unexpected diag id=%u\n", static_cast<unsigned>(diagnostic.id));
        }
    }
    assert(accepted);
    assert(checker.error_count() == 0U);
    assert(fixture.sink.diagnostics().empty());
}

inline auto expect_reject(Fixture& fixture, ast::Module& module, core::DiagId id) -> void {
    sema::TypeChecker checker(fixture.arena, fixture.sink);
    const bool accepted = checker.check(module);
    if (accepted || !fixture.seen(id)) {
        for (const core::Diagnostic& diagnostic : fixture.sink.diagnostics()) {
            std::printf("      expected id=%u, saw id=%u\n", static_cast<unsigned>(id),
                        static_cast<unsigned>(diagnostic.id));
        }
    }
    assert(!accepted);
    assert(fixture.seen(id));
}

// Shorthand primitive type ids.
inline auto t_unit(core::BumpArena& arena) -> ast::TypeExpr* {
    ast::TypeExpr* type = arena.make<ast::TypeExpr>();
    type->kind = ast::NodeKind::type_unit;
    return type;
}

inline auto u32_type(core::BumpArena& arena) -> ast::TypeExpr* { return t_path(arena, builtin::kTypeU32); }
inline auto u64_type(core::BumpArena& arena) -> ast::TypeExpr* { return t_path(arena, builtin::kTypeU64); }
inline auto u8_type(core::BumpArena& arena) -> ast::TypeExpr* { return t_path(arena, builtin::kTypeU8); }
inline auto i32_type(core::BumpArena& arena) -> ast::TypeExpr* { return t_path(arena, builtin::kTypeI32); }
inline auto f32_type(core::BumpArena& arena) -> ast::TypeExpr* { return t_path(arena, builtin::kTypeF32); }

inline auto e_u32(core::BumpArena& arena, std::uint64_t value) -> ast::Expr* { return e_literal(arena, value, builtin::kTypeU32); }
inline auto e_u64(core::BumpArena& arena, std::uint64_t value) -> ast::Expr* { return e_literal(arena, value, builtin::kTypeU64); }
inline auto e_u8(core::BumpArena& arena, std::uint64_t value) -> ast::Expr* { return e_literal(arena, value, builtin::kTypeU8); }
inline auto e_f32(core::BumpArena& arena, std::uint64_t value) -> ast::Expr* { return e_literal(arena, value, builtin::kTypeF32); }

} // namespace tether::sema_test
