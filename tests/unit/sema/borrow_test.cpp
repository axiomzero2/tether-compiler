// CEP:FILE: tests/unit/sema/borrow_test.cpp
// CEP:WHAT: Assert-based unit tests for the cold ownership and borrowing checker (TOBA): loan exclusivity, move tracking, definite initialization, destruction obligations, and the ownership diagnostics of TTH-004 the checker enforces.
// CEP:WHY: Every acceptance and rejection rule of TTH-004 that the borrow stage owns must be pinned by a named case; the suite is the evidence contract for the safety core of the pipeline.
// CEP:CLASS: CC
// CEP:STATUS: complete
// CEP:FAILURE: a failed assertion aborts the binary through the standard assert path (-UNDEBUG); no silent substitutions exist.
// CEP:ASSUMES: cases build in-memory AST modules directly through the arena (the parser front end is a separate stage with its own suite) with the node shapes the pipeline consumes (let_stmt declarations, expr_stmt wrappers, expr_copy/expr_drop forms) and run the real TypeChecker::check followed by BorrowChecker::check per module; user name ids start at kFirstUserNameId per names.hpp.
// CEP:COST: microseconds per case; each case owns a fresh arena and sink.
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
#include "tether/sema/borrow.hpp"
#include "tether/sema/names.hpp"
#include "tether/sema/typecheck.hpp"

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

auto t_ref(core::BumpArena& arena, ast::TypeExpr* element, bool is_mut) -> ast::TypeExpr* {
    ast::TypeExpr* type = arena.make<ast::TypeExpr>();
    type->kind = ast::NodeKind::type_ref;
    type->element = element;
    type->is_mut = is_mut;
    return type;
}

auto t_unit(core::BumpArena& arena) -> ast::TypeExpr* {
    ast::TypeExpr* type = arena.make<ast::TypeExpr>();
    type->kind = ast::NodeKind::type_unit;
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

auto e_ident(core::BumpArena& arena, std::uint32_t name_id) -> ast::Expr* {
    ast::Expr* expr = e_node(arena, ast::NodeKind::expr_ident);
    expr->name_id = name_id;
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

auto e_field(core::BumpArena& arena, ast::Expr* base, std::uint32_t field_id) -> ast::Expr* {
    ast::Expr* expr = e_node(arena, ast::NodeKind::expr_field);
    expr->lhs = base;
    expr->name_id = field_id;
    return expr;
}

auto e_unary(core::BumpArena& arena, ast::UnaryOp op, ast::Expr* operand) -> ast::Expr* {
    ast::Expr* expr = e_node(arena, ast::NodeKind::expr_unary);
    expr->unary_op = static_cast<std::uint8_t>(op);
    expr->lhs = operand;
    return expr;
}

// The parser lowers the copy and drop keywords to these dedicated forms.
auto e_copy(core::BumpArena& arena, ast::Expr* operand) -> ast::Expr* {
    ast::Expr* expr = e_node(arena, ast::NodeKind::expr_copy);
    expr->lhs = operand;
    return expr;
}

auto e_drop(core::BumpArena& arena, ast::Expr* operand) -> ast::Expr* {
    ast::Expr* expr = e_node(arena, ast::NodeKind::expr_drop);
    expr->lhs = operand;
    return expr;
}

auto e_if(core::BumpArena& arena, ast::Expr* condition, ast::Block* then_body) -> ast::Expr* {
    ast::Expr* expr = e_node(arena, ast::NodeKind::expr_if);
    expr->lhs = condition;
    expr->body = then_body;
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

// --- statements and declarations.

auto s_block(core::BumpArena& arena, const std::vector<ast::Node*>& statements) -> ast::Block* {
    ast::Block* block = arena.make<ast::Block>();
    block->kind = ast::NodeKind::block;
    block->statements = pointer_array(arena, statements);
    block->statement_count = static_cast<std::uint32_t>(statements.size());
    return block;
}

// The parser emits let_stmt for let statements; the walk and checker treat it
// as the VarDecl layout.
auto s_let(core::BumpArena& arena, std::uint32_t name_id, ast::TypeExpr* declared,
           ast::Expr* initializer, bool is_mut = false) -> ast::Node* {
    ast::VarDecl* decl = arena.make<ast::VarDecl>();
    decl->kind = ast::NodeKind::let_stmt;
    decl->name_id = name_id;
    decl->declared_type = declared;
    decl->initializer = initializer;
    decl->is_mut = is_mut;
    return decl;
}

// `let _: Type = value;` records the explicit-discard form.
auto s_let_underscore(core::BumpArena& arena, ast::TypeExpr* declared, ast::Expr* initializer) -> ast::Node* {
    ast::VarDecl* decl = arena.make<ast::VarDecl>();
    decl->kind = ast::NodeKind::let_stmt;
    decl->is_let_underscore = true;
    decl->declared_type = declared;
    decl->initializer = initializer;
    return decl;
}

// Terminated expression statements arrive as expr_stmt wrappers with the
// payload in lhs (the parser contract shared with the walker).
auto s_expr_stmt(core::BumpArena& arena, ast::Expr* payload) -> ast::Node* {
    ast::Expr* wrapper = e_node(arena, ast::NodeKind::expr_stmt);
    wrapper->lhs = payload;
    return wrapper;
}

auto d_field(core::BumpArena& arena, std::uint32_t name_id, ast::TypeExpr* type) -> ast::Field* {
    ast::Field* field = arena.make<ast::Field>();
    field->kind = ast::NodeKind::field;
    field->name_id = name_id;
    field->type = type;
    return field;
}

auto d_struct(core::BumpArena& arena, std::uint32_t name_id,
              const std::vector<std::pair<std::uint32_t, ast::TypeExpr*>>& fields) -> ast::Node* {
    ast::StructDecl* decl = arena.make<ast::StructDecl>();
    decl->kind = ast::NodeKind::struct_decl;
    decl->name_id = name_id;
    std::vector<ast::Field*> field_nodes{};
    for (const std::pair<std::uint32_t, ast::TypeExpr*>& field : fields) {
        field_nodes.push_back(d_field(arena, field.first, field.second));
    }
    decl->fields = pointer_array(arena, field_nodes);
    decl->field_count = static_cast<std::uint32_t>(field_nodes.size());
    return decl;
}

auto d_fn(core::BumpArena& arena, std::uint32_t name_id, ast::TypeExpr* return_type,
          ast::Block* body) -> ast::Node* {
    ast::FnDecl* decl = arena.make<ast::FnDecl>();
    decl->kind = ast::NodeKind::function_decl;
    decl->name_id = name_id;
    decl->return_type = return_type;
    decl->body = body;
    return decl;
}

auto make_module(core::BumpArena& arena, const std::vector<ast::Node*>& items) -> ast::Module* {
    ast::Module* module = arena.make<ast::Module>();
    module->kind = ast::NodeKind::module;
    module->items = pointer_array(arena, items);
    module->item_count = static_cast<std::uint32_t>(items.size());
    return module;
}

// --- shorthand types and literals.

auto u32_type(core::BumpArena& arena) -> ast::TypeExpr* { return t_path(arena, builtin::kTypeU32); }
auto bool_type(core::BumpArena& arena) -> ast::TypeExpr* { return t_path(arena, builtin::kTypeBool); }
auto e_u32(core::BumpArena& arena, std::uint64_t value) -> ast::Expr* {
    return e_literal(arena, value, builtin::kTypeU32);
}

auto shared_ref(core::BumpArena& arena) -> ast::TypeExpr* { return t_ref(arena, u32_type(arena), false); }
auto mut_ref(core::BumpArena& arena) -> ast::TypeExpr* { return t_ref(arena, u32_type(arena), true); }

// One non-Copy struct declaration shared by the ownership cases.
auto owned_struct_items(Fixture& fixture, std::uint32_t struct_id, std::uint32_t field_id)
    -> std::vector<ast::Node*> {
    return {d_struct(fixture.arena, struct_id, {{field_id, u32_type(fixture.arena)}})};
}

// ---------------------------------------------------------------------------
// Verdicts.
// ---------------------------------------------------------------------------

// CEP:ID: TEST-1
// CEP:WHAT: A clean program passes the type checker and the ownership walk with zero diagnostics.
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

    sema::BorrowChecker borrower(fixture.arena, fixture.sink);
    const bool borrowed = borrower.check(checker.result());
    if (!borrowed || !fixture.sink.diagnostics().empty()) {
        for (const core::Diagnostic& diagnostic : fixture.sink.diagnostics()) {
            std::printf("      unexpected diag id=%u\n", static_cast<unsigned>(diagnostic.id));
        }
    }
    assert(borrowed);
    assert(borrower.error_count() == 0U);
    assert(fixture.sink.diagnostics().empty());
}

// CEP:ID: TEST-2
// CEP:WHAT: The borrow stage rejects a type-clean program with the named ownership diagnostic.
auto expect_borrow_reject(Fixture& fixture, ast::Module& module, core::DiagId id) -> void {
    sema::TypeChecker checker(fixture.arena, fixture.sink);
    const bool accepted = checker.check(module);
    assert(accepted);
    assert(checker.error_count() == 0U);
    assert(fixture.sink.diagnostics().empty());

    sema::BorrowChecker borrower(fixture.arena, fixture.sink);
    const bool borrowed = borrower.check(checker.result());
    if (borrowed || !fixture.seen(id)) {
        for (const core::Diagnostic& diagnostic : fixture.sink.diagnostics()) {
            std::printf("      expected id=%u, saw id=%u\n", static_cast<unsigned>(id),
                        static_cast<unsigned>(diagnostic.id));
        }
    }
    assert(!borrowed);
    assert(fixture.seen(id));
    assert(borrower.error_count() != 0U);
}

// CEP:WHAT: The type checker rejects a program with the named diagnostic; the borrow stage never runs (pipeline order).
auto expect_type_reject(Fixture& fixture, ast::Module& module, core::DiagId id) -> void {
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
    assert(checker.error_count() != 0U);
}

// ---------------------------------------------------------------------------
// Cases.
// ---------------------------------------------------------------------------

// CEP:ID: TEST-3
// CEP:WHAT: Two shared loans over one place coexist; both handles terminate cleanly.
void case_shared_loans_coexist_accept() {
    Fixture fx;
    const std::uint32_t main = user_id("main");
    const std::uint32_t x = user_id("x");
    const std::uint32_t r = user_id("r");
    const std::uint32_t s = user_id("s");
    std::vector<ast::Node*> statements{
        s_let(fx.arena, x, u32_type(fx.arena), e_u32(fx.arena, 1U)),
        s_let(fx.arena, r, shared_ref(fx.arena), e_call_named(fx.arena, builtin::kFnBorrow, {e_ident(fx.arena, x)})),
        s_let(fx.arena, s, shared_ref(fx.arena), e_call_named(fx.arena, builtin::kFnBorrow, {e_ident(fx.arena, x)})),
        s_expr_stmt(fx.arena, e_call_named(fx.arena, builtin::kFnEndBorrow, {e_ident(fx.arena, r)})),
        s_expr_stmt(fx.arena, e_call_named(fx.arena, builtin::kFnEndBorrow, {e_ident(fx.arena, s)})),
    };
    ast::Node* main_fn = d_fn(fx.arena, main, t_unit(fx.arena), s_block(fx.arena, statements));
    expect_accept(fx, *make_module(fx.arena, {main_fn}));
}

// CEP:ID: TEST-4
// CEP:WHAT: An exclusive loan over a place with an active shared loan is a borrow conflict.
void case_shared_exclusive_conflict_reject() {
    Fixture fx;
    const std::uint32_t main = user_id("main");
    const std::uint32_t x = user_id("x");
    const std::uint32_t r = user_id("r");
    const std::uint32_t m = user_id("m");
    std::vector<ast::Node*> statements{
        s_let(fx.arena, x, u32_type(fx.arena), e_u32(fx.arena, 1U), true),
        s_let(fx.arena, r, shared_ref(fx.arena), e_call_named(fx.arena, builtin::kFnBorrow, {e_ident(fx.arena, x)})),
        s_let(fx.arena, m, mut_ref(fx.arena), e_call_named(fx.arena, builtin::kFnBorrowMut, {e_ident(fx.arena, x)})),
    };
    ast::Node* main_fn = d_fn(fx.arena, main, t_unit(fx.arena), s_block(fx.arena, statements));
    expect_borrow_reject(fx, *make_module(fx.arena, {main_fn}), core::DiagId::borrow_conflict);
}

// CEP:ID: TEST-5
// CEP:WHAT: A second exclusive loan over the same place is a borrow conflict.
void case_exclusive_exclusive_conflict_reject() {
    Fixture fx;
    const std::uint32_t main = user_id("main");
    const std::uint32_t x = user_id("x");
    const std::uint32_t m_first = user_id("m1");
    const std::uint32_t m_second = user_id("m2");
    std::vector<ast::Node*> statements{
        s_let(fx.arena, x, u32_type(fx.arena), e_u32(fx.arena, 1U), true),
        s_let(fx.arena, m_first, mut_ref(fx.arena),
              e_call_named(fx.arena, builtin::kFnBorrowMut, {e_ident(fx.arena, x)})),
        s_let(fx.arena, m_second, mut_ref(fx.arena),
              e_call_named(fx.arena, builtin::kFnBorrowMut, {e_ident(fx.arena, x)})),
    };
    ast::Node* main_fn = d_fn(fx.arena, main, t_unit(fx.arena), s_block(fx.arena, statements));
    expect_borrow_reject(fx, *make_module(fx.arena, {main_fn}), core::DiagId::borrow_conflict);
}

// CEP:ID: TEST-6
// CEP:WHAT: A second explicit move of the same owned value is a use after move.
void case_use_after_move_reject() {
    Fixture fx;
    const std::uint32_t main = user_id("main");
    const std::uint32_t buffer = user_id("Buffer");
    const std::uint32_t data = user_id("data");
    const std::uint32_t b = user_id("b");
    const std::uint32_t c = user_id("c");
    const std::uint32_t d = user_id("d");
    std::vector<ast::Node*> statements{
        s_let(fx.arena, b, t_path(fx.arena, buffer),
              e_struct_literal(fx.arena, buffer, {{data, e_u32(fx.arena, 1U)}})),
        s_let(fx.arena, c, t_path(fx.arena, buffer),
              e_unary(fx.arena, ast::UnaryOp::move_, e_ident(fx.arena, b))),
        s_let(fx.arena, d, t_path(fx.arena, buffer),
              e_unary(fx.arena, ast::UnaryOp::move_, e_ident(fx.arena, b))),
    };
    std::vector<ast::Node*> items = owned_struct_items(fx, buffer, data);
    items.push_back(d_fn(fx.arena, main, t_unit(fx.arena), s_block(fx.arena, statements)));
    expect_borrow_reject(fx, *make_module(fx.arena, items), core::DiagId::use_after_move);
}

// CEP:ID: TEST-7
// CEP:WHAT: An exclusive loan created in a branch and never terminated blocks later loans on the owner past the join.
void case_unterminated_branch_loan_reject() {
    Fixture fx;
    const std::uint32_t main = user_id("main");
    const std::uint32_t x = user_id("x");
    const std::uint32_t c = user_id("c");
    const std::uint32_t m = user_id("m");
    const std::uint32_t r = user_id("r");
    std::vector<ast::Node*> branch{
        s_let(fx.arena, m, mut_ref(fx.arena),
              e_call_named(fx.arena, builtin::kFnBorrowMut, {e_ident(fx.arena, x)})),
    };
    std::vector<ast::Node*> statements{
        s_let(fx.arena, x, u32_type(fx.arena), e_u32(fx.arena, 1U), true),
        s_let(fx.arena, c, bool_type(fx.arena), e_bool(fx.arena, true)),
        e_if(fx.arena, e_ident(fx.arena, c), s_block(fx.arena, branch)),
        s_let(fx.arena, r, shared_ref(fx.arena), e_call_named(fx.arena, builtin::kFnBorrow, {e_ident(fx.arena, x)})),
    };
    ast::Node* main_fn = d_fn(fx.arena, main, t_unit(fx.arena), s_block(fx.arena, statements));
    expect_borrow_reject(fx, *make_module(fx.arena, {main_fn}), core::DiagId::borrow_conflict);
}

// CEP:ID: TEST-8
// CEP:WHAT: Reading a handle after its loan was terminated reports an uninitialized read.
void case_terminated_handle_read_reject() {
    Fixture fx;
    const std::uint32_t main = user_id("main");
    const std::uint32_t x = user_id("x");
    const std::uint32_t r = user_id("r");
    const std::uint32_t y = user_id("y");
    std::vector<ast::Node*> statements{
        s_let(fx.arena, x, u32_type(fx.arena), e_u32(fx.arena, 1U)),
        s_let(fx.arena, r, shared_ref(fx.arena), e_call_named(fx.arena, builtin::kFnBorrow, {e_ident(fx.arena, x)})),
        s_expr_stmt(fx.arena, e_call_named(fx.arena, builtin::kFnEndBorrow, {e_ident(fx.arena, r)})),
        s_let(fx.arena, y, shared_ref(fx.arena), e_copy(fx.arena, e_ident(fx.arena, r))),
    };
    ast::Node* main_fn = d_fn(fx.arena, main, t_unit(fx.arena), s_block(fx.arena, statements));
    expect_borrow_reject(fx, *make_module(fx.arena, {main_fn}), core::DiagId::use_uninitialized);
}

// CEP:ID: TEST-9
// CEP:WHAT: Destroying the same owned value twice is a double destruction.
void case_double_destruction_reject() {
    Fixture fx;
    const std::uint32_t main = user_id("main");
    const std::uint32_t buffer = user_id("Buffer");
    const std::uint32_t data = user_id("data");
    const std::uint32_t b = user_id("b");
    std::vector<ast::Node*> statements{
        s_let(fx.arena, b, t_path(fx.arena, buffer),
              e_struct_literal(fx.arena, buffer, {{data, e_u32(fx.arena, 1U)}})),
        s_expr_stmt(fx.arena, e_drop(fx.arena, e_ident(fx.arena, b))),
        s_expr_stmt(fx.arena, e_drop(fx.arena, e_ident(fx.arena, b))),
    };
    std::vector<ast::Node*> items = owned_struct_items(fx, buffer, data);
    items.push_back(d_fn(fx.arena, main, t_unit(fx.arena), s_block(fx.arena, statements)));
    expect_borrow_reject(fx, *make_module(fx.arena, items), core::DiagId::double_destruction);
}

// CEP:ID: TEST-10
// CEP:WHAT: A non-Copy owned binding that reaches scope exit without a terminal action is missing its destruction.
void case_missing_destruction_reject() {
    Fixture fx;
    const std::uint32_t main = user_id("main");
    const std::uint32_t buffer = user_id("Buffer");
    const std::uint32_t data = user_id("data");
    const std::uint32_t b = user_id("b");
    std::vector<ast::Node*> statements{
        s_let(fx.arena, b, t_path(fx.arena, buffer),
              e_struct_literal(fx.arena, buffer, {{data, e_u32(fx.arena, 1U)}})),
    };
    std::vector<ast::Node*> items = owned_struct_items(fx, buffer, data);
    items.push_back(d_fn(fx.arena, main, t_unit(fx.arena), s_block(fx.arena, statements)));
    expect_borrow_reject(fx, *make_module(fx.arena, items), core::DiagId::missing_destruction);
}

// CEP:ID: TEST-11
// CEP:WHAT: Destruction obligations are enforced on straight-line exits today; a drop on one branch only leaves the merged maybe-destroyed state, and reading that value afterwards is the enforced rejection.
void case_conditional_destruction_boundary() {
    Fixture fx;
    const std::uint32_t main = user_id("main");
    const std::uint32_t buffer = user_id("Buffer");
    const std::uint32_t data = user_id("data");
    const std::uint32_t b = user_id("b");
    const std::uint32_t c = user_id("c");
    const std::uint32_t y = user_id("y");
    std::vector<ast::Node*> branch{
        s_expr_stmt(fx.arena, e_drop(fx.arena, e_ident(fx.arena, b))),
    };
    std::vector<ast::Node*> statements{
        s_let(fx.arena, c, bool_type(fx.arena), e_bool(fx.arena, true)),
        s_let(fx.arena, b, t_path(fx.arena, buffer),
              e_struct_literal(fx.arena, buffer, {{data, e_u32(fx.arena, 1U)}})),
        e_if(fx.arena, e_ident(fx.arena, c), s_block(fx.arena, branch)),
    };
    std::vector<ast::Node*> items = owned_struct_items(fx, buffer, data);
    items.push_back(d_fn(fx.arena, main, t_unit(fx.arena), s_block(fx.arena, statements)));
    // The branch-conditional drop alone is accepted today: the walk discharges
    // obligations at scope exit, and the merged maybe-destroyed state does not
    // raise a missing-destruction finding (straight-line enforcement only).
    expect_accept(fx, *make_module(fx.arena, items));

    Fixture strict;
    std::vector<ast::Node*> branch_strict{
        s_expr_stmt(strict.arena, e_drop(strict.arena, e_ident(strict.arena, b))),
    };
    std::vector<ast::Node*> statements_strict{
        s_let(strict.arena, c, bool_type(strict.arena), e_bool(strict.arena, true)),
        s_let(strict.arena, b, t_path(strict.arena, buffer),
              e_struct_literal(strict.arena, buffer, {{data, e_u32(strict.arena, 1U)}})),
        e_if(strict.arena, e_ident(strict.arena, c), s_block(strict.arena, branch_strict)),
        s_let(strict.arena, y, u32_type(strict.arena),
              e_copy(strict.arena, e_field(strict.arena, e_ident(strict.arena, b), data))),
    };
    std::vector<ast::Node*> items_strict = owned_struct_items(strict, buffer, data);
    items_strict.push_back(d_fn(strict.arena, main, t_unit(strict.arena), s_block(strict.arena, statements_strict)));
    expect_borrow_reject(strict, *make_module(strict.arena, items_strict), core::DiagId::use_uninitialized);
}

// CEP:ID: TEST-12
// CEP:WHAT: drop(value) is the explicit terminal action: the binding discharges without diagnostics.
void case_drop_terminates_accept() {
    Fixture fx;
    const std::uint32_t main = user_id("main");
    const std::uint32_t buffer = user_id("Buffer");
    const std::uint32_t data = user_id("data");
    const std::uint32_t b = user_id("b");
    std::vector<ast::Node*> statements{
        s_let(fx.arena, b, t_path(fx.arena, buffer),
              e_struct_literal(fx.arena, buffer, {{data, e_u32(fx.arena, 1U)}})),
        s_expr_stmt(fx.arena, e_drop(fx.arena, e_ident(fx.arena, b))),
    };
    std::vector<ast::Node*> items = owned_struct_items(fx, buffer, data);
    items.push_back(d_fn(fx.arena, main, t_unit(fx.arena), s_block(fx.arena, statements)));
    expect_accept(fx, *make_module(fx.arena, items));
}

// CEP:ID: TEST-13
// CEP:WHAT: The let-underscore discard form is pinned at today's enforcement boundary: the walk still binds a slot for the underscore, so the value and the binding both keep their destruction obligations.
void case_let_underscore_obligation_reject() {
    Fixture fx;
    const std::uint32_t main = user_id("main");
    const std::uint32_t buffer = user_id("Buffer");
    const std::uint32_t data = user_id("data");
    const std::uint32_t b = user_id("b");
    std::vector<ast::Node*> statements{
        s_let(fx.arena, b, t_path(fx.arena, buffer),
              e_struct_literal(fx.arena, buffer, {{data, e_u32(fx.arena, 1U)}})),
        s_let_underscore(fx.arena, t_path(fx.arena, buffer), e_ident(fx.arena, b)),
    };
    std::vector<ast::Node*> items = owned_struct_items(fx, buffer, data);
    items.push_back(d_fn(fx.arena, main, t_unit(fx.arena), s_block(fx.arena, statements)));
    expect_borrow_reject(fx, *make_module(fx.arena, items), core::DiagId::missing_destruction);
}

// CEP:ID: TEST-14
// CEP:WHAT: Sequential loans that end before the next exclusive opens are all accepted.
void case_sequential_loans_accept() {
    Fixture fx;
    const std::uint32_t main = user_id("main");
    const std::uint32_t x = user_id("x");
    const std::uint32_t r = user_id("r");
    const std::uint32_t m = user_id("m");
    const std::uint32_t r2 = user_id("r2");
    std::vector<ast::Node*> statements{
        s_let(fx.arena, x, u32_type(fx.arena), e_u32(fx.arena, 1U), true),
        s_let(fx.arena, r, shared_ref(fx.arena), e_call_named(fx.arena, builtin::kFnBorrow, {e_ident(fx.arena, x)})),
        s_expr_stmt(fx.arena, e_call_named(fx.arena, builtin::kFnEndBorrow, {e_ident(fx.arena, r)})),
        s_let(fx.arena, m, mut_ref(fx.arena), e_call_named(fx.arena, builtin::kFnBorrowMut, {e_ident(fx.arena, x)})),
        s_expr_stmt(fx.arena, e_call_named(fx.arena, builtin::kFnEndBorrow, {e_ident(fx.arena, m)})),
        s_let(fx.arena, r2, shared_ref(fx.arena), e_call_named(fx.arena, builtin::kFnBorrow, {e_ident(fx.arena, x)})),
        s_expr_stmt(fx.arena, e_call_named(fx.arena, builtin::kFnEndBorrow, {e_ident(fx.arena, r2)})),
    };
    ast::Node* main_fn = d_fn(fx.arena, main, t_unit(fx.arena), s_block(fx.arena, statements));
    expect_accept(fx, *make_module(fx.arena, {main_fn}));
}

// CEP:ID: TEST-15
// CEP:WHAT: Moving a place while a loan on it is active is a move of a borrowed value.
void case_move_of_borrowed_reject() {
    Fixture fx;
    const std::uint32_t main = user_id("main");
    const std::uint32_t buffer = user_id("Buffer");
    const std::uint32_t data = user_id("data");
    const std::uint32_t b = user_id("b");
    const std::uint32_t r = user_id("r");
    const std::uint32_t c = user_id("c");
    std::vector<ast::Node*> statements{
        s_let(fx.arena, b, t_path(fx.arena, buffer),
              e_struct_literal(fx.arena, buffer, {{data, e_u32(fx.arena, 1U)}})),
        s_let(fx.arena, r, t_ref(fx.arena, t_path(fx.arena, buffer), false),
              e_call_named(fx.arena, builtin::kFnBorrow, {e_ident(fx.arena, b)})),
        s_let(fx.arena, c, t_path(fx.arena, buffer),
              e_unary(fx.arena, ast::UnaryOp::move_, e_ident(fx.arena, b))),
    };
    std::vector<ast::Node*> items = owned_struct_items(fx, buffer, data);
    items.push_back(d_fn(fx.arena, main, t_unit(fx.arena), s_block(fx.arena, statements)));
    expect_borrow_reject(fx, *make_module(fx.arena, items), core::DiagId::move_of_borrowed);
}

// CEP:ID: TEST-16
// CEP:WHAT: A reborrow derives a child loan from the parent handle and both terminate cleanly.
void case_reborrow_chain_accept() {
    Fixture fx;
    const std::uint32_t main = user_id("main");
    const std::uint32_t x = user_id("x");
    const std::uint32_t r = user_id("r");
    const std::uint32_t r2 = user_id("r2");
    std::vector<ast::Node*> statements{
        s_let(fx.arena, x, u32_type(fx.arena), e_u32(fx.arena, 1U)),
        s_let(fx.arena, r, shared_ref(fx.arena), e_call_named(fx.arena, builtin::kFnBorrow, {e_ident(fx.arena, x)})),
        s_let(fx.arena, r2, shared_ref(fx.arena), e_call_named(fx.arena, builtin::kFnReborrow, {e_ident(fx.arena, r)})),
        s_expr_stmt(fx.arena, e_call_named(fx.arena, builtin::kFnEndBorrow, {e_ident(fx.arena, r2)})),
        s_expr_stmt(fx.arena, e_call_named(fx.arena, builtin::kFnEndBorrow, {e_ident(fx.arena, r)})),
    };
    ast::Node* main_fn = d_fn(fx.arena, main, t_unit(fx.arena), s_block(fx.arena, statements));
    expect_accept(fx, *make_module(fx.arena, {main_fn}));
}

// CEP:ID: TEST-17
// CEP:WHAT: Binding the same name twice is rejected as shadowing.
void case_shadowing_reject() {
    Fixture fx;
    const std::uint32_t main = user_id("main");
    const std::uint32_t x = user_id("x");
    std::vector<ast::Node*> statements{
        s_let(fx.arena, x, u32_type(fx.arena), e_u32(fx.arena, 1U)),
        s_let(fx.arena, x, u32_type(fx.arena), e_u32(fx.arena, 1U)),
    };
    ast::Node* main_fn = d_fn(fx.arena, main, t_unit(fx.arena), s_block(fx.arena, statements));
    expect_type_reject(fx, *make_module(fx.arena, {main_fn}), core::DiagId::shadowing);
}

// CEP:ID: TEST-18
// CEP:WHAT: A non-Copy value in statement position without an explicit terminal action is an unused owned value.
void case_unused_owned_value_reject() {
    Fixture fx;
    const std::uint32_t main = user_id("main");
    const std::uint32_t buffer = user_id("Buffer");
    const std::uint32_t data = user_id("data");
    const std::uint32_t b = user_id("b");
    std::vector<ast::Node*> statements{
        s_let(fx.arena, b, t_path(fx.arena, buffer),
              e_struct_literal(fx.arena, buffer, {{data, e_u32(fx.arena, 1U)}})),
        s_expr_stmt(fx.arena, e_ident(fx.arena, b)),
    };
    std::vector<ast::Node*> items = owned_struct_items(fx, buffer, data);
    items.push_back(d_fn(fx.arena, main, t_unit(fx.arena), s_block(fx.arena, statements)));
    expect_type_reject(fx, *make_module(fx.arena, items), core::DiagId::unused_owned_value);
}

// CEP:ID: TEST-19
// CEP:WHAT: Reading a binding whose let carries no initializer reports an uninitialized read.
void case_uninitialized_let_read_reject() {
    Fixture fx;
    const std::uint32_t main = user_id("main");
    const std::uint32_t x = user_id("x");
    const std::uint32_t y = user_id("y");
    std::vector<ast::Node*> statements{
        s_let(fx.arena, x, u32_type(fx.arena), nullptr),
        s_let(fx.arena, y, u32_type(fx.arena), e_copy(fx.arena, e_ident(fx.arena, x))),
    };
    ast::Node* main_fn = d_fn(fx.arena, main, t_unit(fx.arena), s_block(fx.arena, statements));
    expect_borrow_reject(fx, *make_module(fx.arena, {main_fn}), core::DiagId::use_uninitialized);
}

const tether::test::CheckCase kCheckCases[] = {
    {"shared_loans_coexist_accept", case_shared_loans_coexist_accept},
    {"shared_exclusive_conflict_reject", case_shared_exclusive_conflict_reject},
    {"exclusive_exclusive_conflict_reject", case_exclusive_exclusive_conflict_reject},
    {"use_after_move_reject", case_use_after_move_reject},
    {"unterminated_branch_loan_reject", case_unterminated_branch_loan_reject},
    {"terminated_handle_read_reject", case_terminated_handle_read_reject},
    {"double_destruction_reject", case_double_destruction_reject},
    {"missing_destruction_reject", case_missing_destruction_reject},
    {"conditional_destruction_boundary", case_conditional_destruction_boundary},
    {"drop_terminates_accept", case_drop_terminates_accept},
    {"let_underscore_obligation_reject", case_let_underscore_obligation_reject},
    {"sequential_loans_accept", case_sequential_loans_accept},
    {"move_of_borrowed_reject", case_move_of_borrowed_reject},
    {"reborrow_chain_accept", case_reborrow_chain_accept},
    {"shadowing_reject", case_shadowing_reject},
    {"unused_owned_value_reject", case_unused_owned_value_reject},
    {"uninitialized_let_read_reject", case_uninitialized_let_read_reject},
};

}

auto main() -> int {
    for (const tether::test::CheckCase& entry : kCheckCases) {
        entry.run();
        std::printf("pass %s\n", entry.name);
    }
    std::printf("passed %zu borrow cases\n", sizeof(kCheckCases) / sizeof(kCheckCases[0]));
    return 0;
}

// CEP:ID: TEST-100

