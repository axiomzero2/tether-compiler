// CEP:FILE: tests/unit/parser/parser_test.cpp
// CEP:WHAT: Runs the parser conformance case table in order and prints one pass line per case.
// CEP:WHY: TTH-002 section 15 makes the PAR rows mandatory conformance and every downstream stage consumes the AST shapes asserted here.
// CEP:CLASS: CC
// CEP:STATUS: complete
// CEP:FAILURE: a failed assertion aborts the binary through the standard assert path; no silent substitutions exist.
// CEP:ASSUMES: single-threaded execution; each case owns a fresh Session with its own arena and sink; the parser owns its interner and reserves it from the session arena; one parse per session.
// CEP:COST: microseconds per case except the depth cases, which build bounded nested sources; no heap growth beyond the session storage vector.
// CEP:EVIDENCE: main() exits zero only when every assertion of parser_cases.cpp holds.

#include <cassert>
#include <cstddef>
#include <cstdio>
#include <span>
#include <string_view>

#include "../test_case.hpp"

#include "parser_cases.hpp"

namespace tether::parser_test {

// --- Session fixture and navigation helpers. ---

// CEP:WHAT: prepares one test session with a fresh arena reservation.
// CEP:WHY: every case needs an isolated, deterministic memory setup matching the parser construction contract.
// CEP:STATUS: complete
// CEP:FAILURE: none; the reservation only installs the storage span.
// CEP:ASSUMES: the session storage vector is empty or resizable before the call.
// CEP:COST: one arena reservation per session.
// CEP:EVIDENCE: used by every parser case in parser_cases.cpp.
auto open_session(Session& session) -> void {
    session.storage.assign(kSessionArenaBytes, std::byte{0});
    session.arena.reserve(std::span<std::byte>{session.storage.data(), session.storage.size()});
}

// CEP:WHAT: parses one source view through a fresh session-owned Parser and returns the module.
// CEP:WHY: the cases assert whole modules; the parser and its interner must outlive the call for text checks.
// CEP:STATUS: complete
// CEP:FAILURE: a null module is returned verbatim; the caller asserts on it.
// CEP:ASSUMES: one parse per session because the interner reserve is bump-allocated and never released.
// CEP:COST: one interner reservation plus the parse itself.
// CEP:EVIDENCE: used by every parser case in parser_cases.cpp.
auto parse_source(Session& session, std::string_view source) -> ast::Module* {
    session.parser.emplace(source, session.arena, session.sink);
    return session.parser->parse_unit();
}

// CEP:WHAT: reports whether the session sink holds at least one diagnostic with the given id; cases assert rule identities, not ordering.
// CEP:WHY: the parser's diagnostic order is unspecified, so identity checks must not depend on it.
// CEP:STATUS: complete
// CEP:FAILURE: a wrong answer surfaces as a failed assert in the calling case.
// CEP:ASSUMES: the sink keeps every diagnostic of the parse in its records.
// CEP:COST: O(diagnostics) scan per call.
// CEP:EVIDENCE: used by the rejection cases run through kCheckCases in main().
auto seen_diagnostic(const Session& session, DiagId id) -> bool {
    for (const core::Diagnostic& record : session.sink.diagnostics()) {
        if (record.id == id) {
            return true;
        }
    }
    return false;
}

// CEP:WHAT: parses one malformed source in a private session and asserts the named diagnostic fires.
// CEP:WHY: most negative rows only need one named diagnostic to fire, not exact counts.
// CEP:STATUS: complete
// CEP:FAILURE: a failing assert aborts the binary; the case's pass line never prints.
// CEP:ASSUMES: one parse per session; the parser owns its interner.
// CEP:COST: one small-fixture parse plus an O(diagnostics) id scan.
// CEP:EVIDENCE: used by the rejection rows run through kCheckCases in main().
auto rejects(std::string_view source, DiagId id) -> void {
    Session session{};
    open_session(session);
    const ast::Module* module = parse_source(session, source);
    assert(module != nullptr);
    assert(seen_diagnostic(session, id));
}

// CEP:WHAT: parses one malformed source and asserts exactly one diagnostic of the given id.
// CEP:WHY: some rows pin exactly one diagnostic to also catch spurious extra errors.
// CEP:STATUS: complete
// CEP:FAILURE: a failing assert aborts the binary; the case's pass line never prints.
// CEP:ASSUMES: the sink records diagnostics in emission order.
// CEP:COST: one small-fixture parse plus constant-time count checks.
// CEP:EVIDENCE: used by the single-error rows run through kCheckCases in main().
auto rejects_exactly(std::string_view source, DiagId id) -> void {
    Session session{};
    open_session(session);
    const ast::Module* module = parse_source(session, source);
    assert(module != nullptr);
    assert(session.sink.error_count() == 1U);
    assert(session.sink.diagnostics()[0U].id == id);
}

// CEP:WHAT: navigates to the index-th function declaration of a module; null when absent.
// CEP:WHY: cases reach function bodies by item index without repeating bounds checks.
// CEP:STATUS: complete
// CEP:FAILURE: a null result surfaces as a failed assert in the calling case.
// CEP:ASSUMES: module items are indexed in source order; callers pass a function index.
// CEP:COST: constant per call.
// CEP:EVIDENCE: used by the structural cases run through kCheckCases in main().
auto fn_at(const ast::Module* module, std::uint32_t index) -> const ast::FnDecl* {
    if (module == nullptr || index >= module->item_count || module->items[index]->kind != NodeKind::function_decl) {
        return nullptr;
    }
    return static_cast<const ast::FnDecl*>(module->items[index]);
}

// CEP:WHAT: navigates to the index-th statement of a function body; null when absent.
// CEP:WHY: cases reach statements by body index without repeating null and bounds checks.
// CEP:STATUS: complete
// CEP:FAILURE: a null result surfaces as a failed assert in the calling case.
// CEP:ASSUMES: body statements are indexed in source order.
// CEP:COST: constant per call.
// CEP:EVIDENCE: used by the structural cases run through kCheckCases in main().
auto stmt_at(const ast::FnDecl* fn, std::uint32_t index) -> const ast::Node* {
    if (fn == nullptr || fn->body == nullptr || index >= fn->body->statement_count) {
        return nullptr;
    }
    return fn->body->statements[index];
}

// CEP:WHAT: returns the initializer of a let-form statement; null when absent.
// CEP:WHY: expression cases start from a let initializer and need one unwrap.
// CEP:STATUS: complete
// CEP:FAILURE: a null result surfaces as a failed assert in the calling case.
// CEP:ASSUMES: the statement is a VarDecl node carrying an initializer pointer.
// CEP:COST: constant per call.
// CEP:EVIDENCE: used by the literal and precedence cases run through kCheckCases in main().
auto init_of(const ast::Node* statement) -> const ast::Expr* {
    if (statement == nullptr) {
        return nullptr;
    }
    return static_cast<const ast::VarDecl*>(statement)->initializer;
}

// CEP:WHAT: unwraps an expression-statement node to its inner expression.
// CEP:WHY: statement assertions need the wrapped expression without a kind switch.
// CEP:STATUS: complete
// CEP:FAILURE: a wrong unwrap surfaces as a failed kind assert in the caller.
// CEP:ASSUMES: only expr_stmt nodes wrap their payload in lhs.
// CEP:COST: constant per call.
// CEP:EVIDENCE: used by the statement-form cases run through kCheckCases in main().
auto inner_expr(const ast::Node* statement) -> const ast::Expr* {
    const ast::Expr* expr = static_cast<const ast::Expr*>(statement);
    if (expr->kind == NodeKind::expr_stmt) {
        return expr->lhs;
    }
    return expr;
}

} // namespace tether::parser_test

namespace {

using namespace tether::parser_test;

constexpr tether::test::CheckCase kCheckCases[] = {
    {"par001_missing_type_annotation", check_par001_missing_type_annotation},
    {"par002_missing_return_type", check_par002_missing_return_type},
    {"par003_missing_effects", check_par003_missing_effects},
    {"par004_missing_return_accepted", check_par004_missing_return_accepted},
    {"par005_precedence_shapes", check_par005_precedence_shapes},
    {"par005_associativity_shapes", check_par005_associativity_shapes},
    {"par006_missing_semicolon", check_par006_missing_semicolon},
    {"par007_missing_block_brace", check_par007_missing_block_brace},
    {"par008_incomplete_match", check_par008_incomplete_match},
    {"par009_invalid_generic_argument", check_par009_invalid_generic_argument},
    {"par010_invalid_attribute_forms", check_par010_invalid_attribute_forms},
    {"pattern_forms_all", check_pattern_forms_all},
    {"pattern_ref_and_open_range_rejected", check_pattern_ref_and_open_range_rejected},
    {"recovery_collects_distinct_errors", check_recovery_collects_distinct_errors},
    {"depth_exceeded_reports_and_finishes", check_depth_exceeded_reports_and_finishes},
    {"effects_clause_masks", check_effects_clause_masks},
    {"attribute_forms_accepted", check_attribute_forms_accepted},
    {"let_statement_forms", check_let_statement_forms},
    {"if_while_for_forms", check_if_while_for_forms},
    {"reserved_words_and_constructs", check_reserved_words_and_constructs},
    {"assignment_labels_break_continue", check_assignment_labels_break_continue},
    {"defer_and_return_forms", check_defer_and_return_forms},
    {"unsafe_block_forms", check_unsafe_block_forms},
    {"const_static_and_context_forms", check_const_static_and_context_forms},
    {"literal_kinds_and_suffixes", check_literal_kinds_and_suffixes},
    {"literal_fidelity_and_positions", check_literal_fidelity_and_positions},
    {"visibility_mod_use_alias_forms", check_visibility_mod_use_alias_forms},
    {"struct_enum_union_forms", check_struct_enum_union_forms},
    {"trait_impl_forms", check_trait_impl_forms},
};

}

// CEP:WHAT: runs every parser case in table order and prints a pass line plus summary.
// CEP:WHY: stable per-case output shows exactly which conformance rows hold.
// CEP:STATUS: complete
// CEP:FAILURE: a failing assert aborts the binary, so the failing case never prints pass.
// CEP:ASSUMES: cases are independent and order-safe within kCheckCases.
// CEP:COST: linear in the case table; each case is a small-fixture parse.
// CEP:EVIDENCE: the printed pass lines and the zero exit are the run evidence.
auto main() -> int {
    for (const tether::test::CheckCase& entry : kCheckCases) {
        entry.run();
        std::printf("pass %s\n", entry.name);
    }
    std::printf("passed %zu parser cases\n", sizeof(kCheckCases) / sizeof(kCheckCases[0]));
    return 0;
}

// CEP:ID: TEST-118
