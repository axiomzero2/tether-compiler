// CEP:FILE: tests/unit/sema/borrow_cases.cpp
// CEP:WHAT: Assert-based unit tests for the cold ownership and borrowing checker (TOBA): the seventeen named accept and reject cases of the loan, move, initialization, and destruction rules the borrow stage enforces.
// CEP:WHY: Every acceptance and rejection rule of TTH-004 that the borrow stage owns must be pinned by a named case; the suite is the evidence contract for the safety core of the pipeline.
// CEP:CLASS: CC
// CEP:STATUS: complete
// CEP:FAILURE: a failed assertion aborts the binary through the standard assert path (-UNDEBUG); no silent substitutions exist.
// CEP:ASSUMES: cases build in-memory AST modules directly through the arena (the parser front end is a separate stage with its own suite) with the node shapes the pipeline consumes (let_stmt declarations, expr_stmt wrappers, expr_copy/expr_drop forms) and run the real TypeChecker::check followed by BorrowChecker::check per module; user name ids start at kFirstUserNameId per names.hpp.
// CEP:COST: microseconds per case; each case owns a fresh arena and sink.
// CEP:EVIDENCE: main() prints one pass line per case and exits zero only when every assertion holds.

#include "borrow_cases.hpp"

namespace tether::sema_test::borrow {

// ---------------------------------------------------------------------------
// Cases.
// ---------------------------------------------------------------------------

// CEP:ID: TEST-3
// CEP:WHAT: Two shared loans over one place coexist; both handles terminate cleanly.
// CEP:WHY: shared loans must coexist; rejecting two shared loans would be a false conflict.
// CEP:STATUS: complete
// CEP:FAILURE: a failed assert in expect_accept aborts the binary (-UNDEBUG) before the pass line.
// CEP:ASSUMES: the type checker accepted the fixture before the borrow checker runs.
// CEP:COST: O(source) check of a small fixture.
// CEP:EVIDENCE: the zero-diagnostic assertions of expect_accept; listed in the case table.
void case_shared_loans_coexist_accept() {
    Fixture fx;
    const std::uint32_t main = user_id("main");
    const std::uint32_t x = user_id("x");
    const std::uint32_t r = user_id("r");
    const std::uint32_t s = user_id("s");
    std::vector<ast::Node*> statements{
        s_let(fx.arena, x, u32_type(fx.arena), e_u32(fx.arena, 1U)),
        s_let(fx.arena, r, shared_ref(fx.arena),
              e_call_named(fx.arena, builtin::kFnBorrow, {e_ident(fx.arena, x)})),
        s_let(fx.arena, s, shared_ref(fx.arena),
              e_call_named(fx.arena, builtin::kFnBorrow, {e_ident(fx.arena, x)})),
        s_expr_stmt(fx.arena,
                    e_call_named(fx.arena, builtin::kFnEndBorrow, {e_ident(fx.arena, r)})),
        s_expr_stmt(fx.arena,
                    e_call_named(fx.arena, builtin::kFnEndBorrow, {e_ident(fx.arena, s)})),
    };
    ast::Node* main_fn = d_fn(fx.arena, main, t_unit(fx.arena), s_block(fx.arena, statements));
    expect_accept(fx, *make_module(fx.arena, {main_fn}));
}

// CEP:ID: TEST-4
// CEP:WHAT: An exclusive loan over a place with an active shared loan is a borrow conflict.
// CEP:WHY: an exclusive loan must conflict with any active shared loan on the same place.
// CEP:STATUS: complete
// CEP:FAILURE: a failed assert in expect_borrow_reject aborts the binary (-UNDEBUG).
// CEP:ASSUMES: the type checker accepted the fixture before the borrow checker runs.
// CEP:COST: O(source) check of a small fixture.
// CEP:EVIDENCE: the borrow_conflict assert of expect_borrow_reject; listed in the case table.
void case_shared_exclusive_conflict_reject() {
    Fixture fx;
    const std::uint32_t main = user_id("main");
    const std::uint32_t x = user_id("x");
    const std::uint32_t r = user_id("r");
    const std::uint32_t m = user_id("m");
    std::vector<ast::Node*> statements{
        s_let(fx.arena, x, u32_type(fx.arena), e_u32(fx.arena, 1U), true),
        s_let(fx.arena, r, shared_ref(fx.arena),
              e_call_named(fx.arena, builtin::kFnBorrow, {e_ident(fx.arena, x)})),
        s_let(fx.arena, m, mut_ref(fx.arena),
              e_call_named(fx.arena, builtin::kFnBorrowMut, {e_ident(fx.arena, x)})),
    };
    ast::Node* main_fn = d_fn(fx.arena, main, t_unit(fx.arena), s_block(fx.arena, statements));
    expect_borrow_reject(fx, *make_module(fx.arena, {main_fn}), core::DiagId::borrow_conflict);
}

// CEP:ID: TEST-5
// CEP:WHAT: A second exclusive loan over the same place is a borrow conflict.
// CEP:WHY: two exclusive loans over one place can never coexist, mutable or not.
// CEP:STATUS: complete
// CEP:FAILURE: a failed assert in expect_borrow_reject aborts the binary (-UNDEBUG).
// CEP:ASSUMES: the type checker accepted the fixture before the borrow checker runs.
// CEP:COST: O(source) check of a small fixture.
// CEP:EVIDENCE: the borrow_conflict assert of expect_borrow_reject; listed in the case table.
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
// CEP:WHY: move tracking must keep the moved-from state sticky across later statements.
// CEP:STATUS: complete
// CEP:FAILURE: a failed assert in expect_borrow_reject aborts the binary (-UNDEBUG).
// CEP:ASSUMES: the type checker accepted the fixture before the borrow checker runs.
// CEP:COST: O(source) check of a small fixture.
// CEP:EVIDENCE: the use_after_move assert of expect_borrow_reject; listed in the case table.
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
// CEP:WHY: an unterminated loan created in a branch must survive the flow merge at the join.
// CEP:STATUS: complete
// CEP:FAILURE: a failed assert in expect_borrow_reject aborts the binary (-UNDEBUG).
// CEP:ASSUMES: the type checker accepted the fixture before the borrow checker runs.
// CEP:COST: O(source) check of a small fixture.
// CEP:EVIDENCE: the borrow_conflict assert of expect_borrow_reject; listed in the case table.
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
        s_let(fx.arena, r, shared_ref(fx.arena),
              e_call_named(fx.arena, builtin::kFnBorrow, {e_ident(fx.arena, x)})),
    };
    ast::Node* main_fn = d_fn(fx.arena, main, t_unit(fx.arena), s_block(fx.arena, statements));
    expect_borrow_reject(fx, *make_module(fx.arena, {main_fn}), core::DiagId::borrow_conflict);
}

// CEP:ID: TEST-8
// CEP:WHAT: Reading a handle after its loan was terminated reports an uninitialized read.
// CEP:WHY: end_borrow uninitializes the handle slot, so reading it afterwards must be rejected.
// CEP:STATUS: complete
// CEP:FAILURE: a failed assert in expect_borrow_reject aborts the binary (-UNDEBUG).
// CEP:ASSUMES: the type checker accepted the fixture before the borrow checker runs.
// CEP:COST: O(source) check of a small fixture.
// CEP:EVIDENCE: the use_uninitialized assert of expect_borrow_reject; listed in the case table.
void case_terminated_handle_read_reject() {
    Fixture fx;
    const std::uint32_t main = user_id("main");
    const std::uint32_t x = user_id("x");
    const std::uint32_t r = user_id("r");
    const std::uint32_t y = user_id("y");
    std::vector<ast::Node*> statements{
        s_let(fx.arena, x, u32_type(fx.arena), e_u32(fx.arena, 1U)),
        s_let(fx.arena, r, shared_ref(fx.arena),
              e_call_named(fx.arena, builtin::kFnBorrow, {e_ident(fx.arena, x)})),
        s_expr_stmt(fx.arena,
                    e_call_named(fx.arena, builtin::kFnEndBorrow, {e_ident(fx.arena, r)})),
        s_let(fx.arena, y, shared_ref(fx.arena), e_copy(fx.arena, e_ident(fx.arena, r))),
    };
    ast::Node* main_fn = d_fn(fx.arena, main, t_unit(fx.arena), s_block(fx.arena, statements));
    expect_borrow_reject(fx, *make_module(fx.arena, {main_fn}), core::DiagId::use_uninitialized);
}

// CEP:ID: TEST-9
// CEP:WHAT: Destroying the same owned value twice is a double destruction.
// CEP:WHY: destruction obligations are one-shot; a second drop over the same binding is rejected.
// CEP:STATUS: complete
// CEP:FAILURE: a failed assert in expect_borrow_reject aborts the binary (-UNDEBUG).
// CEP:ASSUMES: the type checker accepted the fixture before the borrow checker runs.
// CEP:COST: O(source) check of a small fixture.
// CEP:EVIDENCE: the double_destruction assert of expect_borrow_reject; listed in the case table.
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
// CEP:WHY: a non-Copy binding must discharge its obligation before scope exit or be rejected.
// CEP:STATUS: complete
// CEP:FAILURE: a failed assert in expect_borrow_reject aborts the binary (-UNDEBUG).
// CEP:ASSUMES: the type checker accepted the fixture before the borrow checker runs.
// CEP:COST: O(source) check of a small fixture.
// CEP:EVIDENCE: the missing_destruction assert of expect_borrow_reject; listed in the case table.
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
// CEP:WHY: the straight-line enforcement boundary is today's contract; both sides are pinned.
// CEP:STATUS: complete
// CEP:FAILURE: a failed assert in either verdict helper aborts the binary (-UNDEBUG).
// CEP:ASSUMES: straight-line-only destruction enforcement is the documented behavior today.
// CEP:COST: two small fixtures, each one type-check pass and one borrow pass.
// CEP:EVIDENCE: the accept and the use_uninitialized reject of this case; in the case table.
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
    items_strict.push_back(d_fn(strict.arena, main, t_unit(strict.arena),
                                s_block(strict.arena, statements_strict)));
    expect_borrow_reject(strict, *make_module(strict.arena, items_strict),
                         core::DiagId::use_uninitialized);
}

// CEP:ID: TEST-12
// CEP:WHAT: drop(value) is the explicit terminal action: the binding discharges without diagnostics.
// CEP:WHY: drop(value) must count as a terminal action that discharges the obligation.
// CEP:STATUS: complete
// CEP:FAILURE: a failed assert in expect_accept aborts the binary (-UNDEBUG) before the pass line.
// CEP:ASSUMES: the type checker accepted the fixture before the borrow checker runs.
// CEP:COST: O(source) check of a small fixture.
// CEP:EVIDENCE: the zero-diagnostic assertions of expect_accept; listed in the case table.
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
// CEP:WHY: the discard form must not discharge obligations; only terminal actions may.
// CEP:STATUS: complete
// CEP:FAILURE: a failed assert in expect_borrow_reject aborts the binary (-UNDEBUG).
// CEP:ASSUMES: the walk binds a slot for let-underscore and the type checker accepts the fixture.
// CEP:COST: O(source) check of a small fixture.
// CEP:EVIDENCE: the missing_destruction assert of expect_borrow_reject; listed in the case table.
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
// CEP:WHY: a terminated loan must free the place, so sequential loans never conflict.
// CEP:STATUS: complete
// CEP:FAILURE: a failed assert in expect_accept aborts the binary (-UNDEBUG) before the pass line.
// CEP:ASSUMES: the type checker accepted the fixture before the borrow checker runs.
// CEP:COST: O(source) check of a small fixture.
// CEP:EVIDENCE: the zero-diagnostic assertions of expect_accept; listed in the case table.
void case_sequential_loans_accept() {
    Fixture fx;
    const std::uint32_t main = user_id("main");
    const std::uint32_t x = user_id("x");
    const std::uint32_t r = user_id("r");
    const std::uint32_t m = user_id("m");
    const std::uint32_t r2 = user_id("r2");
    std::vector<ast::Node*> statements{
        s_let(fx.arena, x, u32_type(fx.arena), e_u32(fx.arena, 1U), true),
        s_let(fx.arena, r, shared_ref(fx.arena),
              e_call_named(fx.arena, builtin::kFnBorrow, {e_ident(fx.arena, x)})),
        s_expr_stmt(fx.arena,
                    e_call_named(fx.arena, builtin::kFnEndBorrow, {e_ident(fx.arena, r)})),
        s_let(fx.arena, m, mut_ref(fx.arena),
              e_call_named(fx.arena, builtin::kFnBorrowMut, {e_ident(fx.arena, x)})),
        s_expr_stmt(fx.arena,
                    e_call_named(fx.arena, builtin::kFnEndBorrow, {e_ident(fx.arena, m)})),
        s_let(fx.arena, r2, shared_ref(fx.arena),
              e_call_named(fx.arena, builtin::kFnBorrow, {e_ident(fx.arena, x)})),
        s_expr_stmt(fx.arena,
                    e_call_named(fx.arena, builtin::kFnEndBorrow, {e_ident(fx.arena, r2)})),
    };
    ast::Node* main_fn = d_fn(fx.arena, main, t_unit(fx.arena), s_block(fx.arena, statements));
    expect_accept(fx, *make_module(fx.arena, {main_fn}));
}

// CEP:ID: TEST-15
// CEP:WHAT: Moving a place while a loan on it is active is a move of a borrowed value.
// CEP:WHY: an active loan must pin the owner in place; moving it invalidates the loan.
// CEP:STATUS: complete
// CEP:FAILURE: a failed assert in expect_borrow_reject aborts the binary (-UNDEBUG).
// CEP:ASSUMES: the type checker accepted the fixture before the borrow checker runs.
// CEP:COST: O(source) check of a small fixture.
// CEP:EVIDENCE: the move_of_borrowed assert of expect_borrow_reject; listed in the case table.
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
// CEP:WHY: a reborrow must derive a child loan from the parent handle and terminate cleanly.
// CEP:STATUS: complete
// CEP:FAILURE: a failed assert in expect_accept aborts the binary (-UNDEBUG) before the pass line.
// CEP:ASSUMES: the type checker accepted the fixture before the borrow checker runs.
// CEP:COST: O(source) check of a small fixture.
// CEP:EVIDENCE: the zero-diagnostic assertions of expect_accept; listed in the case table.
void case_reborrow_chain_accept() {
    Fixture fx;
    const std::uint32_t main = user_id("main");
    const std::uint32_t x = user_id("x");
    const std::uint32_t r = user_id("r");
    const std::uint32_t r2 = user_id("r2");
    std::vector<ast::Node*> statements{
        s_let(fx.arena, x, u32_type(fx.arena), e_u32(fx.arena, 1U)),
        s_let(fx.arena, r, shared_ref(fx.arena),
              e_call_named(fx.arena, builtin::kFnBorrow, {e_ident(fx.arena, x)})),
        s_let(fx.arena, r2, shared_ref(fx.arena),
              e_call_named(fx.arena, builtin::kFnReborrow, {e_ident(fx.arena, r)})),
        s_expr_stmt(fx.arena,
                    e_call_named(fx.arena, builtin::kFnEndBorrow, {e_ident(fx.arena, r2)})),
        s_expr_stmt(fx.arena,
                    e_call_named(fx.arena, builtin::kFnEndBorrow, {e_ident(fx.arena, r)})),
    };
    ast::Node* main_fn = d_fn(fx.arena, main, t_unit(fx.arena), s_block(fx.arena, statements));
    expect_accept(fx, *make_module(fx.arena, {main_fn}));
}

// CEP:ID: TEST-17
// CEP:WHAT: Binding the same name twice is rejected as shadowing.
// CEP:WHY: name binding belongs to the type checker, so shadowing is rejected before borrowing.
// CEP:STATUS: complete
// CEP:FAILURE: a failed assert in expect_type_reject aborts the binary (-UNDEBUG).
// CEP:ASSUMES: the fixture is well-formed apart from the duplicate binding of the same name.
// CEP:COST: one type-check pass over a small fixture.
// CEP:EVIDENCE: the shadowing assert of expect_type_reject; listed in the case table.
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
// CEP:WHY: a bare owned value in statement position is not a use and must be rejected early.
// CEP:STATUS: complete
// CEP:FAILURE: a failed assert in expect_type_reject aborts the binary (-UNDEBUG).
// CEP:ASSUMES: the fixture is well-formed apart from the unused statement-position value.
// CEP:COST: one type-check pass over a small fixture.
// CEP:EVIDENCE: the unused_owned_value assert of expect_type_reject; listed in the case table.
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
// CEP:WHY: a let without an initializer leaves the slot uninitialized; reading it is rejected.
// CEP:STATUS: complete
// CEP:FAILURE: a failed assert in expect_borrow_reject aborts the binary (-UNDEBUG).
// CEP:ASSUMES: the type checker accepted the fixture, including the null initializer, first.
// CEP:COST: O(source) check of a small fixture.
// CEP:EVIDENCE: the use_uninitialized assert of expect_borrow_reject; listed in the case table.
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

} // namespace tether::sema_test::borrow
