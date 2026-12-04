// CEP:FILE: hot/parser/parser_control.cpp
// CEP:WHAT: Branching expressions of the parser: if/else chains with parenthesized conditions, match expressions with guarded arms, one-arm parsing, and malformed-arm recovery. Loops, exits, defer, unsafe, const blocks, and the self/copy/drop forms live in parser_flow.cpp.
// CEP:WHY: TTH-002 sections 13.4 and 13.10 fix the branching forms and PAR-006/PAR-008 fix their rejection and recovery behavior; isolating them from the former parser_expr.cpp unit keeps every hot translation unit under the CEP-0 line bound.
// CEP:CLASS: CEP-0
// CEP:STATUS: complete
// CEP:FAILURE: every malformed form emits its rule-specific parse_* diagnostic and yields an explicitly invalid or partially filled node; match recovery always consumes at least one token so the arm loop cannot stall.
// CEP:ASSUMES: the block, pattern, and expression parsers are Parser members defined in sibling translation units; match scrutinees parse without struct literals so `{` always starts the arms.
// CEP:COST: O(control tokens) with recursion bounded by k_max_parse_depth; one arena node per form and one cell per arm.
// CEP:EVIDENCE: if/else and match cases of tests/unit/parser/parser_test.cpp (PAR-006, PAR-008).

#include <cstdint>

#include "tether/parser/parser.hpp"

namespace tether::parser {

using namespace tether::ast;
using namespace tether::lexer;
using namespace tether::core;

// CEP:ID: PARSER-223
// CEP:WHAT: Parses `if (condition) block [else block | else if ...]` with parenthesized conditions per the EBNF.
// CEP:WHY: parenthesized conditions remove the struct-literal ambiguity by construction and the else-if chain is one recursive form.
// CEP:STATUS: complete
// CEP:FAILURE: a missing paren or brace emits parse_expected_token or parse_missing_block_brace; the else-if chain is depth-bounded.
// CEP:ASSUMES: parenthesized conditions remove the struct-literal ambiguity by construction.
// CEP:COST: O(condition + blocks).
// CEP:EVIDENCE: if/else cases in the parser tests.
auto Parser::parse_if_expr() noexcept -> Expr* {
    if (!enter_depth()) {
        return make_error_expr();
    }
    const Token at = current_;
    advance();
    Expr* expr = make_node<Expr>(NodeKind::expr_if, at.range);
    if (expr == nullptr) {
        exit_depth();
        return nullptr;
    }
    expect(TokenKind::paren_l, DiagId::parse_expected_token);
    expr->lhs = parse_expression(k_prec_lowest, false);
    expect(TokenKind::paren_r, DiagId::parse_expected_token);
    expr->body = parse_block();
    if (accept(TokenKind::keyword_else)) {
        if (current_.kind == TokenKind::keyword_if) {
            expr->rhs = parse_if_expr();
        } else {
            const Token else_at = current_;
            Block* body = parse_block();
            Expr* else_expr = make_node<Expr>(NodeKind::expr_block, else_at.range);
            if (else_expr != nullptr) {
                else_expr->body = body;
            }
            expr->rhs = else_expr;
        }
    }
    exit_depth();
    return expr;
}

// CEP:ID: PARSER-224
// CEP:WHAT: Parses a match expression: scrutinee, `{`, arms with optional `if` guards and block bodies, subject to the soft arm cap.
// CEP:WHY: PAR-006 requires the incomplete-match diagnostic and recovery to the next arm.
// CEP:STATUS: complete
// CEP:FAILURE: a missing brace or arrow emits parse_incomplete_match; beyond k_match_arm_soft_cap emits parse_nested_limit; malformed arms recover via recover_match_arm.
// CEP:ASSUMES: the scrutinee is parsed without struct literals so `{` always starts the arms.
// CEP:COST: O(arms x arm size).
// CEP:EVIDENCE: PAR-006 and match-arm cases in the parser tests.
auto Parser::parse_match_expr() noexcept -> Expr* {
    if (!enter_depth()) {
        return make_error_expr();
    }
    const Token at = current_;
    advance();
    Expr* expr = make_node<Expr>(NodeKind::expr_match, at.range);
    if (expr == nullptr) {
        exit_depth();
        return nullptr;
    }
    expr->lhs = parse_expression(k_prec_lowest, false);
    if (!expect(TokenKind::brace_l, DiagId::parse_incomplete_match)) {
        exit_depth();
        return expr;
    }
    NodeListBuilder arms;
    while (!at_end() && current_.kind != TokenKind::brace_r && !arena_exhausted_) {
        if (arms.count() >= k_match_arm_soft_cap) {
            emit(DiagId::parse_nested_limit, current_);
            break;
        }
        MatchArm* arm = parse_match_arm();
        if (arm == nullptr) {
            recover_match_arm();
            continue;
        }
        if (!arms.push(*arena_, arm)) {
            report_capacity();
            break;
        }
    }
    expect(TokenKind::brace_r, DiagId::parse_incomplete_match);
    exit_depth();
    expr->arms = arms.finish<MatchArm>(*arena_);
    expr->arm_count = arms.count();
    if (expr->arms == nullptr && arms.count() > 0U) {
        report_capacity();
    }
    return expr;
}

// CEP:ID: PARSER-244-parse-match-arm
// CEP:WHAT: Parses one match arm: pattern, optional `if` guard, `=>`, and block body.
// CEP:WHY: arms pair one pattern with an optional guard and a block body, and the shared shape lets the match loop recover per arm.
// CEP:STATUS: complete
// CEP:FAILURE: a missing pattern or arrow emits parse_incomplete_match and returns null so the caller recovers.
// CEP:ASSUMES: the block body is wrapped in an expr_block node to fit MatchArm::body.
// CEP:COST: O(arm tokens).
// CEP:EVIDENCE: match-arm and guard cases in the parser tests.
auto Parser::parse_match_arm() noexcept -> MatchArm* {
    Pattern* pattern = parse_pattern();
    if (pattern == nullptr) {
        return nullptr;
    }
    MatchArm* arm = make_node<MatchArm>(NodeKind::module, pattern->range);
    if (arm == nullptr) {
        return nullptr;
    }
    arm->pattern = pattern;
    if (accept(TokenKind::keyword_if)) {
        arm->guard = parse_expression(k_prec_lowest, false);
    }
    if (!expect(TokenKind::fat_arrow, DiagId::parse_incomplete_match)) {
        return nullptr;
    }
    const Token body_at = current_;
    Block* body = parse_block();
    Expr* body_expr = make_node<Expr>(NodeKind::expr_block, body_at.range);
    if (body_expr != nullptr) {
        body_expr->body = body;
    }
    arm->body = body_expr;
    return arm;
}

// CEP:WHAT: Skips tokens to the next plausible match-arm boundary after a malformed arm.
// CEP:WHY: a malformed arm must be skipped to the next plausible arm start, and the skip always consumes so the caller cannot loop forever.
// CEP:STATUS: complete
// CEP:FAILURE: stops at end of file or the closing brace; always consumes at least one token so the caller cannot loop.
// CEP:ASSUMES: pattern-start tokens mark arm starts; nested braces are left balanced to the enclosing parser.
// CEP:COST: O(skipped tokens).
// CEP:EVIDENCE: PAR-006 recovery case.
auto Parser::recover_match_arm() noexcept -> void {
    while (!at_end() && current_.kind != TokenKind::brace_r) {
        const TokenKind kind = current_.kind;
        advance();
        if (kind == TokenKind::identifier || kind == TokenKind::keyword_underscore
            || kind == TokenKind::integer_literal || kind == TokenKind::paren_l
            || kind == TokenKind::amp || kind == TokenKind::minus) {
            return;
        }
    }
}
}
