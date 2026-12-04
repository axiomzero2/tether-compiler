// CEP:FILE: tests/unit/sema/borrow_test.cpp
// CEP:WHAT: Driver of the borrow unit suite: the shared harness definitions, the verdict helpers, the case table, and the pass-line main() of the cold ownership and borrowing checker (TOBA).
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

#include "borrow_cases.hpp"

#include "tether/core/arena.hpp"
#include "tether/core/diag.hpp"
#include "tether/core/diag_sink.hpp"
#include "tether/sema/borrow.hpp"
#include "tether/sema/names.hpp"
#include "tether/sema/typecheck.hpp"

namespace tether::sema_test::borrow {

// ---------------------------------------------------------------------------
// Harness: name table and fixture builders.
// ---------------------------------------------------------------------------

// User identifiers intern at kFirstUserNameId and above (names.hpp); the table
// hands out one stable id per spelling for the whole process run.
// CEP:WHAT: interns one user identifier spelling and returns its stable process-wide name id.
// CEP:WHY: stable ids keep every in-memory fixture deterministic across the process run.
// CEP:STATUS: complete
// CEP:FAILURE: none; a repeated spelling returns the first id, so later ids never shift.
// CEP:ASSUMES: builtin::kFirstUserNameId starts the user id range per names.hpp.
// CEP:COST: O(table size) per lookup on a table of a few dozen spellings.
// CEP:EVIDENCE: every builder and case in this file passes user_id results as name ids.
auto user_id(const std::string& spelling) -> std::uint32_t {
    static std::vector<std::pair<std::string, std::uint32_t>> table;
    for (const std::pair<std::string, std::uint32_t>& entry : table) {
        if (entry.first == spelling) {
            return entry.second;
        }
    }
    const std::uint32_t fresh =
        builtin::kFirstUserNameId + static_cast<std::uint32_t>(table.size());
    table.emplace_back(spelling, fresh);
    return fresh;
}

// --- type expressions.

// CEP:WHAT: builds a named-path type expression node in the fixture arena.
// CEP:WHY: fixture type annotations must name a type the checker can resolve.
// CEP:STATUS: complete
// CEP:FAILURE: none; the builder only fills node fields and runs no assertion.
// CEP:ASSUMES: the fixture arena was reserved and outlives the returned node.
// CEP:COST: one arena bump per node.
// CEP:EVIDENCE: the u32, bool, and ref type shorthands of every case fixture.
auto t_path(core::BumpArena& arena, std::uint32_t name) -> ast::TypeExpr* {
    ast::TypeExpr* type = arena.make<ast::TypeExpr>();
    type->kind = ast::NodeKind::type_path;
    type->name_id = name;
    return type;
}

// CEP:WHAT: builds a shared or mutable reference type over an element type.
// CEP:WHY: the is_mut bit drives the shared-versus-exclusive loan classification.
// CEP:STATUS: complete
// CEP:FAILURE: none; the builder only fills node fields and runs no assertion.
// CEP:ASSUMES: the element type node was allocated in the same arena.
// CEP:COST: one arena bump per node.
// CEP:EVIDENCE: the shared_ref and mut_ref shorthands of the loan cases.
auto t_ref(core::BumpArena& arena, ast::TypeExpr* element, bool is_mut) -> ast::TypeExpr* {
    ast::TypeExpr* type = arena.make<ast::TypeExpr>();
    type->kind = ast::NodeKind::type_ref;
    type->element = element;
    type->is_mut = is_mut;
    return type;
}

// CEP:WHAT: builds the unit type used as the return type of fixture functions.
// CEP:WHY: fixture functions need a concrete empty return type for the type checker.
// CEP:STATUS: complete
// CEP:FAILURE: none; the builder only fills node fields and runs no assertion.
// CEP:ASSUMES: the fixture arena was reserved before the call.
// CEP:COST: one arena bump per node.
// CEP:EVIDENCE: the return type of every d_fn fixture in this file.
auto t_unit(core::BumpArena& arena) -> ast::TypeExpr* {
    ast::TypeExpr* type = arena.make<ast::TypeExpr>();
    type->kind = ast::NodeKind::type_unit;
    return type;
}

// --- expressions.

// CEP:WHAT: allocates a bare expression node of the requested kind in the arena.
// CEP:WHY: every expression builder in this file starts from this allocation path.
// CEP:STATUS: complete
// CEP:FAILURE: none; the builder sets only the kind and leaves payloads to callers.
// CEP:ASSUMES: the fixture arena was reserved before the call.
// CEP:COST: one arena bump per node.
// CEP:EVIDENCE: every e_* builder allocates its node through this helper.
auto e_node(core::BumpArena& arena, ast::NodeKind kind) -> ast::Expr* {
    ast::Expr* expr = arena.make<ast::Expr>();
    expr->kind = kind;
    return expr;
}

// CEP:WHAT: builds an integer literal with a base kind and a type-suffix name id.
// CEP:WHY: typed literals attach concrete integer types to the values of the fixtures.
// CEP:STATUS: complete
// CEP:FAILURE: none; the builder only fills node fields and runs no assertion.
// CEP:ASSUMES: the literal-kind layout matches the builtin encodings of names.hpp.
// CEP:COST: one arena bump per node.
// CEP:EVIDENCE: the e_u32 shorthand used by nearly every case.
auto e_literal(core::BumpArena& arena, std::uint64_t value,
                std::uint32_t suffix_id) -> ast::Expr* {
    ast::Expr* expr = e_node(arena, ast::NodeKind::expr_literal);
    expr->literal_kind = builtin::kLiteralBaseInteger | (suffix_id << builtin::kLiteralKindShift);
    expr->integer_value = value;
    return expr;
}

// CEP:WHAT: builds a boolean literal expression from the requested truth value.
// CEP:WHY: branch conditions of the flow-sensitive cases need well-typed bool literals.
// CEP:STATUS: complete
// CEP:FAILURE: none; the builder only fills node fields and runs no assertion.
// CEP:ASSUMES: the true and false literal bases come from the builtin names.hpp table.
// CEP:COST: one arena bump per node.
// CEP:EVIDENCE: the if-condition fixtures of the branch cases.
auto e_bool(core::BumpArena& arena, bool value) -> ast::Expr* {
    ast::Expr* expr = e_node(arena, ast::NodeKind::expr_literal);
    expr->literal_kind = value ? builtin::kLiteralBaseTrue : builtin::kLiteralBaseFalse;
    return expr;
}

// CEP:WHAT: builds an identifier expression that references one name id.
// CEP:WHY: reads, borrows, moves, and callee names all travel as identifier nodes.
// CEP:STATUS: complete
// CEP:FAILURE: none; the builder only fills node fields and runs no assertion.
// CEP:ASSUMES: the name id comes from user_id or a builtin id in names.hpp.
// CEP:COST: one arena bump per node.
// CEP:EVIDENCE: every case builds operands and callees through this helper.
auto e_ident(core::BumpArena& arena, std::uint32_t name_id) -> ast::Expr* {
    ast::Expr* expr = e_node(arena, ast::NodeKind::expr_ident);
    expr->name_id = name_id;
    return expr;
}

// CEP:WHAT: builds a call expression with a callee and an argument pointer array.
// CEP:WHY: borrow, borrow_mut, end_borrow, and reborrow appear as builtin calls in fixtures.
// CEP:STATUS: complete
// CEP:FAILURE: none; the builder only fills node fields and runs no assertion.
// CEP:ASSUMES: the argument nodes were built in the same arena before the call.
// CEP:COST: one bump for the node plus one for a non-empty argument array.
// CEP:EVIDENCE: the e_call_named callers of every loan and termination case.
auto e_call(core::BumpArena& arena, ast::Expr* callee,
            const std::vector<ast::Expr*>& args) -> ast::Expr* {
    ast::Expr* expr = e_node(arena, ast::NodeKind::expr_call);
    expr->callee = callee;
    expr->args = pointer_array(arena, args);
    expr->arg_count = static_cast<std::uint32_t>(args.size());
    return expr;
}

auto e_call_named(core::BumpArena& arena, std::uint32_t callee_id,
                  const std::vector<ast::Expr*>& args) -> ast::Expr* {
    return e_call(arena, e_ident(arena, callee_id), args);
}

// CEP:WHAT: builds a field-access expression over a base expression and a field id.
// CEP:WHY: reading through a field place tests the place tracking of the walk.
// CEP:STATUS: complete
// CEP:FAILURE: none; the builder only fills node fields and runs no assertion.
// CEP:ASSUMES: the base expression and the field id were built in the same arena.
// CEP:COST: one arena bump per node.
// CEP:EVIDENCE: the field read of case_conditional_destruction_boundary.
auto e_field(core::BumpArena& arena, ast::Expr* base, std::uint32_t field_id) -> ast::Expr* {
    ast::Expr* expr = e_node(arena, ast::NodeKind::expr_field);
    expr->lhs = base;
    expr->name_id = field_id;
    return expr;
}

// CEP:WHAT: builds a unary expression carrying an operator tag over one operand.
// CEP:WHY: the move operator is how fixtures express explicit moves of owned values.
// CEP:STATUS: complete
// CEP:FAILURE: none; the builder only fills node fields and runs no assertion.
// CEP:ASSUMES: the operator tag matches the unary encoding the checkers decode.
// CEP:COST: one arena bump per node.
// CEP:EVIDENCE: the move fixtures of the use-after-move and move-of-borrowed cases.
auto e_unary(core::BumpArena& arena, ast::UnaryOp op, ast::Expr* operand) -> ast::Expr* {
    ast::Expr* expr = e_node(arena, ast::NodeKind::expr_unary);
    expr->unary_op = static_cast<std::uint8_t>(op);
    expr->lhs = operand;
    return expr;
}

// The parser lowers the copy and drop keywords to these dedicated forms.
// CEP:WHAT: builds the dedicated copy-form expression over one operand.
// CEP:WHY: the walk treats the copy form as a read, so terminated handles are read through it.
// CEP:STATUS: complete
// CEP:FAILURE: none; the builder only fills node fields and runs no assertion.
// CEP:ASSUMES: the parser lowers copy to expr_copy with the operand in lhs.
// CEP:COST: one arena bump per node.
// CEP:EVIDENCE: the handle reads of the terminated-handle and conditional-destruction cases.
auto e_copy(core::BumpArena& arena, ast::Expr* operand) -> ast::Expr* {
    ast::Expr* expr = e_node(arena, ast::NodeKind::expr_copy);
    expr->lhs = operand;
    return expr;
}

// CEP:WHAT: builds the dedicated drop-form expression over one operand.
// CEP:WHY: drop is the explicit terminal action that discharges a destruction obligation.
// CEP:STATUS: complete
// CEP:FAILURE: none; the builder only fills node fields and runs no assertion.
// CEP:ASSUMES: the parser lowers drop to expr_drop with the operand in lhs.
// CEP:COST: one arena bump per node.
// CEP:EVIDENCE: the terminal actions of the destruction cases.
auto e_drop(core::BumpArena& arena, ast::Expr* operand) -> ast::Expr* {
    ast::Expr* expr = e_node(arena, ast::NodeKind::expr_drop);
    expr->lhs = operand;
    return expr;
}

// CEP:WHAT: builds an if expression with a condition and one then block.
// CEP:WHY: branch-shaped fixtures exercise the flow merge of loan and initialization states.
// CEP:STATUS: complete
// CEP:FAILURE: none; the builder only fills node fields and runs no assertion.
// CEP:ASSUMES: the condition expression and the block were built in the same arena.
// CEP:COST: one arena bump per node.
// CEP:EVIDENCE: the branch fixtures of the unterminated-loan and conditional-destruction cases.
auto e_if(core::BumpArena& arena, ast::Expr* condition, ast::Block* then_body) -> ast::Expr* {
    ast::Expr* expr = e_node(arena, ast::NodeKind::expr_if);
    expr->lhs = condition;
    expr->body = then_body;
    return expr;
}

// CEP:ID: BORROW-107
// CEP:WHAT: builds a struct literal from name/expression initializer pairs.
// CEP:WHY: constructing the non-Copy struct is what creates the obligations the cases enforce.
// CEP:STATUS: complete
// CEP:FAILURE: none; the builder only fills node fields and runs no assertion.
// CEP:ASSUMES: the struct id and field ids refer to a struct declared in the same module.
// CEP:COST: one bump per node and field pair plus the pointer array.
// CEP:EVIDENCE: the Buffer fixtures of the ownership cases.
auto e_struct_literal(core::BumpArena& arena, std::uint32_t struct_id,
                      const std::vector<std::pair<std::uint32_t, ast::Expr*>>& fields)
    -> ast::Expr* {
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

// CEP:WHAT: builds a block node that holds a statement pointer array.
// CEP:WHY: function bodies and branch bodies both arrive as blocks for the walk.
// CEP:STATUS: complete
// CEP:FAILURE: none; the builder only fills node fields and runs no assertion.
// CEP:ASSUMES: the statement nodes were allocated in the same arena.
// CEP:COST: one bump for the node plus one for a non-empty statement array.
// CEP:EVIDENCE: the body of every fixture function and every branch block.
auto s_block(core::BumpArena& arena, const std::vector<ast::Node*>& statements) -> ast::Block* {
    ast::Block* block = arena.make<ast::Block>();
    block->kind = ast::NodeKind::block;
    block->statements = pointer_array(arena, statements);
    block->statement_count = static_cast<std::uint32_t>(statements.size());
    return block;
}

// The parser emits let_stmt for let statements; the walk and checker treat it
// as the VarDecl layout.
// CEP:WHAT: builds a let-statement declaration with name, type, initializer, and mutability.
// CEP:WHY: bindings are the substrate every loan, move, and initialization case builds on.
// CEP:STATUS: complete
// CEP:FAILURE: none; the builder only fills node fields and runs no assertion.
// CEP:ASSUMES: let_stmt shares the VarDecl layout the walker and checkers decode.
// CEP:COST: one arena bump per node.
// CEP:EVIDENCE: the statement lists of nearly every case in this file.
auto s_let(core::BumpArena& arena, std::uint32_t name_id, ast::TypeExpr* declared,
           ast::Expr* initializer, bool is_mut) -> ast::Node* {
    ast::VarDecl* decl = arena.make<ast::VarDecl>();
    decl->kind = ast::NodeKind::let_stmt;
    decl->name_id = name_id;
    decl->declared_type = declared;
    decl->initializer = initializer;
    decl->is_mut = is_mut;
    return decl;
}

// `let _: Type = value;` records the explicit-discard form.
// CEP:WHAT: builds the let-underscore declaration that marks an explicit discard.
// CEP:WHY: the obligation boundary of the discard form is pinned by its own rejection case.
// CEP:STATUS: complete
// CEP:FAILURE: none; the builder only fills node fields and runs no assertion.
// CEP:ASSUMES: is_let_underscore is the only marker the walk needs for the discard form.
// CEP:COST: one arena bump per node.
// CEP:EVIDENCE: case_let_underscore_obligation_reject of this file.
auto s_let_underscore(core::BumpArena& arena, ast::TypeExpr* declared,
                      ast::Expr* initializer) -> ast::Node* {
    ast::VarDecl* decl = arena.make<ast::VarDecl>();
    decl->kind = ast::NodeKind::let_stmt;
    decl->is_let_underscore = true;
    decl->declared_type = declared;
    decl->initializer = initializer;
    return decl;
}

// Terminated expression statements arrive as expr_stmt wrappers with the
// payload in lhs (the parser contract shared with the walker).
// CEP:WHAT: wraps one expression payload into an expr_stmt statement node.
// CEP:WHY: statement-position expressions must carry the wrapper the walker decodes.
// CEP:STATUS: complete
// CEP:FAILURE: none; the builder only fills node fields and runs no assertion.
// CEP:ASSUMES: the parser stores the statement payload in lhs for expr_stmt nodes.
// CEP:COST: one arena bump per node.
// CEP:EVIDENCE: the end_borrow and drop statements of the termination cases.
auto s_expr_stmt(core::BumpArena& arena, ast::Expr* payload) -> ast::Node* {
    ast::Expr* wrapper = e_node(arena, ast::NodeKind::expr_stmt);
    wrapper->lhs = payload;
    return wrapper;
}

// CEP:WHAT: builds one struct field declaration with a name id and a type.
// CEP:WHY: the declared field order fixes the layout the struct literals construct.
// CEP:STATUS: complete
// CEP:FAILURE: none; the builder only fills node fields and runs no assertion.
// CEP:ASSUMES: the type node was allocated in the same arena.
// CEP:COST: one arena bump per node.
// CEP:EVIDENCE: the d_struct callers that build the shared non-Copy struct.
auto d_field(core::BumpArena& arena, std::uint32_t name_id, ast::TypeExpr* type) -> ast::Field* {
    ast::Field* field = arena.make<ast::Field>();
    field->kind = ast::NodeKind::field;
    field->name_id = name_id;
    field->type = type;
    return field;
}

// CEP:WHAT: builds a struct declaration from a name id and name/type field pairs.
// CEP:WHY: the one non-Copy struct is what makes the owned values of the cases destructible.
// CEP:STATUS: complete
// CEP:FAILURE: none; the builder only fills node fields and runs no assertion.
// CEP:ASSUMES: the field pairs are few and the fixture arena outlives the declaration.
// CEP:COST: one bump per field plus the node and the pointer array.
// CEP:EVIDENCE: owned_struct_items of the ownership cases.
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

// CEP:WHAT: builds a function declaration with a name, return type, and body block.
// CEP:WHY: every fixture wraps its statements in one main-like function the checkers walk.
// CEP:STATUS: complete
// CEP:FAILURE: none; the builder only fills node fields and runs no assertion.
// CEP:ASSUMES: the body block and the return type were allocated in the same arena.
// CEP:COST: one arena bump per node.
// CEP:EVIDENCE: the single fixture function of every case in this file.
auto d_fn(core::BumpArena& arena, std::uint32_t name_id, ast::TypeExpr* return_type,
          ast::Block* body) -> ast::Node* {
    ast::FnDecl* decl = arena.make<ast::FnDecl>();
    decl->kind = ast::NodeKind::function_decl;
    decl->name_id = name_id;
    decl->return_type = return_type;
    decl->body = body;
    return decl;
}

// CEP:WHAT: builds a module node that holds a top-level item pointer array.
// CEP:WHY: the checkers run per module, so every fixture needs one module root.
// CEP:STATUS: complete
// CEP:FAILURE: none; the builder only fills node fields and runs no assertion.
// CEP:ASSUMES: the item nodes were allocated in the same arena.
// CEP:COST: one bump for the node plus one for a non-empty item array.
// CEP:EVIDENCE: the module passed to every expect_* verdict call in this file.
auto make_module(core::BumpArena& arena, const std::vector<ast::Node*>& items) -> ast::Module* {
    ast::Module* module = arena.make<ast::Module>();
    module->kind = ast::NodeKind::module;
    module->items = pointer_array(arena, items);
    module->item_count = static_cast<std::uint32_t>(items.size());
    return module;
}

// --- shorthand types and literals.

auto u32_type(core::BumpArena& arena) -> ast::TypeExpr* {
    return t_path(arena, builtin::kTypeU32);
}
auto bool_type(core::BumpArena& arena) -> ast::TypeExpr* {
    return t_path(arena, builtin::kTypeBool);
}
auto e_u32(core::BumpArena& arena, std::uint64_t value) -> ast::Expr* {
    return e_literal(arena, value, builtin::kTypeU32);
}

auto shared_ref(core::BumpArena& arena) -> ast::TypeExpr* {
    return t_ref(arena, u32_type(arena), false);
}
auto mut_ref(core::BumpArena& arena) -> ast::TypeExpr* {
    return t_ref(arena, u32_type(arena), true);
}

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
// CEP:WHY: accept cases pin that the borrow stage never rejects conforming programs.
// CEP:STATUS: complete
// CEP:FAILURE: a failed assert aborts the binary (-UNDEBUG) after printing unexpected diagnostics.
// CEP:ASSUMES: the fixture type-checks first, so any diagnostic seen belongs to the borrow stage.
// CEP:COST: one type-check pass and one borrow pass over a small fixture.
// CEP:EVIDENCE: the zero-diagnostic asserts here; the accept cases listed in the case table.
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
// CEP:WHY: each rejection rule of TTH-004 must surface as its own diagnostic id.
// CEP:STATUS: complete
// CEP:FAILURE: a failed assert aborts the binary (-UNDEBUG) after printing expected and seen ids.
// CEP:ASSUMES: the type checker accepted the fixture first, so only the borrow stage can reject.
// CEP:COST: one type-check pass and one borrow pass over a small fixture.
// CEP:EVIDENCE: the rejection and id-presence asserts; listed in the case table of the test main.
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
// CEP:WHY: the fixed pipeline order means a type rejection never leaks into borrow verdicts.
// CEP:STATUS: complete
// CEP:FAILURE: a failed assert aborts the binary (-UNDEBUG) after printing expected and seen ids.
// CEP:ASSUMES: the fixture is type-invalid only, with the named diagnostic among its failures.
// CEP:COST: one type-check pass over a small fixture.
// CEP:EVIDENCE: the rejection and id-presence asserts; listed in the case table of the test main.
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

} // namespace tether::sema_test::borrow

using tether::sema_test::borrow::kCheckCases;

// CEP:WHAT: runs every case in the case table and prints one pass line per case.
// CEP:WHY: the case table is the evidence contract; its pass lines are the visible proof.
// CEP:STATUS: complete
// CEP:FAILURE: a failing assert aborts the binary through the standard assert path (-UNDEBUG).
// CEP:ASSUMES: case functions never throw; assert is active because tests build with -UNDEBUG.
// CEP:COST: constant per case over seventeen small in-memory cases.
// CEP:EVIDENCE: the pass lines of the run; exit zero means every case in the table ran.
auto main() -> int {
    for (const tether::test::CheckCase& entry : kCheckCases) {
        entry.run();
        std::printf("pass %s\n", entry.name);
    }
    std::printf("passed %zu borrow cases\n", sizeof(kCheckCases) / sizeof(kCheckCases[0]));
    return 0;
}

// CEP:ID: TEST-100
