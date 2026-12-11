// CEP:FILE: hot/parser/parser_stmt.cpp
// CEP:WHAT: Statement layer of the parser: brace blocks with tail expressions and self-termination rules, the statement switch over declarations, control flow, assert/assume, scope blocks, and expression statements, plus the unit, tuple, and array aggregate expression forms.
// CEP:WHY: TTH-002 section 13.10 fixes the statement grammar and its semicolon rules; isolating the statement layer from the former parser_expr.cpp unit keeps every hot translation unit under the CEP-0 line bound.
// CEP:CLASS: CEP-0
// CEP:STATUS: complete
// CEP:FAILURE: a missing brace or semicolon emits parse_missing_block_brace or parse_missing_semicolon; a statement that makes no progress emits parse_expected_token and advances one token; malformed aggregates recover at their delimiters and never fabricate elements.
// CEP:ASSUMES: struct literals are allowed in statement position per the documented deterministic rule; the declaration and control-flow parsers are Parser members defined in sibling translation units.
// CEP:COST: O(statements) with one arena node per statement and one cell per list member.
// CEP:EVIDENCE: block, tail-expression, statement, tuple, unit, and array cases of tests/unit/parser/parser_test.cpp.

#include <cstdint>
#include <string_view>

#include "tether/parser/parser.hpp"
#include "tether/sema/names.hpp"

namespace tether::parser {

using namespace tether::ast;
using namespace tether::lexer;
using namespace tether::core;
namespace builtin = tether::sema::builtin;

namespace {
// Contextual statement keywords that are not lexer keywords (TTH-002 13.10).
constexpr std::uint32_t k_context_assert = 0x1U;
constexpr std::uint32_t k_context_assume = 0x2U;
// The scope spelling is reserved with its set kept complete; only assert and
// assume are contextual statements in 0.1.
[[maybe_unused]] constexpr std::uint32_t k_context_scope = 0x3U;
// Self-terminating expression kinds need no trailing semicolon in blocks.
auto is_self_terminating(NodeKind kind) noexcept -> bool {
    return kind == NodeKind::expr_if || kind == NodeKind::expr_match
        || kind == NodeKind::expr_while || kind == NodeKind::expr_for
        || kind == NodeKind::expr_loop || kind == NodeKind::expr_unsafe
        || kind == NodeKind::expr_block || kind == NodeKind::expr_const_block;
}
}

// CEP:ID: PARSER-220
// CEP:WHAT: Parses a `{ ... }` block: statements plus an optional tail expression; self-terminating control-flow expressions need no semicolon.
// CEP:WHY: TTH-002 13.10 fixes the statement grammar; the tail expression is the block's value.
// CEP:STATUS: complete
// CEP:FAILURE: a missing brace emits parse_missing_block_brace; a non-terminated non-control expression emits parse_missing_semicolon and is kept as an expr_stmt; a no-progress parse emits parse_expected_token and advances one token to guarantee termination.
// CEP:ASSUMES: the depth bound bounds block nesting; struct literals are allowed anywhere in blocks (Rust-style statement rule, see parse_statement).
// CEP:COST: O(statements).
// CEP:EVIDENCE: block, PAR-005, and tail-expression cases in tests/unit/parser/parser_test.cpp.
// CEP:ID: PARSER-221
auto Parser::parse_block() noexcept -> Block* {
    if (!enter_depth()) {
        return nullptr;
    }
    const Token open = current_;
    if (!expect(TokenKind::brace_l, DiagId::parse_missing_block_brace)) {
        exit_depth();
        return nullptr;
    }
    Block* block = make_node<Block>(NodeKind::block, open.range);
    if (block == nullptr) {
        exit_depth();
        return nullptr;
    }
    NodeListBuilder statements;
    Expr* tail = nullptr;
    while (!at_end() && current_.kind != TokenKind::brace_r && !arena_exhausted_) {
        const std::uint32_t before_offset = current_.range.begin.offset;
        Node* stmt = parse_statement();
        if (stmt == nullptr) {
            if (!at_end() && current_.kind != TokenKind::brace_r) {
                emit(DiagId::parse_expected_token, current_);
                skip_to_recovery_point();
            }
            continue;
        }
        Expr* expr = is_expression(stmt->kind) && stmt->kind != NodeKind::expr_stmt
            ? static_cast<Expr*>(stmt) : nullptr;
        if (expr != nullptr && current_.kind == TokenKind::brace_r) {
            tail = expr;
            break;
        }
        if (expr != nullptr && !is_self_terminating(expr->kind)) {
            emit(DiagId::parse_missing_semicolon, current_);
            Expr* wrapper = make_node<Expr>(NodeKind::expr_stmt, expr->range);
            if (wrapper == nullptr) {
                report_capacity();
                break;
            }
            wrapper->lhs = expr;
            stmt = wrapper;
        }
        if (!statements.push(*arena_, stmt)) {
            report_capacity();
            break;
        }
        if (current_.range.begin.offset == before_offset) {
            emit(DiagId::parse_expected_token, current_);
            advance();
        }
    }
    block->range.end = current_.range.end;
    expect(TokenKind::brace_r, DiagId::parse_missing_block_brace);
    exit_depth();
    block->statements = statements.finish<Node>(*arena_);
    block->statement_count = statements.count();
    if (block->statements == nullptr && statements.count() > 0U) {
        report_capacity();
    }
    block->tail_expr = tail;
    return block;
}

// CEP:ID: PARSER-222
// CEP:WHAT: Parses one statement: let/const/static declarations (with `stack let` via parse_var_decl), assignment and expression statements, return, defer, break/continue with optional labels and values, assert/assume (contextual keywords), scope<'a> blocks, unsafe blocks, and the control-flow expressions.
// CEP:WHY: TTH-002 13.10/13.11 plus the TTH-017 binding decisions: `var` is reserved-rejected, compound assignments rejected, `assert`/`assume` are contextual statement heads, `scope<'a> { }` is a lifetime-scoped block.
// CEP:STATUS: complete
// CEP:FAILURE: every malformed form emits its rule-specific parse_* diagnostic; reserved forms emit parse_reserved_construct and mark the statement expr_error.
// CEP:ASSUMES: struct literals are allowed in statement position (deterministic rule documented on parse_struct_literal); match scrutinees and for iterables disallow them so `{` starts the body.
// CEP:COST: O(statement tokens).
// CEP:EVIDENCE: statement, label, scope, assert, and reserved-rejection cases in tests/unit/parser/parser_test.cpp.
auto Parser::parse_statement() noexcept -> Node* {
    AttributeList attributes = parse_attributes();
    // Labeled loops: 'outer: loop { ... }
    if (current_.kind == TokenKind::lifetime_quote && peek().kind == TokenKind::colon) {
        const std::uint32_t label = parse_loop_label();
        if (current_.kind == TokenKind::keyword_loop) {
            return parse_loop_expr(true, label);
        }
        emit(DiagId::parse_expected_token, current_);
        return make_error_expr();
    }
    switch (current_.kind) {
    case TokenKind::keyword_let:
        return parse_var_decl(attributes, false, false);
    case TokenKind::keyword_const:
        return parse_var_decl(attributes, true, false);
    case TokenKind::keyword_static:
        return parse_var_decl(attributes, false, true);
    case TokenKind::keyword_return: {
        Expr* expr = parse_return_expr();
        expect(TokenKind::semicolon, DiagId::parse_missing_semicolon);
        Expr* wrapper = make_node<Expr>(NodeKind::expr_stmt, expr != nullptr ? expr->range : current_.range);
        if (wrapper == nullptr) {
            return nullptr;
        }
        wrapper->lhs = expr;
        return wrapper;
    }
    case TokenKind::keyword_break: {
        Expr* expr = parse_break_expr();
        expect(TokenKind::semicolon, DiagId::parse_missing_semicolon);
        Expr* wrapper = make_node<Expr>(NodeKind::expr_stmt, expr != nullptr ? expr->range : current_.range);
        if (wrapper == nullptr) {
            return nullptr;
        }
        wrapper->lhs = expr;
        return wrapper;
    }
    case TokenKind::keyword_continue: {
        Expr* expr = parse_continue_expr();
        expect(TokenKind::semicolon, DiagId::parse_missing_semicolon);
        Expr* wrapper = make_node<Expr>(NodeKind::expr_stmt, expr != nullptr ? expr->range : current_.range);
        if (wrapper == nullptr) {
            return nullptr;
        }
        wrapper->lhs = expr;
        return wrapper;
    }
    case TokenKind::keyword_defer:
        return parse_defer_stmt();
    case TokenKind::keyword_if:
        return parse_if_expr();
    case TokenKind::keyword_match:
        return parse_match_expr();
    case TokenKind::keyword_loop:
        return parse_loop_expr(false, 0U);
    case TokenKind::keyword_while: {
        const Token at = current_;
        advance();
        expect(TokenKind::paren_l, DiagId::parse_expected_token);
        Expr* condition = parse_expression(k_prec_lowest, false);
        expect(TokenKind::paren_r, DiagId::parse_expected_token);
        Expr* expr = make_node<Expr>(NodeKind::expr_while, at.range);
        if (expr != nullptr) {
            expr->lhs = condition;
            expr->body = parse_block();
        } else {
            static_cast<void>(parse_block());
        }
        return expr;
    }
    case TokenKind::keyword_for: {
        const Token at = current_;
        advance();
        Expr* expr = make_node<Expr>(NodeKind::expr_for, at.range);
        if (expr == nullptr) {
            return nullptr;
        }
        expr->bind_pattern = parse_pattern();
        if (!expect(TokenKind::keyword_in, DiagId::parse_expected_token)) {
            return expr;
        }
        expr->lhs = parse_expression(k_prec_lowest, false);
        expr->body = parse_block();
        return expr;
    }
    case TokenKind::keyword_unsafe:
        return parse_unsafe_expr();
    case TokenKind::brace_l: {
        const Token at = current_;
        Block* body = parse_block();
        Expr* expr = make_node<Expr>(NodeKind::expr_block, at.range);
        if (expr != nullptr) {
            expr->body = body;
        }
        return expr;
    }
    case TokenKind::keyword_var: {
        emit(DiagId::parse_reserved_construct, current_);
        skip_to_recovery_point();
        return make_error_expr();
    }
    case TokenKind::identifier: {
        const std::string_view head = view(current_.text_id);
        if (head == "assert" || head == "assume") {
            const Token at = current_;
            const std::uint32_t kind_flag = head == "assert" ? k_context_assert : k_context_assume;
            advance();
            Expr* value = parse_expression(k_prec_lowest, false);
            expect(TokenKind::semicolon, DiagId::parse_missing_semicolon);
            Expr* wrapper = make_node<Expr>(NodeKind::expr_stmt, at.range);
            if (wrapper == nullptr) {
                return nullptr;
            }
            wrapper->lhs = value;
            wrapper->flags = kind_flag;
            wrapper->name_id = interner_.intern(head, *arena_);
            return wrapper;
        }
        if (head == "scope" && peek().kind == TokenKind::lt) {
            const Token at = current_;
            advance();
            if (!expect(TokenKind::lt, DiagId::parse_expected_token)) {
                return make_error_expr();
            }
            const std::uint32_t lifetime = parse_lifetime();
            expect_gt();
            Block* body = parse_block();
            Expr* expr = make_node<Expr>(NodeKind::expr_block, at.range);
            if (expr != nullptr) {
                expr->has_label = true;
                expr->label_id = lifetime;
                expr->body = body;
            }
            return expr;
        }
        break;
    }
    default:
        break;
    }
    // Expression statement (assignment handled inside the precedence climb).
    Expr* expr = parse_expression(k_prec_lowest, true);
    if (expr == nullptr) {
        return nullptr;
    }
    if (accept(TokenKind::semicolon)) {
        Expr* wrapper = make_node<Expr>(NodeKind::expr_stmt, expr->range);
        if (wrapper == nullptr) {
            return nullptr;
        }
        wrapper->lhs = expr;
        return wrapper;
    }
    return expr;
}

// CEP:ID: PARSER-248-parse-tuple-or-paren
// CEP:WHAT: Parses `()`, `(expr)`, or `(a, b, ...)` into a unit literal, the inner expression, or a tuple.
// CEP:WHY: one form covers unit, parenthesized, and tuple expressions so the delimiter handling exists exactly once.
// CEP:STATUS: complete
// CEP:FAILURE: a missing closing paren emits parse_expected_token.
// CEP:ASSUMES: unit is encoded as literal base kLiteralBaseUnit.
// CEP:COST: O(elements).
// CEP:EVIDENCE: tuple and unit cases in the parser tests.
auto Parser::parse_tuple_or_paren() noexcept -> Expr* {
    const Token at = current_;
    advance();
    if (accept(TokenKind::paren_r)) {
        Expr* unit = make_node<Expr>(NodeKind::expr_literal, at.range);
        if (unit != nullptr) {
            unit->literal_kind = builtin::kLiteralBaseUnit << builtin::kLiteralKindShift;
        }
        return unit;
    }
    Expr* first = parse_expression(k_prec_lowest, true);
    if (!accept(TokenKind::comma)) {
        expect(TokenKind::paren_r, DiagId::parse_expected_token);
        return first;
    }
    NodeListBuilder members;
    if (first != nullptr) {
        static_cast<void>(members.push(*arena_, first));
    }
    while (!at_end() && current_.kind != TokenKind::paren_r) {
        Expr* member = parse_expression(k_prec_lowest, true);
        if (member == nullptr || !members.push(*arena_, member)) {
            report_capacity();
            break;
        }
        if (!accept(TokenKind::comma)) {
            break;
        }
    }
    expect(TokenKind::paren_r, DiagId::parse_expected_token);
    Expr* tuple = make_node<Expr>(NodeKind::expr_tuple, at.range);
    if (tuple != nullptr) {
        tuple->args = members.finish<Expr>(*arena_);
        tuple->arg_count = members.count();
        if (tuple->args == nullptr && members.count() > 0U) {
            report_capacity();
        }
    }
    return tuple;
}

// CEP:ID: PARSER-249-parse-array-expr
// CEP:WHAT: Parses `[a, b, ...]` array expressions with optional trailing commas.
// CEP:WHY: array expressions share the bracket-delimited list shape of the aggregate grammar, and repeat syntax is rejected as a malformed element.
// CEP:STATUS: complete
// CEP:FAILURE: a missing closing bracket emits parse_expected_token.
// CEP:ASSUMES: repeat syntax (`[e; n]`) is not in the 0.1 grammar and is rejected as a malformed element.
// CEP:COST: O(elements).
// CEP:EVIDENCE: array-expression case in the parser tests.
auto Parser::parse_array_expr() noexcept -> Expr* {
    const Token at = current_;
    advance();
    NodeListBuilder members;
    while (!at_end() && current_.kind != TokenKind::bracket_r) {
        Expr* member = parse_expression(k_prec_lowest, true);
        if (member == nullptr || !members.push(*arena_, member)) {
            report_capacity();
            break;
        }
        if (!accept(TokenKind::comma)) {
            break;
        }
    }
    expect(TokenKind::bracket_r, DiagId::parse_expected_token);
    Expr* array = make_node<Expr>(NodeKind::expr_array, at.range);
    if (array != nullptr) {
        array->args = members.finish<Expr>(*arena_);
        array->arg_count = members.count();
        if (array->args == nullptr && members.count() > 0U) {
            report_capacity();
        }
    }
    return array;
}

// CEP:WHAT: Builds a range expression over an already-parsed begin; the caller has consumed the `..` / `..=` operator.
// CEP:WHY: ranges bind at assignment level with a tightly bound end operand, so comparisons stay inside the range.
// CEP:STATUS: complete
// CEP:FAILURE: a missing end operand propagates null; the inclusive flag rides Expr::flags bit k_range_inclusive_flag.
// CEP:ASSUMES: the operator token is already consumed; the end binds at logical-or level so comparisons stay inside the end.
// CEP:COST: O(end operand).
// CEP:EVIDENCE: for-in range case in the parser tests.
auto Parser::parse_range_expr(Expr* begin, bool inclusive) noexcept -> Expr* {
    const Token at = current_;
    Expr* end = parse_expression(k_prec_or_or, false);
    Expr* range = make_node<Expr>(NodeKind::expr_range, at.range);
    if (range == nullptr) {
        return nullptr;
    }
    range->lhs = begin;
    range->rhs = end;
    range->flags = inclusive ? k_range_inclusive_flag : 0U;
    return range;
}
}
