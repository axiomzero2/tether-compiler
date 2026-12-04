// CEP:FILE: hot/parser/parser_expr.cpp
// CEP:WHAT: Expression core of the parser: the precedence lattice as data, the precedence-climbing parse_expression loop with right-associative assignment and unary chains, non-associative chaining rejection, reserved compound assignments and `??`, the unary prefix layer, and the postfix chain of calls, index, field and method access, generic arguments, and `?` propagation.
// CEP:WHY: TTH-002 section 12 fixes the precedence lattice and associativity as conformance obligations; keeping the climb, unary, and postfix layers in one unit with the call-argument list parser keeps every hot translation unit under the CEP-0 line bound.
// CEP:CLASS: CEP-0
// CEP:STATUS: complete
// CEP:FAILURE: chained non-associative operators and reserved operators emit parse_invalid_operator_grouping or parse_reserved_construct and return an expr_error spanning the rejected chain; malformed delimiters emit parse_expected_token; the recursion is depth-bounded.
// CEP:ASSUMES: the primary, literal, and closure parsers are Parser members defined in sibling translation units; the level constants mirror the private Parser constants in parser.hpp and are kept in sync by the precedence tests.
// CEP:COST: O(expression tokens) with one arena node per operator; no heap traffic.
// CEP:EVIDENCE: precedence, associativity, chained-comparison, compound-assignment, postfix, and generic-call cases of tests/unit/parser/parser_test.cpp.

#include <cstdint>

#include "tether/parser/parser.hpp"

namespace tether::parser {

using namespace tether::ast;
using namespace tether::lexer;
using namespace tether::core;

namespace {
// CEP:WHAT: Maps an operator token to its TTH-002 section 12 precedence level; zero means not a binary operator.
// CEP:WHY: The precedence ladder postfix > unary > as > mul > add > shift > relational > equality > & > ^ > | > && > || is data, not nested branches. The level values mirror the private Parser constants in parser.hpp (kept in sync by the precedence tests).
// CEP:STATUS: complete
// CEP:FAILURE: none; assignment (2) and range (2) are handled by the caller before the lattice climb.
// CEP:ASSUMES: levels are even so +2 yields the next level for left associativity.
// CEP:COST: O(1) switch per operator token.
// CEP:EVIDENCE: precedence and associativity cases in tests/unit/parser/parser_test.cpp.
constexpr int k_level_assign = 2;
constexpr int k_level_or_or = 4;
constexpr int k_level_and_and = 6;
constexpr int k_level_bit_or = 8;
constexpr int k_level_bit_xor = 10;
constexpr int k_level_bit_and = 12;
constexpr int k_level_equality = 14;
constexpr int k_level_relational = 16;
constexpr int k_level_shift = 18;
constexpr int k_level_additive = 20;
constexpr int k_level_multiplicative = 22;
constexpr int k_level_cast = 24;
constexpr int k_level_step = 2;

auto binary_precedence_for(TokenKind kind) noexcept -> int {
    switch (kind) {
    case TokenKind::assign: case TokenKind::dot_dot: case TokenKind::dot_dot_eq: return k_level_assign;
    case TokenKind::or_or: return k_level_or_or;
    case TokenKind::and_and: return k_level_and_and;
    case TokenKind::pipe: return k_level_bit_or;
    case TokenKind::caret: return k_level_bit_xor;
    case TokenKind::amp: return k_level_bit_and;
    case TokenKind::eq: case TokenKind::not_equal: return k_level_equality;
    case TokenKind::lt: case TokenKind::le: case TokenKind::gt: case TokenKind::ge: return k_level_relational;
    case TokenKind::shift_left: case TokenKind::shift_right: return k_level_shift;
    case TokenKind::plus: case TokenKind::minus: return k_level_additive;
    case TokenKind::star: case TokenKind::slash: case TokenKind::percent: return k_level_multiplicative;
    case TokenKind::keyword_as: return k_level_cast;
    default: return 0;
    }
}
// CEP:WHAT: Maps a binary operator token to its AST BinaryOp encoding.
auto binary_op_for(TokenKind kind) noexcept -> std::uint8_t {
    switch (kind) {
    case TokenKind::plus: return static_cast<std::uint8_t>(BinaryOp::add);
    case TokenKind::minus: return static_cast<std::uint8_t>(BinaryOp::sub);
    case TokenKind::star: return static_cast<std::uint8_t>(BinaryOp::mul);
    case TokenKind::slash: return static_cast<std::uint8_t>(BinaryOp::div);
    case TokenKind::percent: return static_cast<std::uint8_t>(BinaryOp::rem);
    case TokenKind::amp: return static_cast<std::uint8_t>(BinaryOp::bit_and);
    case TokenKind::pipe: return static_cast<std::uint8_t>(BinaryOp::bit_or);
    case TokenKind::caret: return static_cast<std::uint8_t>(BinaryOp::bit_xor);
    case TokenKind::shift_left: return static_cast<std::uint8_t>(BinaryOp::shl);
    case TokenKind::shift_right: return static_cast<std::uint8_t>(BinaryOp::shr);
    case TokenKind::lt: return static_cast<std::uint8_t>(BinaryOp::lt);
    case TokenKind::le: return static_cast<std::uint8_t>(BinaryOp::le);
    case TokenKind::gt: return static_cast<std::uint8_t>(BinaryOp::gt);
    case TokenKind::ge: return static_cast<std::uint8_t>(BinaryOp::ge);
    case TokenKind::eq: return static_cast<std::uint8_t>(BinaryOp::eq);
    case TokenKind::not_equal: return static_cast<std::uint8_t>(BinaryOp::not_equal);
    case TokenKind::and_and: return static_cast<std::uint8_t>(BinaryOp::and_and);
    default: return static_cast<std::uint8_t>(BinaryOp::or_or);
    }
}
// CEP:WHAT: Reports whether a token is a reserved compound assignment (TTH-017 section 16 rejects `+=` and friends).
auto is_compound_assign(TokenKind kind) noexcept -> bool {
    switch (kind) {
    case TokenKind::plus_assign: case TokenKind::minus_assign: case TokenKind::star_assign:
    case TokenKind::slash_assign: case TokenKind::percent_assign: case TokenKind::amp_assign:
    case TokenKind::pipe_assign: case TokenKind::caret_assign: case TokenKind::shift_left_assign:
    case TokenKind::shift_right_assign: return true;
    default: return false;
    }
}
// CEP:WHAT: Reports whether a token is a non-associative comparison or range operator (TTH-002 section 12).
auto is_non_associative(TokenKind kind) noexcept -> bool {
    return kind == TokenKind::eq || kind == TokenKind::not_equal
        || kind == TokenKind::lt || kind == TokenKind::le
        || kind == TokenKind::gt || kind == TokenKind::ge
        || kind == TokenKind::dot_dot || kind == TokenKind::dot_dot_eq;
}
}

// CEP:ID: PARSER-230
// CEP:WHAT: Precedence-climbing expression core (TTH-002 section 12): right-associative assignment and unary chains, left-associative lattice, `as` casts, ranges, non-associative equality/relational/range with chaining rejection, and reserved compound assignments and `??`.
// CEP:WHY: Deterministic associativity is a conformance obligation; chained comparisons and compound assignment are parse_invalid_operator_grouping and parse_reserved_construct.
// CEP:STATUS: complete
// CEP:FAILURE: chained non-associative operators and reserved operators emit their diagnostic and return an expr_error spanning the rejected chain; the recursion is depth-bounded.
// CEP:ASSUMES: allow_struct_literal flows to the primary parser; ranges bind at assignment level with a tightly bound right side.
// CEP:COST: O(expression tokens); one node per operator.
// CEP:EVIDENCE: precedence, associativity, chained-comparison, and compound-assignment cases in tests/unit/parser/parser_test.cpp.
auto Parser::parse_expression(int min_precedence, bool allow_struct_literal) noexcept -> Expr* {
    if (!enter_depth()) {
        return make_error_expr();
    }
    Expr* left = parse_unary(allow_struct_literal);
    if (left == nullptr) {
        exit_depth();
        return nullptr;
    }
    bool saw_non_associative = false;
    for (;;) {
        const TokenKind kind = current_.kind;
        if (is_compound_assign(kind) || kind == TokenKind::question_question) {
            const Token at = current_;
            emit(DiagId::parse_reserved_construct, at);
            advance();
            static_cast<void>(parse_expression(k_prec_assign, false));
            Expr* error = make_error_expr();
            if (error != nullptr) {
                error->range.begin = left->range.begin;
            }
            exit_depth();
            return error;
        }
        const int precedence = binary_precedence_for(kind);
        if (precedence == 0 || precedence < min_precedence) {
            break;
        }
        const Token at = current_;
        if (is_non_associative(kind)) {
            if (saw_non_associative) {
                emit(DiagId::parse_invalid_operator_grouping, at);
                advance();
                static_cast<void>(parse_expression(precedence + k_level_step, false));
                Expr* error = make_error_expr();
                if (error != nullptr) {
                    error->range.begin = left->range.begin;
                }
                exit_depth();
                return error;
            }
            saw_non_associative = true;
        }
        advance();
        if (kind == TokenKind::keyword_as) {
            TypeExpr* target = parse_type_expr();
            Expr* cast = make_node<Expr>(NodeKind::expr_cast, at.range);
            if (cast == nullptr) {
                exit_depth();
                return left;
            }
            cast->lhs = left;
            cast->as_type = target;
            left = cast;
            continue;
        }
        if (kind == TokenKind::assign) {
            Expr* right = parse_expression(k_prec_assign, allow_struct_literal);
            Expr* assign = make_node<Expr>(NodeKind::expr_assign, at.range);
            if (assign == nullptr) {
                exit_depth();
                return left;
            }
            assign->lhs = left;
            assign->rhs = right;
            left = assign;
            continue;
        }
        if (kind == TokenKind::dot_dot || kind == TokenKind::dot_dot_eq) {
            Expr* range = parse_range_expr(left, kind == TokenKind::dot_dot_eq);
            if (range == nullptr) {
                exit_depth();
                return left;
            }
            left = range;
            continue;
        }
        Expr* right = parse_expression(precedence + k_level_step, allow_struct_literal);
        Expr* binary = make_node<Expr>(NodeKind::expr_binary, at.range);
        if (binary == nullptr || right == nullptr) {
            exit_depth();
            return left;
        }
        binary->lhs = left;
        binary->rhs = right;
        binary->binary_op = binary_op_for(kind);
        left = binary;
    }
    exit_depth();
    return left;
}

// CEP:ID: PARSER-231
// CEP:WHAT: Parses prefix operators: negation, logical not, bitwise-not (collapsed onto UnaryOp::not_, documented gap), dereference, shared and mutable address-of, and move.
// CEP:WHY: Unary operators are right-associative by recursion (TTH-002 section 12).
// CEP:STATUS: complete
// CEP:FAILURE: an operand error propagates as an expr_unary over an expr_error subtree; unknown starts fall through to postfix.
// CEP:ASSUMES: `& mut` maps onto Expr::is_mut; there is no distinct bitwise-not op in the AST.
// CEP:COST: O(1) per prefix.
// CEP:EVIDENCE: right-associative unary and &mut cases in the parser tests.
auto Parser::parse_unary(bool allow_struct_literal) noexcept -> Expr* {
    if (!enter_depth()) {
        return make_error_expr();
    }
    Expr* expr = nullptr;
    std::uint8_t op = 0U;
    switch (current_.kind) {
    case TokenKind::minus:
        op = static_cast<std::uint8_t>(UnaryOp::neg);
        break;
    case TokenKind::bang:
    case TokenKind::tilde:
        op = static_cast<std::uint8_t>(UnaryOp::not_);
        break;
    case TokenKind::star:
        op = static_cast<std::uint8_t>(UnaryOp::deref);
        break;
    case TokenKind::amp:
        op = static_cast<std::uint8_t>(UnaryOp::addr_of);
        break;
    case TokenKind::keyword_move:
        op = static_cast<std::uint8_t>(UnaryOp::move_);
        break;
    default:
        expr = parse_postfix(allow_struct_literal);
        exit_depth();
        return expr;
    }
    const Token at = current_;
    advance();
    expr = make_node<Expr>(NodeKind::expr_unary, at.range);
    if (expr != nullptr) {
        expr->unary_op = op;
        expr->is_mut = op == static_cast<std::uint8_t>(UnaryOp::addr_of) && accept(TokenKind::keyword_mut);
        expr->lhs = parse_unary(allow_struct_literal);
    } else {
        static_cast<void>(parse_unary(allow_struct_literal));
    }
    exit_depth();
    return expr;
}

// CEP:ID: PARSER-232
// CEP:WHAT: Parses postfix chains: calls, index, field and method access, `::<T>` generic arguments (single colon pair), `?` propagation, and reserved `??`.
// CEP:WHY: Postfix binds tighter than every prefix operator; `?` wraps its operand in expr_question.
// CEP:STATUS: complete
// CEP:FAILURE: `??` emits parse_reserved_construct and returns an expr_error; malformed delimiters emit parse_expected_token.
// CEP:ASSUMES: generic argument lists ride Expr::as_type for sema's check_generic_arguments.
// CEP:COST: O(chain length).
// CEP:EVIDENCE: generic-call and question-propagation cases in the parser tests.
auto Parser::parse_postfix(bool allow_struct_literal) noexcept -> Expr* {
    Expr* expr = parse_primary(allow_struct_literal);
    if (expr == nullptr) {
        return nullptr;
    }
    for (;;) {
        switch (current_.kind) {
        case TokenKind::paren_l: {
            const Token at = current_;
            std::uint32_t count = 0U;
            Expr** args = parse_call_args(count);
            Expr* call = make_node<Expr>(NodeKind::expr_call, at.range);
            if (call == nullptr) {
                return expr;
            }
            call->callee = expr;
            call->args = args;
            call->arg_count = count;
            expr = call;
            break;
        }
        case TokenKind::bracket_l: {
            const Token at = current_;
            advance();
            Expr* index = parse_expression(k_prec_lowest, true);
            expect(TokenKind::bracket_r, DiagId::parse_expected_token);
            Expr* node = make_node<Expr>(NodeKind::expr_index, at.range);
            if (node == nullptr) {
                return expr;
            }
            node->lhs = expr;
            node->rhs = index;
            expr = node;
            break;
        }
        case TokenKind::dot: {
            const Token at = current_;
            advance();
            const std::uint32_t name = expect_identifier(DiagId::parse_expected_token);
            if (current_.kind == TokenKind::paren_l) {
                std::uint32_t count = 0U;
                Expr** args = parse_call_args(count);
                Expr* method = make_node<Expr>(NodeKind::expr_method_call, at.range);
                if (method == nullptr) {
                    return expr;
                }
                method->callee = expr;
                method->name_id = name;
                method->args = args;
                method->arg_count = count;
                expr = method;
            } else {
                Expr* field = make_node<Expr>(NodeKind::expr_field, at.range);
                if (field == nullptr) {
                    return expr;
                }
                field->lhs = expr;
                field->name_id = name;
                expr = field;
            }
            break;
        }
        case TokenKind::double_colon: {
            if (peek().kind != TokenKind::lt) {
                return expr;
            }
            advance();
            std::uint32_t count = 0U;
            TypeExpr** args = parse_generic_argument_list(count);
            TypeExpr* argument_list = make_node<TypeExpr>(NodeKind::type_generic, current_.range);
            if (argument_list != nullptr) {
                argument_list->args = args;
                argument_list->arg_count = count;
            }
            expr->as_type = argument_list;
            break;
        }
        case TokenKind::question: {
            const Token at = current_;
            advance();
            Expr* propagated = make_node<Expr>(NodeKind::expr_question, at.range);
            if (propagated == nullptr) {
                return expr;
            }
            propagated->lhs = expr;
            expr = propagated;
            break;
        }
        case TokenKind::question_question: {
            emit(DiagId::parse_reserved_construct, current_);
            advance();
            Expr* error = make_error_expr();
            if (error != nullptr) {
                error->range.begin = expr->range.begin;
            }
            return error;
        }
        default:
            return expr;
        }
    }
}

// CEP:ID: PARSER-247-parse-call-args
// CEP:WHAT: Parses a call argument list with optional trailing commas.
// CEP:WHY: calls and method calls share one argument list shape, so the delimiter handling and trailing-comma rule exist once.
// CEP:STATUS: complete
// CEP:FAILURE: a missing closing paren emits parse_expected_token; argument errors stop the list.
// CEP:ASSUMES: the caller saw the opening paren; this function consumes both delimiters.
// CEP:COST: O(arguments).
// CEP:EVIDENCE: call and generic-call cases.
auto Parser::parse_call_args(std::uint32_t& count) noexcept -> Expr** {
    count = 0U;
    if (!expect(TokenKind::paren_l, DiagId::parse_expected_token)) {
        return nullptr;
    }
    NodeListBuilder builder;
    while (!at_end() && current_.kind != TokenKind::paren_r) {
        Expr* argument = parse_expression(k_prec_lowest, true);
        if (argument == nullptr || !builder.push(*arena_, argument)) {
            report_capacity();
            break;
        }
        if (!accept(TokenKind::comma)) {
            break;
        }
    }
    expect(TokenKind::paren_r, DiagId::parse_expected_token);
    count = builder.count();
    Expr** args = builder.finish<Expr>(*arena_);
    if (args == nullptr && count > 0U) {
        report_capacity();
    }
    return args;
}
}

// CEP:ID: PARSER-092
