// CEP:FILE: tests/unit/sema/typecheck_test.cpp
// CEP:WHAT: Assert-based unit tests for the cold sema type checker: canonical types, name resolution, explicit conversions, effects, match exhaustiveness, unsafe authority, and the CheckedProgram contract.
// CEP:WHY: Every acceptance and rejection rule of TTH-003/TTH-007/TTH-015/TTH-016 that sema owns must be pinned by a named case; the suite is the evidence contract for the stage.
// CEP:CLASS: CC
// CEP:STATUS: complete
// CEP:FAILURE: a failed assertion aborts the binary through the standard assert path (-UNDEBUG); no silent substitutions exist.
// CEP:ASSUMES: cases build in-memory AST modules directly through the arena (the parser front end is a separate stage with its own suite) and run the real TypeChecker::check pipeline per module; user name ids start at kFirstUserNameId per names.hpp.
// CEP:COST: microseconds per case; each case owns a fresh arena and sink; the instantiation-budget case is bounded by k_max_instantiations.
// CEP:EVIDENCE: main() prints one pass line per case and exits zero only when every assertion holds.

#include <cassert>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <string>
#include <utility>
#include <vector>

#include "../test_case.hpp"

#include "tether/core/arena.hpp"
#include "tether/core/diag.hpp"
#include "tether/core/diag_sink.hpp"
#include "tether/core/limits.hpp"
#include "tether/sema/names.hpp"
#include "tether/sema/typecheck.hpp"
#include "tether/sema/typecheck_internal.hpp"

namespace {

namespace ast = tether::ast;
namespace core = tether::core;
namespace sema = tether::sema;
namespace builtin = tether::sema::builtin;

// ---------------------------------------------------------------------------
// Harness: name table, sink, fixture, builders.
// ---------------------------------------------------------------------------

// User identifiers intern at kFirstUserNameId and above (names.hpp); the table
// hands out one stable id per spelling for the whole process run.
auto user_id(const std::string& spelling) -> std::uint32_t {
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

auto t_path(core::BumpArena& arena, std::uint32_t name) -> ast::TypeExpr* {
    ast::TypeExpr* type = arena.make<ast::TypeExpr>();
    type->kind = ast::NodeKind::type_path;
    type->name_id = name;
    return type;
}

auto t_generic(core::BumpArena& arena, std::uint32_t name, const std::vector<ast::TypeExpr*>& args) -> ast::TypeExpr* {
    ast::TypeExpr* type = arena.make<ast::TypeExpr>();
    type->kind = ast::NodeKind::type_generic;
    type->name_id = name;
    type->args = pointer_array(arena, args);
    type->arg_count = static_cast<std::uint32_t>(args.size());
    return type;
}

auto t_ref(core::BumpArena& arena, ast::TypeExpr* element, bool is_mut) -> ast::TypeExpr* {
    ast::TypeExpr* type = arena.make<ast::TypeExpr>();
    type->kind = ast::NodeKind::type_ref;
    type->element = element;
    type->is_mut = is_mut;
    return type;
}

auto t_array(core::BumpArena& arena, ast::TypeExpr* element, std::uint64_t length) -> ast::TypeExpr* {
    ast::TypeExpr* type = arena.make<ast::TypeExpr>();
    type->kind = ast::NodeKind::type_array;
    type->element = element;
    type->const_value = length;
    return type;
}

auto t_tuple(core::BumpArena& arena, const std::vector<ast::TypeExpr*>& elements) -> ast::TypeExpr* {
    ast::TypeExpr* type = arena.make<ast::TypeExpr>();
    type->kind = ast::NodeKind::type_tuple;
    type->args = pointer_array(arena, elements);
    type->arg_count = static_cast<std::uint32_t>(elements.size());
    return type;
}

auto t_fn(core::BumpArena& arena, ast::TypeExpr* result, const std::vector<ast::TypeExpr*>& params) -> ast::TypeExpr* {
    ast::TypeExpr* type = arena.make<ast::TypeExpr>();
    type->kind = ast::NodeKind::type_fn_ptr;
    type->element = result;
    type->args = pointer_array(arena, params);
    type->arg_count = static_cast<std::uint32_t>(params.size());
    return type;
}

// --- expressions.

auto e_node(core::BumpArena& arena, ast::NodeKind kind) -> ast::Expr* {
    ast::Expr* expr = arena.make<ast::Expr>();
    expr->kind = kind;
    return expr;
}

auto e_literal(core::BumpArena& arena, std::uint64_t value, std::uint32_t suffix_id) -> ast::Expr* {
    ast::Expr* expr = e_node(arena, ast::NodeKind::expr_literal);
    expr->literal_kind = builtin::kLiteralBaseInteger | (suffix_id << builtin::kLiteralKindShift);
    expr->integer_value = value;
    return expr;
}

auto e_bool(core::BumpArena& arena, bool value) -> ast::Expr* {
    ast::Expr* expr = e_node(arena, ast::NodeKind::expr_literal);
    expr->literal_kind = value ? builtin::kLiteralBaseTrue : builtin::kLiteralBaseFalse;
    return expr;
}

auto e_null(core::BumpArena& arena) -> ast::Expr* {
    ast::Expr* expr = e_node(arena, ast::NodeKind::expr_literal);
    expr->literal_kind = builtin::kLiteralBaseNull;
    return expr;
}

auto e_ident(core::BumpArena& arena, std::uint32_t name_id) -> ast::Expr* {
    ast::Expr* expr = e_node(arena, ast::NodeKind::expr_ident);
    expr->name_id = name_id;
    return expr;
}

auto e_binary(core::BumpArena& arena, ast::BinaryOp op, ast::Expr* lhs, ast::Expr* rhs) -> ast::Expr* {
    ast::Expr* expr = e_node(arena, ast::NodeKind::expr_binary);
    expr->binary_op = static_cast<std::uint8_t>(op);
    expr->lhs = lhs;
    expr->rhs = rhs;
    return expr;
}

auto e_call(core::BumpArena& arena, ast::Expr* callee, const std::vector<ast::Expr*>& args) -> ast::Expr* {
    ast::Expr* expr = e_node(arena, ast::NodeKind::expr_call);
    expr->callee = callee;
    expr->args = pointer_array(arena, args);
    expr->arg_count = static_cast<std::uint32_t>(args.size());
    return expr;
}

auto e_call_named(core::BumpArena& arena, std::uint32_t callee_id, const std::vector<ast::Expr*>& args) -> ast::Expr* {
    return e_call(arena, e_ident(arena, callee_id), args);
}

auto e_generic_call(core::BumpArena& arena, std::uint32_t callee_id, const std::vector<ast::Expr*>& args,
                    const std::vector<ast::TypeExpr*>& generic_args) -> ast::Expr* {
    ast::Expr* expr = e_call_named(arena, callee_id, args);
    expr->as_type = t_generic(arena, callee_id, generic_args);
    return expr;
}

auto e_method(core::BumpArena& arena, ast::Expr* receiver, std::uint32_t method_id,
              const std::vector<ast::Expr*>& args) -> ast::Expr* {
    ast::Expr* expr = e_node(arena, ast::NodeKind::expr_method_call);
    expr->callee = receiver;
    expr->name_id = method_id;
    expr->args = pointer_array(arena, args);
    expr->arg_count = static_cast<std::uint32_t>(args.size());
    return expr;
}

// Conversion methods carry their target type as the explicit generic argument.
auto e_conversion(core::BumpArena& arena, ast::Expr* receiver, std::uint32_t method_id,
                  ast::TypeExpr* target) -> ast::Expr* {
    ast::Expr* expr = e_method(arena, receiver, method_id, {});
    expr->as_type = target;
    return expr;
}

auto e_field(core::BumpArena& arena, ast::Expr* base, std::uint32_t field_id) -> ast::Expr* {
    ast::Expr* expr = e_node(arena, ast::NodeKind::expr_field);
    expr->lhs = base;
    expr->name_id = field_id;
    return expr;
}

auto e_index(core::BumpArena& arena, ast::Expr* base, ast::Expr* index) -> ast::Expr* {
    ast::Expr* expr = e_node(arena, ast::NodeKind::expr_index);
    expr->lhs = base;
    expr->rhs = index;
    return expr;
}

auto e_unary(core::BumpArena& arena, ast::UnaryOp op, ast::Expr* operand) -> ast::Expr* {
    ast::Expr* expr = e_node(arena, ast::NodeKind::expr_unary);
    expr->unary_op = static_cast<std::uint8_t>(op);
    expr->lhs = operand;
    return expr;
}

auto e_return(core::BumpArena& arena, ast::Expr* value) -> ast::Expr* {
    ast::Expr* expr = e_node(arena, ast::NodeKind::expr_return);
    expr->lhs = value;
    return expr;
}

auto e_unsafe_block(core::BumpArena& arena, ast::Block* body) -> ast::Expr* {
    ast::Expr* expr = e_node(arena, ast::NodeKind::expr_unsafe);
    expr->body = body;
    return expr;
}

auto e_question(core::BumpArena& arena, ast::Expr* operand) -> ast::Expr* {
    ast::Expr* expr = e_node(arena, ast::NodeKind::expr_question);
    expr->lhs = operand;
    return expr;
}

auto e_struct_literal(core::BumpArena& arena, std::uint32_t struct_id,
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

auto e_tuple(core::BumpArena& arena, const std::vector<ast::Expr*>& elements) -> ast::Expr* {
    ast::Expr* expr = e_node(arena, ast::NodeKind::expr_tuple);
    expr->args = pointer_array(arena, elements);
    expr->arg_count = static_cast<std::uint32_t>(elements.size());
    return expr;
}

auto e_array(core::BumpArena& arena, const std::vector<ast::Expr*>& elements) -> ast::Expr* {
    ast::Expr* expr = e_node(arena, ast::NodeKind::expr_array);
    expr->args = pointer_array(arena, elements);
    expr->arg_count = static_cast<std::uint32_t>(elements.size());
    return expr;
}

auto e_match(core::BumpArena& arena, ast::Expr* scrutinee,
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

auto p_wildcard(core::BumpArena& arena) -> ast::Pattern* {
    ast::Pattern* pattern = arena.make<ast::Pattern>();
    pattern->kind = ast::NodeKind::pattern_wildcard;
    return pattern;
}

auto p_binding(core::BumpArena& arena, std::uint32_t name_id, bool is_mut = false) -> ast::Pattern* {
    ast::Pattern* pattern = arena.make<ast::Pattern>();
    pattern->kind = ast::NodeKind::pattern_binding;
    pattern->name_id = name_id;
    pattern->is_mut = is_mut;
    return pattern;
}

auto p_path(core::BumpArena& arena, std::uint32_t variant_id) -> ast::Pattern* {
    ast::Pattern* pattern = arena.make<ast::Pattern>();
    pattern->kind = ast::NodeKind::pattern_path;
    pattern->name_id = variant_id;
    return pattern;
}

auto p_struct(core::BumpArena& arena, const std::vector<std::pair<std::uint32_t, ast::Pattern*>>& fields) -> ast::Pattern* {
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

auto s_block(core::BumpArena& arena, const std::vector<ast::Node*>& statements,
             ast::Expr* tail = nullptr) -> ast::Block* {
    ast::Block* block = arena.make<ast::Block>();
    block->kind = ast::NodeKind::block;
    block->statements = pointer_array(arena, statements);
    block->statement_count = static_cast<std::uint32_t>(statements.size());
    block->tail_expr = tail;
    return block;
}

auto s_let(core::BumpArena& arena, std::uint32_t name_id, ast::TypeExpr* declared,
           ast::Expr* initializer, bool is_mut = false) -> ast::Node* {
    ast::VarDecl* decl = arena.make<ast::VarDecl>();
    decl->kind = ast::NodeKind::var_decl;
    decl->name_id = name_id;
    decl->declared_type = declared;
    decl->initializer = initializer;
    decl->is_mut = is_mut;
    return decl;
}

auto s_let_pattern(core::BumpArena& arena, ast::Pattern* pattern, ast::TypeExpr* declared,
                   ast::Expr* initializer) -> ast::Node* {
    ast::VarDecl* decl = arena.make<ast::VarDecl>();
    decl->kind = ast::NodeKind::var_decl;
    decl->pattern = pattern;
    decl->declared_type = declared;
    decl->initializer = initializer;
    return decl;
}

auto d_param(core::BumpArena& arena, std::uint32_t name_id, ast::TypeExpr* type, bool is_mut = false) -> ast::Param* {
    ast::Param* param = arena.make<ast::Param>();
    param->kind = ast::NodeKind::param;
    param->name_id = name_id;
    param->type = type;
    param->is_mut = is_mut;
    return param;
}

auto d_self_param(core::BumpArena& arena) -> ast::Param* {
    ast::Param* param = arena.make<ast::Param>();
    param->kind = ast::NodeKind::param;
    param->name_id = builtin::kValueSelf;
    param->is_self = true;
    return param;
}

auto d_generic(core::BumpArena& arena, std::uint32_t name_id,
               const std::vector<ast::TypeExpr*>& bounds = {}, bool is_const = false) -> ast::GenericParam* {
    ast::GenericParam* param = arena.make<ast::GenericParam>();
    param->kind = ast::NodeKind::param;
    param->name_id = name_id;
    param->bounds = pointer_array(arena, bounds);
    param->bound_count = static_cast<std::uint32_t>(bounds.size());
    param->is_const = is_const;
    return param;
}

auto d_fn(core::BumpArena& arena, std::uint32_t name_id, const std::vector<ast::Param*>& params,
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

auto d_field(core::BumpArena& arena, std::uint32_t name_id, ast::TypeExpr* type) -> ast::Field* {
    ast::Field* field = arena.make<ast::Field>();
    field->kind = ast::NodeKind::field;
    field->name_id = name_id;
    field->type = type;
    return field;
}

auto d_copy_attribute(core::BumpArena& arena) -> ast::AttributeList {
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

auto d_struct(core::BumpArena& arena, std::uint32_t name_id,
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

auto d_variant(core::BumpArena& arena, std::uint32_t name_id,
               const std::vector<ast::TypeExpr*>& payloads) -> ast::EnumVariant* {
    ast::EnumVariant* variant = arena.make<ast::EnumVariant>();
    variant->kind = ast::NodeKind::enum_variant;
    variant->name_id = name_id;
    variant->payload_types = pointer_array(arena, payloads);
    variant->payload_count = static_cast<std::uint32_t>(payloads.size());
    return variant;
}

auto d_enum(core::BumpArena& arena, std::uint32_t name_id,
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

auto d_alias(core::BumpArena& arena, std::uint32_t name_id, ast::TypeExpr* target) -> ast::Node* {
    ast::TypeAliasDecl* decl = arena.make<ast::TypeAliasDecl>();
    decl->kind = ast::NodeKind::type_alias;
    decl->name_id = name_id;
    decl->target = target;
    return decl;
}

auto d_impl(core::BumpArena& arena, std::uint32_t trait_id, ast::TypeExpr* target,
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

auto d_trait(core::BumpArena& arena, std::uint32_t name_id) -> ast::Node* {
    ast::TraitDecl* decl = arena.make<ast::TraitDecl>();
    decl->kind = ast::NodeKind::trait_decl;
    decl->name_id = name_id;
    return decl;
}

auto d_mod(core::BumpArena& arena, std::uint32_t name_id, const std::vector<ast::Node*>& items) -> ast::Node* {
    ast::ModDecl* decl = arena.make<ast::ModDecl>();
    decl->kind = ast::NodeKind::mod_decl;
    decl->name_id = name_id;
    decl->items = pointer_array(arena, items);
    decl->item_count = static_cast<std::uint32_t>(items.size());
    return decl;
}

auto d_const(core::BumpArena& arena, std::uint32_t name_id, ast::TypeExpr* declared, ast::Expr* init) -> ast::Node* {
    ast::VarDecl* decl = arena.make<ast::VarDecl>();
    decl->kind = ast::NodeKind::const_decl;
    decl->name_id = name_id;
    decl->declared_type = declared;
    decl->initializer = init;
    decl->is_const = true;
    return decl;
}

auto d_static(core::BumpArena& arena, std::uint32_t name_id, ast::TypeExpr* declared, ast::Expr* init) -> ast::Node* {
    ast::VarDecl* decl = arena.make<ast::VarDecl>();
    decl->kind = ast::NodeKind::static_decl;
    decl->name_id = name_id;
    decl->declared_type = declared;
    decl->initializer = init;
    decl->is_static = true;
    return decl;
}

auto make_module(core::BumpArena& arena, const std::vector<ast::Node*>& items) -> ast::Module* {
    ast::Module* module = arena.make<ast::Module>();
    module->kind = ast::NodeKind::module;
    module->items = pointer_array(arena, items);
    module->item_count = static_cast<std::uint32_t>(items.size());
    return module;
}

// --- verdicts.

auto expect_accept(Fixture& fixture, ast::Module& module) -> void {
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

auto expect_reject(Fixture& fixture, ast::Module& module, core::DiagId id) -> void {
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
auto t_unit(core::BumpArena& arena) -> ast::TypeExpr* {
    ast::TypeExpr* type = arena.make<ast::TypeExpr>();
    type->kind = ast::NodeKind::type_unit;
    return type;
}

auto u32_type(core::BumpArena& arena) -> ast::TypeExpr* { return t_path(arena, builtin::kTypeU32); }
auto u64_type(core::BumpArena& arena) -> ast::TypeExpr* { return t_path(arena, builtin::kTypeU64); }
auto u8_type(core::BumpArena& arena) -> ast::TypeExpr* { return t_path(arena, builtin::kTypeU8); }
auto i32_type(core::BumpArena& arena) -> ast::TypeExpr* { return t_path(arena, builtin::kTypeI32); }
auto f32_type(core::BumpArena& arena) -> ast::TypeExpr* { return t_path(arena, builtin::kTypeF32); }

auto e_u32(core::BumpArena& arena, std::uint64_t value) -> ast::Expr* { return e_literal(arena, value, builtin::kTypeU32); }
auto e_u64(core::BumpArena& arena, std::uint64_t value) -> ast::Expr* { return e_literal(arena, value, builtin::kTypeU64); }
auto e_u8(core::BumpArena& arena, std::uint64_t value) -> ast::Expr* { return e_literal(arena, value, builtin::kTypeU8); }
auto e_f32(core::BumpArena& arena, std::uint64_t value) -> ast::Expr* { return e_literal(arena, value, builtin::kTypeF32); }

// ---------------------------------------------------------------------------
// Cases.
// ---------------------------------------------------------------------------

// CEP:WHAT: Fully annotated declarations, calls, and assignments are accepted.
void case_explicit_decls_accept() {
    Fixture fx;
    const std::uint32_t add = user_id("add");
    const std::uint32_t main = user_id("main");
    const std::uint32_t a = user_id("a");
    const std::uint32_t b = user_id("b");
    const std::uint32_t x = user_id("x");
    ast::Node* add_fn = d_fn(fx.arena, add, {d_param(fx.arena, a, u32_type(fx.arena)), d_param(fx.arena, b, u32_type(fx.arena))},
                             u32_type(fx.arena), s_block(fx.arena, {e_return(fx.arena, e_binary(fx.arena, ast::BinaryOp::add, e_ident(fx.arena, a), e_ident(fx.arena, b)))}));
    ast::Node* main_fn = d_fn(fx.arena, main, {}, t_unit(fx.arena),
                              s_block(fx.arena, {s_let(fx.arena, x, u32_type(fx.arena), e_call_named(fx.arena, add, {e_u32(fx.arena, 1U), e_u32(fx.arena, 2U)}))}));
    expect_accept(fx, *make_module(fx.arena, {add_fn, main_fn}));
}

// CEP:WHAT: A let without an annotation is rejected even with a fully typed initializer.
void case_missing_type_reject() {
    Fixture fx;
    const std::uint32_t main = user_id("main");
    const std::uint32_t x = user_id("x");
    ast::Node* main_fn = d_fn(fx.arena, main, {}, t_unit(fx.arena),
                              s_block(fx.arena, {s_let(fx.arena, x, nullptr, e_u32(fx.arena, 1U))}));
    expect_reject(fx, *make_module(fx.arena, {main_fn}), core::DiagId::type_no_inference);
}

// CEP:WHAT: Returning a value from a function with no return annotation is rejected.
void case_missing_return_type_reject() {
    Fixture fx;
    const std::uint32_t main = user_id("main");
    ast::Node* main_fn = d_fn(fx.arena, main, {}, nullptr,
                              s_block(fx.arena, {e_return(fx.arena, e_u32(fx.arena, 1U))}));
    expect_reject(fx, *make_module(fx.arena, {main_fn}), core::DiagId::type_mismatch);
}

// CEP:WHAT: Signed-to-unsigned assignment is rejected as an implicit conversion.
void case_signed_unsigned_assign_reject() {
    Fixture fx;
    const std::uint32_t main = user_id("main");
    const std::uint32_t x = user_id("x");
    ast::Node* main_fn = d_fn(fx.arena, main, {}, t_unit(fx.arena),
                              s_block(fx.arena, {s_let(fx.arena, x, u32_type(fx.arena), e_literal(fx.arena, 1U, builtin::kTypeI32))}));
    expect_reject(fx, *make_module(fx.arena, {main_fn}), core::DiagId::type_implicit_conversion);
}

// CEP:WHAT: Type aliases resolve transparently to their target for assignment and calls.
void case_alias_transparent_accept() {
    Fixture fx;
    const std::uint32_t main = user_id("main");
    const std::uint32_t width = user_id("Width");
    const std::uint32_t x = user_id("x");
    ast::Node* alias = d_alias(fx.arena, width, u32_type(fx.arena));
    ast::Node* main_fn = d_fn(fx.arena, main, {}, t_unit(fx.arena),
                              s_block(fx.arena, {s_let(fx.arena, x, t_path(fx.arena, width), e_u32(fx.arena, 1U))}));
    expect_accept(fx, *make_module(fx.arena, {alias, main_fn}));
}

// CEP:WHAT: Newtype-style structs with identical payloads remain distinct nominals.
void case_newtype_distinct_reject() {
    Fixture fx;
    const std::uint32_t main = user_id("main");
    const std::uint32_t meters = user_id("Meters");
    const std::uint32_t feet = user_id("Feet");
    const std::uint32_t value = user_id("v");
    const std::uint32_t m = user_id("m");
    const std::uint32_t f = user_id("f");
    ast::Node* meters_struct = d_struct(fx.arena, meters, {{value, f32_type(fx.arena)}}, true, true);
    ast::Node* feet_struct = d_struct(fx.arena, feet, {{value, f32_type(fx.arena)}}, true, true);
    ast::Node* main_fn = d_fn(fx.arena, main, {}, t_unit(fx.arena),
                              s_block(fx.arena, {s_let(fx.arena, m, t_path(fx.arena, meters),
                                                       e_struct_literal(fx.arena, meters, {{value, e_f32(fx.arena, 3U)}})),
                                                 s_let(fx.arena, f, t_path(fx.arena, feet), e_ident(fx.arena, m))}));
    expect_reject(fx, *make_module(fx.arena, {meters_struct, feet_struct, main_fn}), core::DiagId::type_mismatch);
}

// CEP:WHAT: Tuples compare structurally; equal element types are the same type.
void case_tuple_structural_accept() {
    Fixture fx;
    const std::uint32_t main = user_id("main");
    const std::uint32_t pair = user_id("pair");
    ast::Node* main_fn = d_fn(fx.arena, main, {}, t_unit(fx.arena),
                              s_block(fx.arena, {s_let(fx.arena, pair,
                                                       t_tuple(fx.arena, {u32_type(fx.arena), t_path(fx.arena, builtin::kTypeBool)}),
                                                       e_tuple(fx.arena, {e_u32(fx.arena, 1U), e_bool(fx.arena, true)}))}));
    expect_accept(fx, *make_module(fx.arena, {main_fn}));
}

// CEP:WHAT: Named structs with identical field lists remain distinct nominals.
void case_identical_field_structs_reject() {
    Fixture fx;
    const std::uint32_t main = user_id("main");
    const std::uint32_t point_a = user_id("PointA");
    const std::uint32_t point_b = user_id("PointB");
    const std::uint32_t px = user_id("px");
    const std::uint32_t py = user_id("py");
    const std::uint32_t a = user_id("a");
    const std::uint32_t b = user_id("b");
    ast::Node* first = d_struct(fx.arena, point_a, {{px, u32_type(fx.arena)}, {py, u32_type(fx.arena)}}, true);
    ast::Node* second = d_struct(fx.arena, point_b, {{px, u32_type(fx.arena)}, {py, u32_type(fx.arena)}}, true);
    ast::Node* main_fn = d_fn(fx.arena, main, {}, t_unit(fx.arena),
                              s_block(fx.arena, {s_let(fx.arena, a, t_path(fx.arena, point_a),
                                                       e_struct_literal(fx.arena, point_a, {{px, e_u32(fx.arena, 1U)}, {py, e_u32(fx.arena, 2U)}})),
                                                 s_let(fx.arena, b, t_path(fx.arena, point_b), e_ident(fx.arena, a))}));
    expect_reject(fx, *make_module(fx.arena, {first, second, main_fn}), core::DiagId::type_mismatch);
}

// CEP:WHAT: A generic type used without its explicit arguments is rejected.
void case_missing_generic_args_reject() {
    Fixture fx;
    const std::uint32_t main = user_id("main");
    const std::uint32_t box = user_id("Box");
    const std::uint32_t t = user_id("T");
    const std::uint32_t inner = user_id("v");
    const std::uint32_t b = user_id("b");
    ast::Node* box_struct = d_struct(fx.arena, box, {{inner, t_path(fx.arena, t)}}, false, false);
    static_cast<ast::StructDecl*>(box_struct)->generics = pointer_array(fx.arena, std::vector<ast::GenericParam*>{d_generic(fx.arena, t)});
    static_cast<ast::StructDecl*>(box_struct)->generic_count = 1U;
    ast::Node* main_fn = d_fn(fx.arena, main, {}, t_unit(fx.arena),
                              s_block(fx.arena, {s_let(fx.arena, b, t_path(fx.arena, box), nullptr)}));
    expect_reject(fx, *make_module(fx.arena, {box_struct, main_fn}), core::DiagId::type_generic_argument_required);
}

// CEP:WHAT: An unknown type name is rejected.
void case_unknown_type_reject() {
    Fixture fx;
    const std::uint32_t main = user_id("main");
    const std::uint32_t bogus = user_id("Bogus");
    const std::uint32_t x = user_id("x");
    ast::Node* main_fn = d_fn(fx.arena, main, {}, t_unit(fx.arena),
                              s_block(fx.arena, {s_let(fx.arena, x, t_path(fx.arena, bogus), e_u32(fx.arena, 1U))}));
    expect_reject(fx, *make_module(fx.arena, {main_fn}), core::DiagId::type_unknown);
}

// CEP:WHAT: A generic call with explicit arguments checks the declared bounds; without the impl the bound is unsatisfied.
void case_unchecked_generic_bound_reject() {
    const std::uint32_t main = user_id("main");
    const std::uint32_t shout = user_id("Shout");
    const std::uint32_t cat = user_id("Cat");
    const std::uint32_t loudest = user_id("loudest");
    const std::uint32_t t = user_id("T");
    const std::uint32_t v = user_id("v");
    const std::uint32_t c = user_id("c");

    Fixture accepting;
    ast::Node* trait = d_trait(accepting.arena, shout);
    ast::Node* cat_struct = d_struct(accepting.arena, cat, {});
    ast::Node* impl = d_impl(accepting.arena, shout, t_path(accepting.arena, cat), {});
    ast::Node* loudest_fn = d_fn(accepting.arena, loudest, {d_param(accepting.arena, v, t_path(accepting.arena, t))},
                                 t_path(accepting.arena, t),
                                 s_block(accepting.arena, {e_return(accepting.arena, e_ident(accepting.arena, v))}),
                                 0U, false, {d_generic(accepting.arena, t, {t_path(accepting.arena, shout)})});
    std::vector<ast::Node*> statements{
        s_let(accepting.arena, c, t_path(accepting.arena, cat), e_struct_literal(accepting.arena, cat, {})),
        s_let(accepting.arena, user_id("r"), t_path(accepting.arena, cat),
              e_generic_call(accepting.arena, loudest, {e_ident(accepting.arena, c)}, {t_path(accepting.arena, cat)})),
    };
    ast::Node* caller = d_fn(accepting.arena, main, {}, t_unit(accepting.arena), s_block(accepting.arena, statements));
    expect_accept(accepting, *make_module(accepting.arena, {trait, cat_struct, impl, loudest_fn, caller}));

    Fixture rejecting;
    ast::Node* trait2 = d_trait(rejecting.arena, shout);
    ast::Node* cat_struct2 = d_struct(rejecting.arena, cat, {});
    ast::Node* loudest_fn2 = d_fn(rejecting.arena, loudest, {d_param(rejecting.arena, v, t_path(rejecting.arena, t))},
                                  t_path(rejecting.arena, t),
                                  s_block(rejecting.arena, {e_return(rejecting.arena, e_ident(rejecting.arena, v))}),
                                  0U, false, {d_generic(rejecting.arena, t, {t_path(rejecting.arena, shout)})});
    ast::Node* caller2 = d_fn(rejecting.arena, main, {}, t_unit(rejecting.arena),
                              s_block(rejecting.arena, {s_let(rejecting.arena, c, t_path(rejecting.arena, cat),
                                                              e_struct_literal(rejecting.arena, cat, {})),
                                                        s_let(rejecting.arena, user_id("r"), t_path(rejecting.arena, cat),
                                                              e_generic_call(rejecting.arena, loudest, {e_ident(rejecting.arena, c)},
                                                                             {t_path(rejecting.arena, cat)}))}));
    expect_reject(rejecting, *make_module(rejecting.arena, {trait2, cat_struct2, loudest_fn2, caller2}),
                  core::DiagId::type_mismatch);
}

// CEP:WHAT: Two impls of the same trait for the same target are rejected.
void case_duplicate_impl_reject() {
    Fixture fx;
    const std::uint32_t shout = user_id("Shout");
    const std::uint32_t cat = user_id("Cat");
    ast::Node* trait = d_trait(fx.arena, shout);
    ast::Node* cat_struct = d_struct(fx.arena, cat, {});
    ast::Node* first = d_impl(fx.arena, shout, t_path(fx.arena, cat), {});
    ast::Node* second = d_impl(fx.arena, shout, t_path(fx.arena, cat), {});
    expect_reject(fx, *make_module(fx.arena, {trait, cat_struct, first, second}), core::DiagId::name_duplicate);
}

// CEP:WHAT: copy() requires a trivially-copyable or #[derive(Copy)] type.
void case_copy_non_copy_reject() {
    Fixture fx;
    const std::uint32_t main = user_id("main");
    const std::uint32_t buffer = user_id("Buffer");
    const std::uint32_t data = user_id("data");
    const std::uint32_t buf = user_id("buf");
    const std::uint32_t copied = user_id("copied");
    ast::Node* buffer_struct = d_struct(fx.arena, buffer, {{data, u32_type(fx.arena)}});
    ast::Node* main_fn = d_fn(fx.arena, main, {}, t_unit(fx.arena),
                              s_block(fx.arena, {s_let(fx.arena, buf, t_path(fx.arena, buffer),
                                                       e_struct_literal(fx.arena, buffer, {{data, e_u32(fx.arena, 1U)}})),
                                                 s_let(fx.arena, copied, t_path(fx.arena, buffer),
                                                       e_call_named(fx.arena, builtin::kFnCopy, {e_ident(fx.arena, buf)}))}));
    expect_reject(fx, *make_module(fx.arena, {buffer_struct, main_fn}), core::DiagId::type_mismatch);

    Fixture trivial;
    const std::uint32_t y = user_id("y");
    ast::Node* accept_fn = d_fn(trivial.arena, main, {}, t_unit(trivial.arena),
                                s_block(trivial.arena, {s_let(trivial.arena, y, u32_type(trivial.arena),
                                                              e_call_named(trivial.arena, builtin::kFnCopy, {e_u32(trivial.arena, 5U)}))}));
    expect_accept(trivial, *make_module(trivial.arena, {accept_fn}));
}

// CEP:WHAT: borrow/borrow_mut/reborrow/reborrow_mut produce reference types and end_borrow ends them.
void case_borrow_family_accept() {
    Fixture fx;
    const std::uint32_t main = user_id("main");
    const std::uint32_t x = user_id("x");
    const std::uint32_t shared = user_id("r");
    const std::uint32_t mutable_ref = user_id("m");
    const std::uint32_t shared2 = user_id("r2");
    const std::uint32_t mutable_ref2 = user_id("m2");
    ast::TypeExpr* shared_ref = t_ref(fx.arena, u32_type(fx.arena), false);
    ast::TypeExpr* mutable_ref_type = t_ref(fx.arena, u32_type(fx.arena), true);
    std::vector<ast::Node*> statements{
        s_let(fx.arena, x, u32_type(fx.arena), e_u32(fx.arena, 1U), true),
        s_let(fx.arena, shared, shared_ref, e_call_named(fx.arena, builtin::kFnBorrow, {e_ident(fx.arena, x)})),
        s_let(fx.arena, mutable_ref, mutable_ref_type, e_call_named(fx.arena, builtin::kFnBorrowMut, {e_ident(fx.arena, x)})),
        s_let(fx.arena, shared2, shared_ref, e_call_named(fx.arena, builtin::kFnReborrow, {e_ident(fx.arena, shared)})),
        s_let(fx.arena, mutable_ref2, mutable_ref_type, e_call_named(fx.arena, builtin::kFnReborrowMut, {e_ident(fx.arena, mutable_ref)})),
        e_call_named(fx.arena, builtin::kFnEndBorrow, {e_ident(fx.arena, shared)}),
        e_call_named(fx.arena, builtin::kFnEndBorrow, {e_ident(fx.arena, mutable_ref)}),
    };
    ast::Node* main_fn = d_fn(fx.arena, main, {}, t_unit(fx.arena), s_block(fx.arena, statements));
    expect_accept(fx, *make_module(fx.arena, {main_fn}));
}

// CEP:WHAT: end_borrow consumes a reference, not an owned value.
void case_end_borrow_reject() {
    Fixture fx;
    const std::uint32_t main = user_id("main");
    const std::uint32_t x = user_id("x");
    ast::Node* main_fn = d_fn(fx.arena, main, {}, t_unit(fx.arena),
                              s_block(fx.arena, {s_let(fx.arena, x, u32_type(fx.arena), e_u32(fx.arena, 1U)),
                                                 e_call_named(fx.arena, builtin::kFnEndBorrow, {e_ident(fx.arena, x)})}));
    expect_reject(fx, *make_module(fx.arena, {main_fn}), core::DiagId::type_mismatch);
}

// CEP:WHAT: checked_ and wrapping_ arithmetic methods typecheck against the operand type.
void case_checked_wrapping_arith_accept() {
    Fixture fx;
    const std::uint32_t main = user_id("main");
    const std::uint32_t x = user_id("x");
    const std::uint32_t y = user_id("y");
    const std::uint32_t z = user_id("z");
    const std::uint32_t w = user_id("w");
    const std::uint32_t checked_add = builtin::arith_method_id(builtin::kArithPrefixChecked, builtin::kArithOpAdd);
    const std::uint32_t wrapping_add = builtin::arith_method_id(builtin::kArithPrefixWrapping, builtin::kArithOpAdd);
    const std::uint32_t saturating_mul = builtin::arith_method_id(builtin::kArithPrefixSaturating, builtin::kArithOpMul);
    const std::uint32_t overflowing_sub = builtin::arith_method_id(builtin::kArithPrefixOverflowing, builtin::kArithOpSub);
    ast::Node* main_fn = d_fn(fx.arena, main, {}, t_unit(fx.arena),
                              s_block(fx.arena, {s_let(fx.arena, x, u32_type(fx.arena), e_u32(fx.arena, 4U)),
                                                 s_let(fx.arena, y, u32_type(fx.arena), e_u32(fx.arena, 5U)),
                                                 s_let(fx.arena, z, u32_type(fx.arena), e_method(fx.arena, e_ident(fx.arena, x), checked_add, {e_ident(fx.arena, y)})),
                                                 s_let(fx.arena, w, u32_type(fx.arena), e_method(fx.arena, e_ident(fx.arena, x), wrapping_add, {e_ident(fx.arena, y)})),
                                                 s_let(fx.arena, user_id("s"), u32_type(fx.arena), e_method(fx.arena, e_ident(fx.arena, x), saturating_mul, {e_ident(fx.arena, y)})),
                                                 s_let(fx.arena, user_id("o"), u32_type(fx.arena), e_method(fx.arena, e_ident(fx.arena, y), overflowing_sub, {e_ident(fx.arena, x)}))}));
    expect_accept(fx, *make_module(fx.arena, {main_fn}));
}

// CEP:WHAT: Explicit conversion methods accept their legal source/target combinations and reject the rest.
void case_conversion_method_typing() {
    const std::uint32_t main = user_id("main");
    const std::uint32_t big = user_id("big");
    const std::uint32_t small = user_id("small");
    const std::uint32_t narrowed = user_id("narrowed");
    const std::uint32_t widened = user_id("widened");
    const std::uint32_t checked = user_id("checked");

    Fixture accepting;
    std::vector<ast::Node*> statements{
        s_let(accepting.arena, big, u64_type(accepting.arena), e_u64(accepting.arena, 300U)),
        s_let(accepting.arena, small, u8_type(accepting.arena),
              e_conversion(accepting.arena, e_ident(accepting.arena, big), builtin::kMethodTruncInto, u8_type(accepting.arena))),
        s_let(accepting.arena, widened, u64_type(accepting.arena),
              e_conversion(accepting.arena, e_ident(accepting.arena, small), builtin::kMethodFrom, u64_type(accepting.arena))),
        s_let(accepting.arena, checked, t_tuple(accepting.arena, {u8_type(accepting.arena), t_path(accepting.arena, builtin::kTypeBool)}),
              e_conversion(accepting.arena, e_ident(accepting.arena, big), builtin::kMethodTryFrom, u8_type(accepting.arena))),
    };
    ast::Node* accept_fn = d_fn(accepting.arena, main, {}, t_unit(accepting.arena), s_block(accepting.arena, statements));
    expect_accept(accepting, *make_module(accepting.arena, {accept_fn}));

    Fixture rejecting;
    ast::Node* reject_fn = d_fn(rejecting.arena, main, {}, t_unit(rejecting.arena),
                                s_block(rejecting.arena, {s_let(rejecting.arena, big, u8_type(rejecting.arena), e_u8(rejecting.arena, 3U)),
                                                          s_let(rejecting.arena, narrowed, u64_type(rejecting.arena),
                                                                e_conversion(rejecting.arena, e_ident(rejecting.arena, big), builtin::kMethodTruncInto, u64_type(rejecting.arena)))}));
    expect_reject(rejecting, *make_module(rejecting.arena, {reject_fn}), core::DiagId::type_mismatch);
}

// CEP:WHAT: Mixed signedness and mixed numeric families are rejected at the operator.
void case_mixed_signedness_reject() {
    Fixture fx;
    const std::uint32_t main = user_id("main");
    const std::uint32_t x = user_id("x");
    const std::uint32_t y = user_id("y");
    const std::uint32_t z = user_id("z");
    ast::Node* main_fn = d_fn(fx.arena, main, {}, t_unit(fx.arena),
                              s_block(fx.arena, {s_let(fx.arena, x, i32_type(fx.arena), e_literal(fx.arena, 1U, builtin::kTypeI32)),
                                                 s_let(fx.arena, y, u32_type(fx.arena), e_u32(fx.arena, 2U)),
                                                 s_let(fx.arena, z, i32_type(fx.arena),
                                                       e_binary(fx.arena, ast::BinaryOp::add, e_ident(fx.arena, x), e_ident(fx.arena, y)))}));
    expect_reject(fx, *make_module(fx.arena, {main_fn}), core::DiagId::type_mismatch);
}

// CEP:WHAT: Assignment between different numeric types requires an explicit conversion.
void case_implicit_conversion_reject() {
    Fixture fx;
    const std::uint32_t main = user_id("main");
    const std::uint32_t f = user_id("f");
    const std::uint32_t i = user_id("i");
    ast::Node* main_fn = d_fn(fx.arena, main, {}, t_unit(fx.arena),
                              s_block(fx.arena, {s_let(fx.arena, f, f32_type(fx.arena), e_f32(fx.arena, 1U)),
                                                 s_let(fx.arena, i, i32_type(fx.arena), e_ident(fx.arena, f))}));
    expect_reject(fx, *make_module(fx.arena, {main_fn}), core::DiagId::type_implicit_conversion);
}

// CEP:WHAT: `?` unwraps only user-declared Result/Option-shaped enums and rejects other operands.
void case_question_operator() {
    const std::uint32_t main = user_id("main");
    const std::uint32_t result = user_id("Result");
    const std::uint32_t fail = user_id("Fail");
    const std::uint32_t ok = user_id("Ok");
    const std::uint32_t err = user_id("Err");
    const std::uint32_t boom = user_id("Boom");
    const std::uint32_t t = user_id("T");
    const std::uint32_t e = user_id("E");
    const std::uint32_t make_ok = user_id("make_ok");
    const std::uint32_t r = user_id("r");
    const std::uint32_t v = user_id("v");
    const std::uint32_t panic_effects = sema::effect_bit(sema::Effect::panic);

    Fixture accepting;
    ast::Node* fail_enum = d_enum(accepting.arena, fail, {d_variant(accepting.arena, boom, {})});
    ast::Node* result_enum = d_enum(accepting.arena, result,
                                    {d_variant(accepting.arena, ok, {t_path(accepting.arena, t)}),
                                     d_variant(accepting.arena, err, {t_path(accepting.arena, e)})},
                                    {d_generic(accepting.arena, t), d_generic(accepting.arena, e)});
    ast::Node* make_ok_fn = d_fn(accepting.arena, make_ok, {},
                                 t_generic(accepting.arena, result, {u32_type(accepting.arena), t_path(accepting.arena, fail)}),
                                 s_block(accepting.arena, {e_return(accepting.arena, e_call_named(accepting.arena, builtin::kFnPanic, {}))}),
                                 panic_effects);
    ast::Node* main_fn = d_fn(accepting.arena, main, {}, u32_type(accepting.arena),
                              s_block(accepting.arena, {s_let(accepting.arena, r,
                                                              t_generic(accepting.arena, result, {u32_type(accepting.arena), t_path(accepting.arena, fail)}),
                                                              e_call_named(accepting.arena, make_ok, {})),
                                                        s_let(accepting.arena, v, u32_type(accepting.arena), e_question(accepting.arena, e_ident(accepting.arena, r))),
                                                        e_return(accepting.arena, e_ident(accepting.arena, v))}),
                              panic_effects);
    expect_accept(accepting, *make_module(accepting.arena, {fail_enum, result_enum, make_ok_fn, main_fn}));

    Fixture rejecting;
    ast::Node* reject_fn = d_fn(rejecting.arena, main, {}, t_unit(rejecting.arena),
                                s_block(rejecting.arena, {s_let(rejecting.arena, v, u32_type(rejecting.arena),
                                                                e_question(rejecting.arena, e_u32(rejecting.arena, 1U)))}));
    expect_reject(rejecting, *make_module(rejecting.arena, {reject_fn}), core::DiagId::type_mismatch);
}

// CEP:WHAT: A struct literal missing a declared field is rejected.
void case_struct_literal_missing_field_reject() {
    Fixture fx;
    const std::uint32_t main = user_id("main");
    const std::uint32_t point = user_id("Point");
    const std::uint32_t px = user_id("x");
    const std::uint32_t py = user_id("y");
    const std::uint32_t p = user_id("p");
    ast::Node* point_struct = d_struct(fx.arena, point, {{px, u32_type(fx.arena)}, {py, u32_type(fx.arena)}});
    ast::Node* main_fn = d_fn(fx.arena, main, {}, t_unit(fx.arena),
                              s_block(fx.arena, {s_let(fx.arena, p, t_path(fx.arena, point),
                                                       e_struct_literal(fx.arena, point, {{px, e_u32(fx.arena, 1U)}}))}));
    expect_reject(fx, *make_module(fx.arena, {point_struct, main_fn}), core::DiagId::type_mismatch);
}

// CEP:WHAT: A struct literal naming an undeclared field is rejected.
void case_struct_literal_unknown_field_reject() {
    Fixture fx;
    const std::uint32_t main = user_id("main");
    const std::uint32_t point = user_id("Point");
    const std::uint32_t px = user_id("x");
    const std::uint32_t pz = user_id("z");
    const std::uint32_t p = user_id("p");
    ast::Node* point_struct = d_struct(fx.arena, point, {{px, u32_type(fx.arena)}});
    ast::Node* main_fn = d_fn(fx.arena, main, {}, t_unit(fx.arena),
                              s_block(fx.arena, {s_let(fx.arena, p, t_path(fx.arena, point),
                                                       e_struct_literal(fx.arena, point, {{pz, e_u32(fx.arena, 1U)}}))}));
    expect_reject(fx, *make_module(fx.arena, {point_struct, main_fn}), core::DiagId::name_undefined);
}

// CEP:WHAT: A match covering every variant of the scrutinee enum is accepted.
void case_match_exhaustive_accept() {
    Fixture fx;
    const std::uint32_t paint = user_id("paint");
    const std::uint32_t color = user_id("Color");
    const std::uint32_t red = user_id("Red");
    const std::uint32_t green = user_id("Green");
    const std::uint32_t blue = user_id("Blue");
    const std::uint32_t c = user_id("c");
    ast::Node* color_enum = d_enum(fx.arena, color, {d_variant(fx.arena, red, {}), d_variant(fx.arena, green, {}), d_variant(fx.arena, blue, {})});
    ast::Expr* match_expr = e_match(fx.arena, e_ident(fx.arena, c),
                                    {{p_path(fx.arena, red), e_u32(fx.arena, 1U)},
                                     {p_path(fx.arena, green), e_u32(fx.arena, 2U)},
                                     {p_path(fx.arena, blue), e_u32(fx.arena, 3U)}});
    ast::Node* paint_fn = d_fn(fx.arena, paint, {d_param(fx.arena, c, t_path(fx.arena, color))},
                               u32_type(fx.arena), s_block(fx.arena, {}, match_expr));
    expect_accept(fx, *make_module(fx.arena, {color_enum, paint_fn}));
}

// CEP:WHAT: A match missing a variant without a wildcard is rejected.
void case_match_non_exhaustive_reject() {
    Fixture fx;
    const std::uint32_t paint = user_id("paint");
    const std::uint32_t color = user_id("Color");
    const std::uint32_t red = user_id("Red");
    const std::uint32_t green = user_id("Green");
    const std::uint32_t c = user_id("c");
    ast::Node* color_enum = d_enum(fx.arena, color, {d_variant(fx.arena, red, {}), d_variant(fx.arena, green, {})});
    ast::Expr* match_expr = e_match(fx.arena, e_ident(fx.arena, c), {{p_path(fx.arena, red), e_u32(fx.arena, 1U)}});
    ast::Node* paint_fn = d_fn(fx.arena, paint, {d_param(fx.arena, c, t_path(fx.arena, color))},
                               u32_type(fx.arena), s_block(fx.arena, {}, match_expr));
    expect_reject(fx, *make_module(fx.arena, {color_enum, paint_fn}), core::DiagId::match_not_exhaustive);
}

// CEP:WHAT: A wildcard arm completes coverage of an enum scrutinee.
void case_wildcard_match_accept() {
    Fixture fx;
    const std::uint32_t paint = user_id("paint");
    const std::uint32_t color = user_id("Color");
    const std::uint32_t red = user_id("Red");
    const std::uint32_t green = user_id("Green");
    const std::uint32_t c = user_id("c");
    ast::Node* color_enum = d_enum(fx.arena, color, {d_variant(fx.arena, red, {}), d_variant(fx.arena, green, {})});
    ast::Expr* match_expr = e_match(fx.arena, e_ident(fx.arena, c),
                                    {{p_path(fx.arena, red), e_u32(fx.arena, 1U)}, {p_wildcard(fx.arena), e_u32(fx.arena, 2U)}});
    ast::Node* paint_fn = d_fn(fx.arena, paint, {d_param(fx.arena, c, t_path(fx.arena, color))},
                               u32_type(fx.arena), s_block(fx.arena, {}, match_expr));
    expect_accept(fx, *make_module(fx.arena, {color_enum, paint_fn}));
}

// CEP:WHAT: Arms after an irrefutable arm are unreachable.
void case_match_unreachable_arm_reject() {
    Fixture fx;
    const std::uint32_t paint = user_id("paint");
    const std::uint32_t color = user_id("Color");
    const std::uint32_t red = user_id("Red");
    const std::uint32_t c = user_id("c");
    ast::Node* color_enum = d_enum(fx.arena, color, {d_variant(fx.arena, red, {})});
    ast::Expr* match_expr = e_match(fx.arena, e_ident(fx.arena, c),
                                    {{p_wildcard(fx.arena), e_u32(fx.arena, 1U)}, {p_path(fx.arena, red), e_u32(fx.arena, 2U)}});
    ast::Node* paint_fn = d_fn(fx.arena, paint, {d_param(fx.arena, c, t_path(fx.arena, color))},
                               u32_type(fx.arena), s_block(fx.arena, {}, match_expr));
    expect_reject(fx, *make_module(fx.arena, {color_enum, paint_fn}), core::DiagId::match_unreachable_arm);
}

// CEP:WHAT: A call whose callee mask exceeds the caller mask is rejected; the declared caller accepts.
void case_effect_missing_reject() {
    const std::uint32_t main = user_id("main");
    const std::uint32_t logger = user_id("logger");
    const std::uint32_t io_effects = sema::effect_bit(sema::Effect::io);

    Fixture rejecting;
    ast::Node* logger_fn = d_fn(rejecting.arena, logger, {}, t_unit(rejecting.arena),
                                s_block(rejecting.arena, {}), io_effects);
    ast::Node* caller = d_fn(rejecting.arena, main, {}, t_unit(rejecting.arena),
                             s_block(rejecting.arena, {e_call_named(rejecting.arena, logger, {})}));
    expect_reject(rejecting, *make_module(rejecting.arena, {logger_fn, caller}), core::DiagId::effect_missing);

    Fixture accepting;
    ast::Node* logger_fn2 = d_fn(accepting.arena, logger, {}, t_unit(accepting.arena),
                                 s_block(accepting.arena, {}), io_effects);
    ast::Node* caller2 = d_fn(accepting.arena, main, {}, t_unit(accepting.arena),
                              s_block(accepting.arena, {e_call_named(accepting.arena, logger, {})}), io_effects);
    expect_accept(accepting, *make_module(accepting.arena, {logger_fn2, caller2}));
}

// CEP:WHAT: panic and abort demand the panic effect; declared callers propagate it.
void case_panic_effect_propagation() {
    const std::uint32_t main = user_id("main");
    const std::uint32_t risky = user_id("risky");
    const std::uint32_t panic_effects = sema::effect_bit(sema::Effect::panic);

    Fixture accepting;
    ast::Node* risky_fn = d_fn(accepting.arena, risky, {}, t_unit(accepting.arena),
                               s_block(accepting.arena, {e_call_named(accepting.arena, builtin::kFnPanic, {})}), panic_effects);
    ast::Node* caller = d_fn(accepting.arena, main, {}, t_unit(accepting.arena),
                             s_block(accepting.arena, {e_call_named(accepting.arena, risky, {})}), panic_effects);
    expect_accept(accepting, *make_module(accepting.arena, {risky_fn, caller}));

    Fixture rejecting;
    ast::Node* quiet_fn = d_fn(rejecting.arena, risky, {}, t_unit(rejecting.arena),
                               s_block(rejecting.arena, {e_call_named(rejecting.arena, builtin::kFnAbort, {})}));
    expect_reject(rejecting, *make_module(rejecting.arena, {quiet_fn}), core::DiagId::effect_missing);
}

// CEP:WHAT: An effects-free caller cannot reach an io extern, and an extern without effects is rejected at registration.
void case_extern_effects() {
    const std::uint32_t main = user_id("main");
    const std::uint32_t write_log = user_id("write_log");
    const std::uint32_t missing_effects = user_id("missing_effects");
    const std::uint32_t io_effects = sema::effect_bit(sema::Effect::io);

    Fixture rejecting;
    ast::Node* extern_block = d_mod(rejecting.arena, 0U,
                                    {d_fn(rejecting.arena, write_log, {d_param(rejecting.arena, user_id("p"), t_path(rejecting.arena, builtin::kTypeRawPtr))},
                                          t_unit(rejecting.arena), nullptr, io_effects, true)});
    ast::Node* caller = d_fn(rejecting.arena, main, {}, t_unit(rejecting.arena),
                             s_block(rejecting.arena, {e_call_named(rejecting.arena, write_log, {e_null(rejecting.arena)})}));
    expect_reject(rejecting, *make_module(rejecting.arena, {extern_block, caller}), core::DiagId::effect_missing);

    Fixture no_effects;
    ast::Node* bare_extern = d_mod(no_effects.arena, 0U,
                                   {d_fn(no_effects.arena, missing_effects, {}, t_unit(no_effects.arena), nullptr, 0U, true)});
    expect_reject(no_effects, *make_module(no_effects.arena, {bare_extern}), core::DiagId::effect_missing);

    Fixture accepting;
    ast::Node* extern_block2 = d_mod(accepting.arena, 0U,
                                     {d_fn(accepting.arena, write_log, {d_param(accepting.arena, user_id("p"), t_path(accepting.arena, builtin::kTypeRawPtr))},
                                           t_unit(accepting.arena), nullptr, io_effects, true)});
    ast::Node* caller2 = d_fn(accepting.arena, main, {}, t_unit(accepting.arena),
                              s_block(accepting.arena, {e_call_named(accepting.arena, write_log, {e_null(accepting.arena)})}), io_effects);
    expect_accept(accepting, *make_module(accepting.arena, {extern_block2, caller2}));
}

// CEP:WHAT: Raw-pointer dereference requires an unsafe context; unsafe blocks grant it.
void case_unsafe_block_authority() {
    const std::uint32_t main = user_id("main");
    const std::uint32_t p = user_id("p");

    Fixture accepting;
    ast::TypeExpr* raw_u8 = t_generic(accepting.arena, builtin::kTypeRawPtr, {u8_type(accepting.arena)});
    ast::Block* guarded = s_block(accepting.arena, {e_unary(accepting.arena, ast::UnaryOp::deref, e_ident(accepting.arena, p))});
    ast::Node* accept_fn = d_fn(accepting.arena, main, {}, t_unit(accepting.arena),
                                s_block(accepting.arena, {s_let(accepting.arena, p, raw_u8, e_null(accepting.arena)),
                                                          e_unsafe_block(accepting.arena, guarded)}));
    expect_accept(accepting, *make_module(accepting.arena, {accept_fn}));

    Fixture rejecting;
    ast::TypeExpr* raw_u8_2 = t_generic(rejecting.arena, builtin::kTypeRawPtr, {u8_type(rejecting.arena)});
    ast::Node* reject_fn = d_fn(rejecting.arena, main, {}, t_unit(rejecting.arena),
                                s_block(rejecting.arena, {s_let(rejecting.arena, p, raw_u8_2, e_null(rejecting.arena)),
                                                          e_unary(rejecting.arena, ast::UnaryOp::deref, e_ident(rejecting.arena, p))}));
    expect_reject(rejecting, *make_module(rejecting.arena, {reject_fn}), core::DiagId::unsafe_outside_block);
}

// CEP:WHAT: A let with a struct pattern binds each field's declared type.
void case_let_pattern_binds_fields() {
    Fixture fx;
    const std::uint32_t main = user_id("main");
    const std::uint32_t point = user_id("Point");
    const std::uint32_t px = user_id("x");
    const std::uint32_t py = user_id("y");
    ast::Node* point_struct = d_struct(fx.arena, point, {{px, u32_type(fx.arena)}, {py, u32_type(fx.arena)}});
    ast::Pattern* pattern = p_struct(fx.arena, {{px, p_binding(fx.arena, px)}, {py, p_binding(fx.arena, py)}});
    ast::Node* main_fn = d_fn(fx.arena, main, {}, u32_type(fx.arena),
                              s_block(fx.arena, {s_let_pattern(fx.arena, pattern, t_path(fx.arena, point),
                                                               e_struct_literal(fx.arena, point, {{px, e_u32(fx.arena, 1U)}, {py, e_u32(fx.arena, 2U)}})),
                                                 e_return(fx.arena, e_ident(fx.arena, px))}));
    expect_accept(fx, *make_module(fx.arena, {point_struct, main_fn}));
}

// CEP:WHAT: Loop and while conditions must be boolean.
void case_loop_condition_bool() {
    const std::uint32_t main = user_id("main");
    const std::uint32_t spin = user_id("spin");
    const std::uint32_t count = user_id("count");

    Fixture rejecting;
    ast::Expr* while_loop = e_node(rejecting.arena, ast::NodeKind::expr_while);
    while_loop->lhs = e_u32(rejecting.arena, 1U);
    while_loop->body = s_block(rejecting.arena, {});
    ast::Node* reject_fn = d_fn(rejecting.arena, main, {}, t_unit(rejecting.arena), s_block(rejecting.arena, {while_loop}));
    expect_reject(rejecting, *make_module(rejecting.arena, {reject_fn}), core::DiagId::type_mismatch);

    Fixture accepting;
    ast::Expr* loop_expr = e_node(accepting.arena, ast::NodeKind::expr_loop);
    loop_expr->body = s_block(accepting.arena, {});
    ast::Expr* while_loop2 = e_node(accepting.arena, ast::NodeKind::expr_while);
    while_loop2->lhs = e_bool(accepting.arena, true);
    while_loop2->body = s_block(accepting.arena, {e_node(accepting.arena, ast::NodeKind::expr_break)});
    ast::Node* accept_fn = d_fn(accepting.arena, spin, {}, t_unit(accepting.arena),
                                s_block(accepting.arena, {s_let(accepting.arena, count, u32_type(accepting.arena), e_u32(accepting.arena, 0U)), loop_expr, while_loop2}));
    expect_accept(accepting, *make_module(accepting.arena, {accept_fn}));
}

// CEP:WHAT: No-inference enforcement rejects annotation-free lets even when a typed call makes the type obvious.
void case_no_inference_enforced() {
    Fixture fx;
    const std::uint32_t main = user_id("main");
    const std::uint32_t source = user_id("source");
    const std::uint32_t value = user_id("value");
    ast::Node* source_fn = d_fn(fx.arena, source, {}, u32_type(fx.arena), s_block(fx.arena, {e_return(fx.arena, e_u32(fx.arena, 7U))}));
    ast::Node* main_fn = d_fn(fx.arena, main, {}, t_unit(fx.arena),
                              s_block(fx.arena, {s_let(fx.arena, value, nullptr, e_call_named(fx.arena, source, {}))}));
    expect_reject(fx, *make_module(fx.arena, {source_fn, main_fn}), core::DiagId::type_no_inference);
}

// CEP:WHAT: Constants need an evaluable declared type; unknown names are rejected.
void case_const_decl_check() {
    const std::uint32_t limit = user_id("LIMIT");
    const std::uint32_t bogus = user_id("Bogus");

    Fixture accepting;
    ast::Node* constant = d_const(accepting.arena, limit, u32_type(accepting.arena), e_u32(accepting.arena, 16U));
    expect_accept(accepting, *make_module(accepting.arena, {constant}));

    Fixture unknown;
    ast::Node* bad_type = d_const(unknown.arena, bogus, t_path(unknown.arena, bogus), e_u32(unknown.arena, 1U));
    expect_reject(unknown, *make_module(unknown.arena, {bad_type}), core::DiagId::type_unknown);

    Fixture unannotated;
    ast::Node* no_type = d_const(unannotated.arena, limit, nullptr, e_u32(unannotated.arena, 1U));
    expect_reject(unannotated, *make_module(unannotated.arena, {no_type}), core::DiagId::type_no_inference);
}

// CEP:WHAT: Statics declare storage with an explicit type and resolve as globals.
void case_static_decl_accept() {
    Fixture fx;
    const std::uint32_t main = user_id("main");
    const std::uint32_t counter = user_id("COUNTER");
    ast::Node* global = d_static(fx.arena, counter, u64_type(fx.arena), e_u64(fx.arena, 8U));
    ast::Node* main_fn = d_fn(fx.arena, main, {}, u64_type(fx.arena),
                              s_block(fx.arena, {e_return(fx.arena, e_ident(fx.arena, counter))}));
    expect_accept(fx, *make_module(fx.arena, {global, main_fn}));
}

// CEP:WHAT: The bounded instantiation budget emits the capacity diagnostic when exceeded.
void case_instantiation_budget_fires() {
    Fixture fx(kBudgetArenaBytes);
    const std::uint32_t main = user_id("main");
    const std::uint32_t box = user_id("Box");
    const std::uint32_t t = user_id("T");
    const std::uint32_t inner = user_id("v");
    const std::uint32_t u8_id = builtin::kTypeU8;
    ast::Node* box_struct = d_struct(fx.arena, box, {{inner, t_path(fx.arena, t)}});
    static_cast<ast::StructDecl*>(box_struct)->generics = pointer_array(fx.arena, std::vector<ast::GenericParam*>{d_generic(fx.arena, t)});
    static_cast<ast::StructDecl*>(box_struct)->generic_count = 1U;
    std::vector<ast::Node*> statements{};
    for (std::uint32_t index = 0U; index < kBudgetLetCount; index += 1U) {
        const std::string spelling = "slot" + std::to_string(index);
        ast::TypeExpr* boxed = t_generic(fx.arena, box, {t_array(fx.arena, t_path(fx.arena, u8_id), index + 1U)});
        statements.push_back(s_let(fx.arena, user_id(spelling), boxed, nullptr));
    }
    ast::Node* main_fn = d_fn(fx.arena, main, {}, t_unit(fx.arena), s_block(fx.arena, statements));
    expect_reject(fx, *make_module(fx.arena, {box_struct, main_fn}), core::DiagId::driver_capacity_exceeded);
}

// CEP:WHAT: Private module items are invisible outside their module; pub items resolve.
void case_visibility_enforcement() {
    const std::uint32_t main = user_id("main");
    const std::uint32_t helper = user_id("helper");
    const std::uint32_t inner = user_id("inner");

    Fixture rejecting;
    ast::Node* private_mod = d_mod(rejecting.arena, inner, {d_fn(rejecting.arena, helper, {}, t_unit(rejecting.arena), s_block(rejecting.arena, {}))});
    ast::Node* caller = d_fn(rejecting.arena, main, {}, t_unit(rejecting.arena),
                             s_block(rejecting.arena, {e_call_named(rejecting.arena, helper, {})}));
    expect_reject(rejecting, *make_module(rejecting.arena, {private_mod, caller}), core::DiagId::name_visibility);

    Fixture accepting;
    ast::Node* public_fn = d_fn(accepting.arena, helper, {}, t_unit(accepting.arena), s_block(accepting.arena, {}));
    static_cast<ast::FnDecl*>(public_fn)->visibility = sema::kVisibilityPub;
    ast::Node* public_mod = d_mod(accepting.arena, inner, {public_fn});
    ast::Node* caller2 = d_fn(accepting.arena, main, {}, t_unit(accepting.arena),
                              s_block(accepting.arena, {e_call_named(accepting.arena, helper, {})}));
    expect_accept(accepting, *make_module(accepting.arena, {public_mod, caller2}));
}

// CEP:WHAT: Shadowing any visible name with a new binding is rejected.
void case_shadowing_reject() {
    Fixture fx;
    const std::uint32_t main = user_id("main");
    const std::uint32_t x = user_id("x");
    ast::Node* main_fn = d_fn(fx.arena, main, {}, t_unit(fx.arena),
                              s_block(fx.arena, {s_let(fx.arena, x, u32_type(fx.arena), e_u32(fx.arena, 1U)),
                                                 s_let(fx.arena, x, u32_type(fx.arena), e_u32(fx.arena, 2U))}));
    expect_reject(fx, *make_module(fx.arena, {main_fn}), core::DiagId::shadowing);
}

// CEP:WHAT: Fn types carry their signature and effects; fn values call through them.
void case_fn_ptr_type_and_call() {
    Fixture fx;
    const std::uint32_t main = user_id("main");
    const std::uint32_t inc = user_id("inc");
    const std::uint32_t apply = user_id("apply");
    const std::uint32_t f = user_id("f");
    const std::uint32_t v = user_id("v");
    const std::uint32_t x = user_id("x");
    ast::Node* inc_fn = d_fn(fx.arena, inc, {d_param(fx.arena, x, u32_type(fx.arena))}, u32_type(fx.arena),
                             s_block(fx.arena, {e_return(fx.arena, e_binary(fx.arena, ast::BinaryOp::add, e_ident(fx.arena, x), e_u32(fx.arena, 1U)))}));
    ast::Node* apply_fn = d_fn(fx.arena, apply,
                               {d_param(fx.arena, f, t_fn(fx.arena, u32_type(fx.arena), {u32_type(fx.arena)})),
                                d_param(fx.arena, v, u32_type(fx.arena))},
                               u32_type(fx.arena),
                               s_block(fx.arena, {e_return(fx.arena, e_call(fx.arena, e_ident(fx.arena, f), {e_ident(fx.arena, v)}))}));
    ast::Node* main_fn = d_fn(fx.arena, main, {}, u32_type(fx.arena),
                              s_block(fx.arena, {e_return(fx.arena, e_call_named(fx.arena, apply, {e_ident(fx.arena, inc), e_u32(fx.arena, 4U)}))}));
    expect_accept(fx, *make_module(fx.arena, {inc_fn, apply_fn, main_fn}));
}

// CEP:WHAT: Array indexing yields the element type; field access yields the declared field type.
void case_array_index_and_field_accept() {
    Fixture fx;
    const std::uint32_t main = user_id("main");
    const std::uint32_t pair = user_id("Pair");
    const std::uint32_t pa = user_id("a");
    const std::uint32_t pb = user_id("b");
    const std::uint32_t arr = user_id("arr");
    const std::uint32_t first = user_id("first");
    const std::uint32_t p = user_id("p");
    ast::Node* pair_struct = d_struct(fx.arena, pair, {{pa, u32_type(fx.arena)}, {pb, u32_type(fx.arena)}});
    ast::Node* main_fn = d_fn(fx.arena, main, {}, u32_type(fx.arena),
                              s_block(fx.arena, {s_let(fx.arena, arr, t_array(fx.arena, u32_type(fx.arena), 3U),
                                                       e_array(fx.arena, {e_u32(fx.arena, 1U), e_u32(fx.arena, 2U), e_u32(fx.arena, 3U)})),
                                                 s_let(fx.arena, first, u32_type(fx.arena), e_index(fx.arena, e_ident(fx.arena, arr), e_u32(fx.arena, 0U))),
                                                 s_let(fx.arena, p, t_path(fx.arena, pair),
                                                       e_struct_literal(fx.arena, pair, {{pa, e_ident(fx.arena, first)}, {pb, e_u32(fx.arena, 9U)}})),
                                                 e_return(fx.arena, e_field(fx.arena, e_ident(fx.arena, p), pb))}));
    expect_accept(fx, *make_module(fx.arena, {pair_struct, main_fn}));
}

// CEP:WHAT: Generic function calls need explicit arguments and bind them into the signature.
void case_generic_fn_call() {
    const std::uint32_t main = user_id("main");
    const std::uint32_t pick = user_id("pick");
    const std::uint32_t t = user_id("T");
    const std::uint32_t v = user_id("v");

    Fixture accepting;
    ast::Node* pick_fn = d_fn(accepting.arena, pick, {d_param(accepting.arena, v, t_path(accepting.arena, t))},
                              t_path(accepting.arena, t),
                              s_block(accepting.arena, {e_return(accepting.arena, e_ident(accepting.arena, v))}),
                              0U, false, {d_generic(accepting.arena, t)});
    ast::Node* caller = d_fn(accepting.arena, main, {}, u32_type(accepting.arena),
                             s_block(accepting.arena, {e_return(accepting.arena,
                                                                e_generic_call(accepting.arena, pick, {e_u32(accepting.arena, 7U)}, {u32_type(accepting.arena)}))}));
    expect_accept(accepting, *make_module(accepting.arena, {pick_fn, caller}));

    Fixture rejecting;
    ast::Node* pick_fn2 = d_fn(rejecting.arena, pick, {d_param(rejecting.arena, v, t_path(rejecting.arena, t))},
                               t_path(rejecting.arena, t),
                               s_block(rejecting.arena, {e_return(rejecting.arena, e_ident(rejecting.arena, v))}),
                               0U, false, {d_generic(rejecting.arena, t)});
    ast::Node* caller2 = d_fn(rejecting.arena, main, {}, u32_type(rejecting.arena),
                              s_block(rejecting.arena, {e_return(rejecting.arena, e_call_named(rejecting.arena, pick, {e_u32(rejecting.arena, 7U)}))}));
    expect_reject(rejecting, *make_module(rejecting.arena, {pick_fn2, caller2}), core::DiagId::type_generic_argument_required);
}

// CEP:WHAT: Duplicate top-level declarations are rejected.
void case_duplicate_decl_reject() {
    Fixture fx;
    const std::uint32_t dup = user_id("dup");
    ast::Node* first = d_fn(fx.arena, dup, {}, t_unit(fx.arena), s_block(fx.arena, {}));
    ast::Node* second = d_fn(fx.arena, dup, {}, t_unit(fx.arena), s_block(fx.arena, {}));
    expect_reject(fx, *make_module(fx.arena, {first, second}), core::DiagId::name_duplicate);
}

// CEP:WHAT: Methods declared for Self resolve through their receiver; unknown methods are rejected.
void case_method_call_self() {
    const std::uint32_t main = user_id("main");
    const std::uint32_t cat = user_id("Cat");
    const std::uint32_t speak = user_id("speak");
    const std::uint32_t c = user_id("c");

    Fixture accepting;
    ast::Node* cat_struct = d_struct(accepting.arena, cat, {});
    ast::Node* impl = d_impl(accepting.arena, 0U, t_path(accepting.arena, cat),
                             {d_fn(accepting.arena, speak, {d_self_param(accepting.arena)}, u32_type(accepting.arena),
                                   s_block(accepting.arena, {e_return(accepting.arena, e_u32(accepting.arena, 7U))}))});
    ast::Node* caller = d_fn(accepting.arena, main, {}, u32_type(accepting.arena),
                             s_block(accepting.arena, {s_let(accepting.arena, c, t_path(accepting.arena, cat),
                                                             e_struct_literal(accepting.arena, cat, {})),
                                                       e_return(accepting.arena, e_method(accepting.arena, e_ident(accepting.arena, c), speak, {}))}));
    expect_accept(accepting, *make_module(accepting.arena, {cat_struct, impl, caller}));

    Fixture rejecting;
    ast::Node* caller2 = d_fn(rejecting.arena, main, {}, u32_type(rejecting.arena),
                              s_block(rejecting.arena, {e_return(rejecting.arena, e_method(rejecting.arena, e_u32(rejecting.arena, 1U), speak, {}))}));
    expect_reject(rejecting, *make_module(rejecting.arena, {caller2}), core::DiagId::name_undefined);
}

// CEP:WHAT: move requires a place; drop discharges the value explicitly.
void case_move_and_drop() {
    const std::uint32_t main = user_id("main");
    const std::uint32_t buffer = user_id("Buffer");
    const std::uint32_t data = user_id("data");
    const std::uint32_t b = user_id("b");
    const std::uint32_t c = user_id("c");

    Fixture accepting;
    ast::Node* buffer_struct = d_struct(accepting.arena, buffer, {{data, u32_type(accepting.arena)}});
    ast::Node* accept_fn = d_fn(accepting.arena, main, {}, t_unit(accepting.arena),
                                s_block(accepting.arena, {s_let(accepting.arena, b, t_path(accepting.arena, buffer),
                                                                e_struct_literal(accepting.arena, buffer, {{data, e_u32(accepting.arena, 1U)}})),
                                                          s_let(accepting.arena, c, t_path(accepting.arena, buffer),
                                                                e_unary(accepting.arena, ast::UnaryOp::move_, e_ident(accepting.arena, b))),
                                                          e_call_named(accepting.arena, builtin::kFnDrop, {e_unary(accepting.arena, ast::UnaryOp::move_, e_ident(accepting.arena, c))})}));
    expect_accept(accepting, *make_module(accepting.arena, {buffer_struct, accept_fn}));

    Fixture rejecting;
    ast::Node* reject_fn = d_fn(rejecting.arena, main, {}, t_unit(rejecting.arena),
                                s_block(rejecting.arena, {s_let(rejecting.arena, c, u32_type(rejecting.arena),
                                                                e_unary(rejecting.arena, ast::UnaryOp::move_, e_u32(rejecting.arena, 5U)))}));
    expect_reject(rejecting, *make_module(rejecting.arena, {reject_fn}), core::DiagId::type_mismatch);
}

const tether::test::CheckCase kCheckCases[] = {
    {"explicit_decls_accept", case_explicit_decls_accept},
    {"missing_type_reject", case_missing_type_reject},
    {"missing_return_type_reject", case_missing_return_type_reject},
    {"signed_unsigned_assign_reject", case_signed_unsigned_assign_reject},
    {"alias_transparent_accept", case_alias_transparent_accept},
    {"newtype_distinct_reject", case_newtype_distinct_reject},
    {"tuple_structural_accept", case_tuple_structural_accept},
    {"identical_field_structs_reject", case_identical_field_structs_reject},
    {"missing_generic_args_reject", case_missing_generic_args_reject},
    {"unknown_type_reject", case_unknown_type_reject},
    {"unchecked_generic_bound_reject", case_unchecked_generic_bound_reject},
    {"duplicate_impl_reject", case_duplicate_impl_reject},
    {"copy_non_copy_reject", case_copy_non_copy_reject},
    {"borrow_family_accept", case_borrow_family_accept},
    {"end_borrow_reject", case_end_borrow_reject},
    {"checked_wrapping_arith_accept", case_checked_wrapping_arith_accept},
    {"conversion_method_typing", case_conversion_method_typing},
    {"mixed_signedness_reject", case_mixed_signedness_reject},
    {"implicit_conversion_reject", case_implicit_conversion_reject},
    {"question_operator", case_question_operator},
    {"struct_literal_missing_field_reject", case_struct_literal_missing_field_reject},
    {"struct_literal_unknown_field_reject", case_struct_literal_unknown_field_reject},
    {"match_exhaustive_accept", case_match_exhaustive_accept},
    {"match_non_exhaustive_reject", case_match_non_exhaustive_reject},
    {"wildcard_match_accept", case_wildcard_match_accept},
    {"match_unreachable_arm_reject", case_match_unreachable_arm_reject},
    {"effect_missing_reject", case_effect_missing_reject},
    {"panic_effect_propagation", case_panic_effect_propagation},
    {"extern_effects", case_extern_effects},
    {"unsafe_block_authority", case_unsafe_block_authority},
    {"let_pattern_binds_fields", case_let_pattern_binds_fields},
    {"loop_condition_bool", case_loop_condition_bool},
    {"no_inference_enforced", case_no_inference_enforced},
    {"const_decl_check", case_const_decl_check},
    {"static_decl_accept", case_static_decl_accept},
    {"instantiation_budget_fires", case_instantiation_budget_fires},
    {"visibility_enforcement", case_visibility_enforcement},
    {"shadowing_reject", case_shadowing_reject},
    {"fn_ptr_type_and_call", case_fn_ptr_type_and_call},
    {"array_index_and_field_accept", case_array_index_and_field_accept},
    {"generic_fn_call", case_generic_fn_call},
    {"duplicate_decl_reject", case_duplicate_decl_reject},
    {"method_call_self", case_method_call_self},
    {"move_and_drop", case_move_and_drop},
};

}

auto main() -> int {
    for (const tether::test::CheckCase& entry : kCheckCases) {
        entry.run();
        std::printf("pass %s\n", entry.name);
    }
    std::printf("passed %zu typecheck cases\n", sizeof(kCheckCases) / sizeof(kCheckCases[0]));
    return 0;
}
