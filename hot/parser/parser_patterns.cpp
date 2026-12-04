// CEP:FILE: hot/parser/parser_patterns.cpp
// CEP:WHAT: Pattern grammar core of the parser: the top-level pattern form with ranges and or-patterns, and the pattern atom switch over wildcard, tuple, reference, mut binding, identifier paths with variant payloads and struct fields, `@` bindings, and literal endpoints. Range endpoints, struct-pattern fields, and irrefutability live in parser_pattern_fields.cpp.
// CEP:WHY: TTH-002 section 13.11 with the TTH-017 amendments fixes the closed pattern set; isolating it from the former parser_expr.cpp unit keeps every hot translation unit under the CEP-0 line bound.
// CEP:CLASS: CEP-0
// CEP:STATUS: complete
// CEP:FAILURE: an unknown start emits parse_invalid_pattern and returns null without consuming; malformed member lists recover at their closing delimiter; irrefutability returns false for every kind it cannot prove, so let bindings never accept a refutable pattern silently.
// CEP:ASSUMES: pattern recursion is bounded by k_max_parse_depth; the endpoint, struct-field, and list parsers are Parser members defined in sibling translation units.
// CEP:COST: O(pattern tokens); one arena node per pattern and one cell per list member.
// CEP:EVIDENCE: pattern-form cases of tests/unit/parser/parser_test.cpp.

#include <cstdint>

#include "tether/parser/parser.hpp"

namespace tether::parser {

using namespace tether::ast;
using namespace tether::lexer;
using namespace tether::core;

// CEP:ID: PARSER-210
// CEP:WHAT: Parses one pattern: or-patterns (top level), literal and range patterns, tuple, struct with field patterns, enum paths with payload, reference and &mut patterns, wildcard, bindings, and `x @ pattern`.
// CEP:WHY: TTH-002 13.11 with the TTH-017 amendments fixes the closed pattern forms; ranges bind tighter than `|`.
// CEP:STATUS: complete
// CEP:FAILURE: an unknown start emits parse_invalid_pattern and returns null without consuming; range patterns over non-endpoints emit parse_invalid_pattern.
// CEP:ASSUMES: an inclusive range is encoded by Pattern::is_mut on pattern_range nodes (parser-local encoding, documented contract gap).
// CEP:COST: O(pattern tokens); recursion bounded by k_max_parse_depth.
// CEP:EVIDENCE: pattern-form cases in tests/unit/parser/parser_test.cpp.
auto Parser::parse_pattern() noexcept -> Pattern* {
    if (!enter_depth()) {
        return nullptr;
    }
    Pattern* pattern = parse_pattern_atom();
    if (pattern != nullptr && (current_.kind == TokenKind::dot_dot || current_.kind == TokenKind::dot_dot_eq)
        && (pattern->kind == NodeKind::pattern_literal || pattern->kind == NodeKind::pattern_path)) {
        const bool inclusive = current_.kind == TokenKind::dot_dot_eq;
        advance();
        Pattern* end = parse_pattern_endpoint();
        Pattern* range = make_node<Pattern>(NodeKind::pattern_range, pattern->range);
        if (range != nullptr) {
            range->left = pattern;
            range->right = end;
            range->is_mut = inclusive;
        }
        pattern = range;
    }
    while (pattern != nullptr && current_.kind == TokenKind::pipe) {
        advance();
        Pattern* right = parse_pattern_atom();
        if (right != nullptr && (current_.kind == TokenKind::dot_dot || current_.kind == TokenKind::dot_dot_eq)
            && (right->kind == NodeKind::pattern_literal || right->kind == NodeKind::pattern_path)) {
            const bool inclusive = current_.kind == TokenKind::dot_dot_eq;
            advance();
            Pattern* end = parse_pattern_endpoint();
            Pattern* range = make_node<Pattern>(NodeKind::pattern_range, right->range);
            if (range != nullptr) {
                range->left = right;
                range->right = end;
                range->is_mut = inclusive;
            }
            right = range;
        }
        Pattern* or_pattern = make_node<Pattern>(NodeKind::pattern_or, pattern->range);
        if (or_pattern == nullptr) {
            break;
        }
        or_pattern->left = pattern;
        or_pattern->right = right;
        pattern = or_pattern;
    }
    exit_depth();
    return pattern;
}

// CEP:ID: PARSER-211
// CEP:WHAT: Parses one pattern atom: wildcard, literal endpoints, tuple, reference, mut binding, identifier paths with variant payload / struct fields / `@` binding.
// CEP:WHY: one atom switch owns every pattern head so or-patterns and ranges compose over a single well-formed unit.
// CEP:STATUS: complete
// CEP:FAILURE: an unknown start emits parse_invalid_pattern and returns null without consuming (callers guarantee progress); malformed lists recover at their closing delimiter.
// CEP:ASSUMES: struct patterns and variant payloads consume their delimiters here; a single-element parenthesized pattern returns the inner pattern.
// CEP:COST: O(pattern tokens).
// CEP:EVIDENCE: pattern-form cases in the parser tests.
auto Parser::parse_pattern_atom() noexcept -> Pattern* {
    if (!enter_depth()) {
        return nullptr;
    }
    Pattern* pattern = nullptr;
    switch (current_.kind) {
    case TokenKind::keyword_underscore: {
        pattern = make_node<Pattern>(NodeKind::pattern_wildcard, current_.range);
        advance();
        break;
    }
    case TokenKind::paren_l: {
        const Token at = current_;
        advance();
        if (accept(TokenKind::paren_r)) {
            pattern = make_node<Pattern>(NodeKind::pattern_tuple, at.range);
            break;
        }
        Pattern* first = parse_pattern();
        if (!accept(TokenKind::comma)) {
            expect(TokenKind::paren_r, DiagId::parse_invalid_pattern);
            pattern = first;
            break;
        }
        NodeListBuilder fields;
        if (first != nullptr) {
            static_cast<void>(fields.push(*arena_, first));
        }
        while (!at_end() && current_.kind != TokenKind::paren_r) {
            Pattern* member = parse_pattern();
            if (member == nullptr || !fields.push(*arena_, member)) {
                report_capacity();
                break;
            }
            if (!accept(TokenKind::comma)) {
                break;
            }
        }
        expect(TokenKind::paren_r, DiagId::parse_invalid_pattern);
        pattern = make_node<Pattern>(NodeKind::pattern_tuple, at.range);
        if (pattern != nullptr) {
            pattern->fields = fields.finish<Pattern>(*arena_);
            pattern->field_count = fields.count();
            if (pattern->fields == nullptr && fields.count() > 0U) {
                report_capacity();
            }
        }
        break;
    }
    case TokenKind::amp: {
        const Token at = current_;
        advance();
        pattern = make_node<Pattern>(NodeKind::pattern_reference, at.range);
        if (pattern != nullptr) {
            pattern->is_mut = accept(TokenKind::keyword_mut);
            pattern->left = parse_pattern_atom();
        }
        break;
    }
    case TokenKind::keyword_mut: {
        const Token at = current_;
        advance();
        pattern = make_node<Pattern>(NodeKind::pattern_binding, at.range);
        if (pattern != nullptr) {
            pattern->is_mut = true;
            pattern->name_id = expect_identifier(DiagId::parse_invalid_pattern);
        }
        break;
    }
    case TokenKind::identifier: {
        const Token at = current_;
        std::uint32_t path_id = current_.text_id;
        advance();
        while (current_.kind == TokenKind::double_colon && peek().kind == TokenKind::identifier) {
            advance();
            path_id = make_joined_id(path_id, expect_identifier(DiagId::parse_invalid_pattern));
        }
        const bool is_path = at.range.begin.offset != 0U && path_id != at.text_id;
        if (current_.kind == TokenKind::at_sign) {
            advance();
            pattern = make_node<Pattern>(NodeKind::pattern_at, at.range);
            if (pattern != nullptr) {
                pattern->name_id = path_id;
                pattern->left = parse_pattern();
            }
            break;
        }
        if (current_.kind == TokenKind::paren_l) {
            advance();
            NodeListBuilder fields;
            while (!at_end() && current_.kind != TokenKind::paren_r) {
                Pattern* member = parse_pattern();
                if (member == nullptr || !fields.push(*arena_, member)) {
                    report_capacity();
                    break;
                }
                if (!accept(TokenKind::comma)) {
                    break;
                }
            }
            expect(TokenKind::paren_r, DiagId::parse_invalid_pattern);
            pattern = make_node<Pattern>(NodeKind::pattern_path, at.range);
            if (pattern != nullptr) {
                pattern->name_id = path_id;
                pattern->fields = fields.finish<Pattern>(*arena_);
                pattern->field_count = fields.count();
                if (pattern->fields == nullptr && fields.count() > 0U) {
                    report_capacity();
                }
            }
            break;
        }
        if (current_.kind == TokenKind::brace_l) {
            advance();
            pattern = make_node<Pattern>(NodeKind::pattern_struct, at.range);
            if (pattern != nullptr) {
                pattern->name_id = path_id;
                pattern->fields = parse_struct_pattern_fields(pattern->field_count, &pattern->field_names);
            }
            expect(TokenKind::brace_r, DiagId::parse_invalid_pattern);
            break;
        }
        pattern = make_node<Pattern>(is_path ? NodeKind::pattern_path : NodeKind::pattern_binding, at.range);
        if (pattern != nullptr) {
            pattern->name_id = path_id;
        }
        break;
    }
    case TokenKind::minus:
    case TokenKind::integer_literal:
    case TokenKind::float_literal:
    case TokenKind::char_literal:
    case TokenKind::string_literal:
    case TokenKind::bool_literal_true:
    case TokenKind::bool_literal_false:
    case TokenKind::null_literal:
        pattern = parse_pattern_endpoint();
        break;
    default:
        emit(DiagId::parse_invalid_pattern, current_);
        pattern = nullptr;
        break;
    }
    exit_depth();
    return pattern;
}
}
