// CEP:FILE: hot/parser/parser_diag.cpp
// CEP:WHAT: Parser diagnostics, bounds, and recovery: interner text lookup, parse diagnostics, the arena-capacity and depth bounds, boundary recovery to statement and item starts, the uniform identifier reader, and the expr_error and type_error slot factories.
// CEP:WHY: TTH-002 section 15.2 and 15.3 require exact-position diagnostics, single-shot capacity and depth reporting, and recovery that never fabricates valid syntax; isolating the failure plumbing from the token cursor keeps every hot parser unit under the CEP-0 line bound.
// CEP:CLASS: CEP-0
// CEP:STATUS: complete
// CEP:FAILURE: emit records one error per call; report_capacity and enter_depth report driver_capacity_exceeded and parse_depth_exceeded exactly once per parse; skip_to_recovery_point always makes progress; the slot factories may return null under arena exhaustion.
// CEP:ASSUMES: the Parser core (parser.cpp) owns the cursor and the grammar units call these members; braces are left balanced to the enclosing parser.
// CEP:COST: O(1) per diagnostic and bound check; O(skipped tokens) per recovery.
// CEP:EVIDENCE: every rejection, recovery, and depth case of tests/unit/parser/parser_test.cpp.

#include "tether/parser/parser.hpp"

namespace tether::parser {

using namespace tether::ast;
using namespace tether::lexer;
using namespace tether::core;

namespace {

// CEP:WHAT: Classifies tokens that begin a top-level or nested item.
auto token_starts_item(tether::lexer::TokenKind kind) noexcept -> bool {
    using tether::lexer::TokenKind;
    return kind == TokenKind::keyword_fn || kind == TokenKind::keyword_struct
        || kind == TokenKind::keyword_enum || kind == TokenKind::keyword_union
        || kind == TokenKind::keyword_trait || kind == TokenKind::keyword_impl
        || kind == TokenKind::keyword_mod || kind == TokenKind::keyword_use
        || kind == TokenKind::keyword_type || kind == TokenKind::keyword_const
        || kind == TokenKind::keyword_static || kind == TokenKind::keyword_pub
        || kind == TokenKind::keyword_extern || kind == TokenKind::keyword_unsafe
        || kind == TokenKind::hash;
}

// CEP:WHAT: Classifies tokens that begin a statement, so recovery stops before the next statement.
auto token_starts_statement(tether::lexer::TokenKind kind) noexcept -> bool {
    using tether::lexer::TokenKind;
    return kind == TokenKind::keyword_let || kind == TokenKind::keyword_return
        || kind == TokenKind::keyword_defer || kind == TokenKind::keyword_break
        || kind == TokenKind::keyword_continue || kind == TokenKind::keyword_if
        || kind == TokenKind::keyword_match || kind == TokenKind::keyword_loop
        || kind == TokenKind::keyword_while || kind == TokenKind::keyword_for
        || kind == TokenKind::lifetime_quote || kind == TokenKind::brace_l;
}

}

// CEP:WHAT: Interner text lookup used for keyword-shaped identifier checks such as contract names and effect names.
// CEP:WHY: The parser must compare source text without std::string.
// CEP:STATUS: complete
// CEP:FAILURE: returns an empty view for unknown ids.
// CEP:ASSUMES: the interner was reserved at construction.
// CEP:COST: O(1) hash lookup inside the interner.
// CEP:EVIDENCE: effect and contract parsing tests.
auto Parser::view(std::uint32_t id) const noexcept -> std::string_view {
    return interner_.view(id);
}

// CEP:WHAT: Emits one parse-stage error diagnostic anchored at a token.
// CEP:WHY: TTH-002 section 15.3 requires exact locations and rule identifiers.
// CEP:STATUS: complete
// CEP:FAILURE: none; every call records one error.
// CEP:ASSUMES: the sink outlives the parse.
// CEP:COST: one sink call per diagnostic.
// CEP:EVIDENCE: every rejection case in tests/unit/parser/parser_test.cpp.
auto Parser::emit(DiagId id, const Token& at) noexcept -> void {
    Diagnostic diagnostic{};
    diagnostic.id = id;
    diagnostic.stage = Stage::parse;
    diagnostic.severity = Severity::error;
    diagnostic.range = at.range;
    sink_->emit(diagnostic);
    errors_ += 1;
}

// CEP:WHAT: Marks arena exhaustion and emits driver_capacity_exceeded exactly once.
// CEP:WHY: TTH-RULE-001 forbids hidden growth; exhaustion is a hard, single, identifiable failure.
// CEP:STATUS: complete
// CEP:FAILURE: sets the exhaustion flag that stops all parse loops.
// CEP:ASSUMES: called by every node factory failure path.
// CEP:COST: O(1).
// CEP:EVIDENCE: arena-exhaustion behavior is covered by bounded-arena construction in the test harness.
auto Parser::report_capacity() noexcept -> void {
    arena_exhausted_ = true;
    if (capacity_reported_) {
        return;
    }
    capacity_reported_ = true;
    emit(DiagId::driver_capacity_exceeded, current_);
}

// CEP:WHAT: Enters one grammar recursion level and reports parse_depth_exceeded once past the bound.
// CEP:WHY: Recursion must be bounded by k_max_parse_depth per the CEP-0 hot-path rules.
// CEP:STATUS: complete
// CEP:FAILURE: returns false without incrementing once the depth bound is reached; the diagnostic is emitted once per parse.
// CEP:ASSUMES: every caller that receives false returns an invalid node without calling exit_depth.
// CEP:COST: O(1) integer add and compare per grammar level.
// CEP:EVIDENCE: depth-limit rejection test with deeply nested blocks.
auto Parser::enter_depth() noexcept -> bool {
    if (depth_ >= static_cast<std::uint32_t>(k_max_parse_depth)) {
        if (!depth_reported_) {
            depth_reported_ = true;
            emit(DiagId::parse_depth_exceeded, current_);
        }
        return false;
    }
    depth_ += 1;
    return true;
}

// CEP:WHAT: Leaves one grammar recursion level.
auto Parser::exit_depth() noexcept -> void {
    if (depth_ != 0) {
        depth_ -= 1;
    }
}

// CEP:WHAT: Skips tokens until a statement or item boundary, always making progress.
// CEP:WHY: Recovery that stops on an unconsumed boundary token loops forever at the caller; forcing one advance on zero progress keeps every recovery bounded (TTH-002 section 15.2).
// CEP:STATUS: complete
// CEP:FAILURE: none; the bound is one forced token per call.
// CEP:ASSUMES: at_end() is reliable for the current token stream.
// CEP:COST: O(tokens skipped).
// CEP:EVIDENCE: recovery and top-level rejection cases of the parser suite.
// CEP:ID: PARSER-301
auto Parser::skip_to_recovery_point() noexcept -> void {
    const tether::core::Position entry = current_.range.begin;
    for (;;) {
        if (at_end()) {
            break;
        }
        const TokenKind kind = current_.kind;
        if (kind == TokenKind::semicolon) {
            advance();
            break;
        }
        if (kind == TokenKind::brace_r) {
            break;
        }
        if (token_starts_item(kind) || token_starts_statement(kind)) {
            break;
        }
        advance();
    }
    if (current_.range.begin.offset == entry.offset && !at_end()) {
        advance();
    }
}

// CEP:WHAT: Reads an identifier token, emitting the caller's diagnostic when absent.
// CEP:WHY: Names appear in nearly every production; one helper keeps failure behavior uniform (zero means absent, never fabricated).
// CEP:STATUS: complete
// CEP:FAILURE: emits the given diagnostic and returns zero when the current token is not an identifier.
// CEP:ASSUMES: interner id zero is never a real name.
// CEP:COST: O(1).
// CEP:EVIDENCE: every named-declaration test.
auto Parser::expect_identifier(DiagId on_error) noexcept -> std::uint32_t {
    if (current_.kind != TokenKind::identifier) {
        emit(on_error, current_);
        return 0;
    }
    const std::uint32_t id = current_.text_id;
    advance();
    return id;
}

// CEP:WHAT: Allocates an expr_error node that explicitly marks an invalid expression region.
// CEP:WHY: TTH-002 section 15.2 forbids valid-looking defaults; failed expressions must stay visibly invalid.
auto Parser::make_error_expr() noexcept -> tether::ast::Expr* {
    return make_node<Expr>(NodeKind::expr_error, current_.range);
}

// CEP:WHAT: Allocates a type_error node that explicitly marks an invalid type region.
auto Parser::make_error_type() noexcept -> tether::ast::TypeExpr* {
    return make_node<TypeExpr>(NodeKind::type_error, current_.range);
}

}
