// CEP:FILE: hot/parser/parser_flow.cpp
// CEP:WHAT: Repetition, scope-exit, and keyword forms of the parser: labeled and plain loops with label parsing, break/continue/return with labels and optional values, defer with bracketed captures, unsafe blocks with authorities, const blocks, the self expression, and the copy/drop intrinsics.
// CEP:WHY: TTH-002 sections 13.4, 13.10, and 13.11 with the TTH-017 amendments fix these forms and their label protocol; isolating them from the branching forms keeps every hot translation unit under the CEP-0 line bound.
// CEP:CLASS: CEP-0
// CEP:STATUS: complete
// CEP:FAILURE: every malformed form emits its rule-specific parse_* diagnostic and yields an explicitly invalid or partially filled node; reserved authority words are reported, never guessed.
// CEP:ASSUMES: the block, expression, and capture-list parsers are Parser members defined in sibling translation units; loop labels and break labels reuse the canonical lifetime ids resolved through canonical_lifetime_id (parser_decls.cpp).
// CEP:COST: O(control tokens) with recursion bounded by k_max_parse_depth; one arena node per form.
// CEP:EVIDENCE: labeled-loop, labeled-break, labeled-continue, bare-return, defer-capture, unsafe-authority, const-block, self, and copy/drop cases of tests/unit/parser/parser_test.cpp.

#include <cstdint>
#include <string_view>

#include "tether/parser/parser.hpp"
#include "tether/sema/names.hpp"

namespace tether::parser {

// Defined in hot/parser/parser_decls.cpp; maps 'a..'f onto the canonical
// names.hpp lifetime ids so sema recognizes lifetimes by id.
auto canonical_lifetime_id(const std::string_view name, std::uint32_t text_id) noexcept -> std::uint32_t;

using namespace tether::ast;
using namespace tether::lexer;
using namespace tether::core;
namespace builtin = tether::sema::builtin;

namespace {
// CEP:WHAT: Classifies tokens that can begin an expression, used for optional-value forms (return/break).
auto token_starts_expression(TokenKind kind) noexcept -> bool {
    return kind == TokenKind::identifier || kind == TokenKind::integer_literal
        || kind == TokenKind::float_literal || kind == TokenKind::char_literal
        || kind == TokenKind::string_literal || kind == TokenKind::bool_literal_true
        || kind == TokenKind::bool_literal_false || kind == TokenKind::null_literal
        || kind == TokenKind::paren_l || kind == TokenKind::bracket_l
        || kind == TokenKind::minus || kind == TokenKind::bang || kind == TokenKind::tilde
        || kind == TokenKind::star || kind == TokenKind::amp || kind == TokenKind::pipe
        || kind == TokenKind::or_or || kind == TokenKind::keyword_self
        || kind == TokenKind::keyword_move || kind == TokenKind::keyword_copy
        || kind == TokenKind::keyword_drop || kind == TokenKind::keyword_if
        || kind == TokenKind::keyword_match || kind == TokenKind::keyword_loop
        || kind == TokenKind::keyword_while || kind == TokenKind::keyword_unsafe
        || kind == TokenKind::keyword_const || kind == TokenKind::keyword_break
        || kind == TokenKind::keyword_continue || kind == TokenKind::keyword_return;
}
}

// CEP:WHAT: Parses `loop` (optionally pre-labeled) into an expr_loop with its block body.
// CEP:WHY: loop is the one repetition form without a condition, so the node carries only its label and body.
// CEP:STATUS: complete
// CEP:FAILURE: a missing body brace emits parse_missing_block_brace through parse_block.
// CEP:ASSUMES: loop contracts have no AST slot in 0.1 and are not accepted (documented gap).
// CEP:COST: O(body).
// CEP:EVIDENCE: labeled-loop case in the parser tests.
auto Parser::parse_loop_expr(bool has_label, std::uint32_t label_id) noexcept -> Expr* {
    const Token at = current_;
    advance();
    Expr* expr = make_node<Expr>(NodeKind::expr_loop, at.range);
    if (expr == nullptr) {
        return nullptr;
    }
    expr->has_label = has_label;
    expr->label_id = label_id;
    expr->body = parse_block();
    return expr;
}

// CEP:WHAT: Parses an `'outer:` loop label and canonicalizes the name.
// CEP:WHY: loop labels reuse the canonical lifetime ids so break and continue resolve them by integer comparison.
// CEP:STATUS: complete
// CEP:FAILURE: a missing colon emits parse_expected_token and returns the name id anyway.
// CEP:ASSUMES: the caller checked lifetime_quote + colon with its one-token lookahead.
// CEP:COST: O(1).
// CEP:EVIDENCE: labeled-loop case.
auto Parser::parse_loop_label() noexcept -> std::uint32_t {
    const std::uint32_t id = canonical_lifetime_id(view(current_.text_id), current_.text_id);
    advance();
    expect(TokenKind::colon, DiagId::parse_expected_token);
    return id;
}

// CEP:ID: PARSER-245-parse-break-expr
// CEP:WHAT: Parses `break [label] [value]` with an optional loop label and break value.
// CEP:WHY: break optionally carries a loop label and a value, and both must be recognized before the expression parser runs.
// CEP:STATUS: complete
// CEP:FAILURE: the caller consumes the terminating semicolon; no value means the loop breaks with unit.
// CEP:ASSUMES: a label is a lifetime quote directly after the keyword.
// CEP:COST: O(break tokens).
// CEP:EVIDENCE: labeled-break case in the parser tests.
auto Parser::parse_break_expr() noexcept -> Expr* {
    const Token at = current_;
    advance();
    Expr* expr = make_node<Expr>(NodeKind::expr_break, at.range);
    if (expr == nullptr) {
        return nullptr;
    }
    if (current_.kind == TokenKind::lifetime_quote) {
        expr->label_id = canonical_lifetime_id(view(current_.text_id), current_.text_id);
        expr->has_label = true;
        advance();
    }
    if (token_starts_expression(current_.kind)) {
        expr->rhs = parse_expression(k_prec_lowest, true);
    }
    return expr;
}

// CEP:WHAT: Parses `continue [label]`.
// CEP:WHY: continue optionally carries a loop label and nothing else, so the form is one lookahead decision.
// CEP:STATUS: complete
// CEP:FAILURE: the caller consumes the terminating semicolon.
// CEP:ASSUMES: the caller consumes the terminating semicolon and the label spelling is a lifetime quote.
// CEP:COST: O(1).
// CEP:EVIDENCE: labeled-continue case in the parser tests.
auto Parser::parse_continue_expr() noexcept -> Expr* {
    const Token at = current_;
    advance();
    Expr* expr = make_node<Expr>(NodeKind::expr_continue, at.range);
    if (expr != nullptr && current_.kind == TokenKind::lifetime_quote) {
        expr->label_id = canonical_lifetime_id(view(current_.text_id), current_.text_id);
        expr->has_label = true;
        advance();
    }
    return expr;
}

// CEP:WHAT: Parses `return [expr]`; a bare return carries no operand and means unit.
// CEP:WHY: a bare return means unit, so the operand is parsed only when the next token starts an expression.
// CEP:STATUS: complete
// CEP:FAILURE: the caller consumes the terminating semicolon.
// CEP:ASSUMES: an expression follows only when the next token starts one.
// CEP:COST: O(returned expression).
// CEP:EVIDENCE: bare-return case in the parser tests.
auto Parser::parse_return_expr() noexcept -> Expr* {
    const Token at = current_;
    advance();
    Expr* expr = make_node<Expr>(NodeKind::expr_return, at.range);
    if (expr != nullptr && token_starts_expression(current_.kind)) {
        expr->rhs = parse_expression(k_prec_lowest, true);
    }
    return expr;
}

// CEP:ID: PARSER-246-parse-defer-stmt
// CEP:WHAT: Parses `defer [captures] expression ;` into a DeferStmt with its capture arrays.
// CEP:WHY: defer is a statement with an optional bracketed capture list, so the capture arrays ride the dedicated DeferStmt node.
// CEP:STATUS: complete
// CEP:FAILURE: a missing semicolon emits parse_missing_semicolon; capture-list failures surface through the list parser.
// CEP:ASSUMES: the bracket capture form is unambiguous directly after the defer keyword.
// CEP:COST: O(captures + action).
// CEP:EVIDENCE: defer-capture case in the parser tests.
auto Parser::parse_defer_stmt() noexcept -> Node* {
    const Token at = current_;
    advance();
    DeferStmt* stmt = make_node<DeferStmt>(NodeKind::defer_stmt, at.range);
    if (stmt == nullptr) {
        return nullptr;
    }
    if (current_.kind == TokenKind::bracket_l) {
        const CaptureList captures = parse_capture_list();
        stmt->capture_modes = captures.modes;
        stmt->capture_names = captures.names;
        stmt->capture_count = captures.count;
    }
    stmt->action = parse_expression(k_prec_lowest, true);
    expect(TokenKind::semicolon, DiagId::parse_missing_semicolon);
    return stmt;
}

// CEP:ID: PARSER-225
// CEP:WHAT: Parses an unsafe block with optional authority: unsafe, unsafe(memory), unsafe(hardware), unsafe(privileged); the authority index rides Expr::literal_kind.
// CEP:WHY: TTH-010 names the three authorities; names.hpp fixes the index encoding for sema.
// CEP:STATUS: complete
// CEP:FAILURE: an unknown authority emits parse_expected_token and the block keeps the bare authority; a missing body brace emits parse_missing_block_brace.
// CEP:ASSUMES: the authority word is an identifier compared by text.
// CEP:COST: O(block).
// CEP:EVIDENCE: unsafe-authority cases in the parser tests.
auto Parser::parse_unsafe_expr() noexcept -> Expr* {
    const Token at = current_;
    advance();
    Expr* expr = make_node<Expr>(NodeKind::expr_unsafe, at.range);
    std::uint32_t authority = builtin::kUnsafeAuthorityBare;
    if (current_.kind == TokenKind::paren_l) {
        advance();
        if (current_.kind == TokenKind::identifier) {
            const std::string_view word = view(current_.text_id);
            authority = word == "memory" ? builtin::kUnsafeAuthorityMemory
                : word == "hardware" ? builtin::kUnsafeAuthorityHardware
                : word == "privileged" ? builtin::kUnsafeAuthorityPrivileged
                : builtin::kUnsafeAuthorityBare;
            if (authority == builtin::kUnsafeAuthorityBare) {
                emit(DiagId::parse_expected_token, current_);
            }
        } else {
            emit(DiagId::parse_expected_token, current_);
        }
        expect(TokenKind::paren_r, DiagId::parse_expected_token);
    }
    if (expr != nullptr) {
        expr->literal_kind = authority;
        expr->body = parse_block();
    } else {
        static_cast<void>(parse_block());
    }
    return expr;
}

// CEP:WHAT: Parses a `const { ... }` compile-time block.
// CEP:WHY: const blocks are compile-time scoped expressions distinguished from const declarations by the following brace.
// CEP:STATUS: complete
// CEP:FAILURE: a missing body brace emits parse_missing_block_brace through parse_block.
// CEP:ASSUMES: the caller checked const + brace with its one-token lookahead.
// CEP:COST: O(block).
// CEP:EVIDENCE: const-block case in the parser tests.
auto Parser::parse_const_block_expr() noexcept -> Expr* {
    const Token at = current_;
    advance();
    Expr* expr = make_node<Expr>(NodeKind::expr_const_block, at.range);
    if (expr != nullptr) {
        expr->body = parse_block();
    } else {
        static_cast<void>(parse_block());
    }
    return expr;
}

// CEP:WHAT: Parses the `self` value expression with its canonical names.hpp id.
// CEP:WHY: the self value is one canonical names.hpp id, so the form is a single interned lookup.
// CEP:STATUS: complete
// CEP:FAILURE: none; the token is guaranteed by the caller.
// CEP:ASSUMES: the current token is the self keyword, guaranteed by the caller's dispatch.
// CEP:COST: O(1).
// CEP:EVIDENCE: self-expression case in the parser tests.
auto Parser::parse_self_expr() noexcept -> Expr* {
    const Token at = current_;
    advance();
    Expr* expr = make_node<Expr>(NodeKind::expr_ident, at.range);
    if (expr != nullptr) {
        expr->name_id = builtin::kValueSelf;
    }
    return expr;
}

// CEP:ID: PARSER-251-parse-copy-drop-expr
// CEP:WHAT: Parses the `copy(expr)` and `drop(expr)` intrinsic forms.
// CEP:WHY: copy and drop are intrinsic call forms that share one shape and differ only in node kind.
// CEP:STATUS: complete
// CEP:FAILURE: a missing paren or operand emits parse_expected_token.
// CEP:ASSUMES: the operand binds at the lowest precedence inside the parens.
// CEP:COST: O(operand).
// CEP:EVIDENCE: drop-expression case in the parser tests.
auto Parser::parse_copy_drop_expr(bool is_copy) noexcept -> Expr* {
    const Token at = current_;
    advance();
    Expr* expr = make_node<Expr>(NodeKind::expr_copy, at.range);
    if (expr != nullptr && !is_copy) {
        expr->kind = NodeKind::expr_drop;
    }
    expect(TokenKind::paren_l, DiagId::parse_expected_token);
    if (expr != nullptr) {
        expr->lhs = parse_expression(k_prec_lowest, true);
    } else {
        static_cast<void>(parse_expression(k_prec_lowest, true));
    }
    expect(TokenKind::paren_r, DiagId::parse_expected_token);
    return expr;
}
}
