// CEP:FILE: hot/parser/parser_patterns.cpp
// CEP:WHAT: Pattern grammar of the parser: or-patterns, literal and range endpoints, tuple and parenthesized patterns, struct patterns with parallel field-name arrays, enum paths with payloads, reference and mut bindings, the `@` binding form, and irrefutability classification.
// CEP:WHY: TTH-002 section 13.11 with the TTH-017 amendments fixes the closed pattern set; isolating it from the former parser_expr.cpp unit keeps every hot translation unit under the CEP-0 line bound, with the arena-backed id list builder kept file-local beside its pattern users.
// CEP:CLASS: CEP-0
// CEP:STATUS: complete
// CEP:FAILURE: an unknown start emits parse_invalid_pattern and returns null without consuming; malformed member lists recover at their closing delimiter; irrefutability returns false for every kind it cannot prove, so let bindings never accept a refutable pattern silently.
// CEP:ASSUMES: pattern recursion is bounded by k_max_parse_depth; parse_struct_pattern_fields builds parallel pattern and id arrays because CEP-0 forbids std containers in hot code.
// CEP:COST: O(pattern tokens); one arena node per pattern, one cell per list member, and one id array per struct pattern.
// CEP:EVIDENCE: pattern-form, range-pattern, and struct-pattern cases of tests/unit/parser/parser_test.cpp.

#include <cstddef>
#include <cstdint>

#include "tether/parser/parser.hpp"

namespace tether::parser {

using namespace tether::ast;
using namespace tether::lexer;
using namespace tether::core;

namespace {
// CEP:WHAT: Arena-backed growable list of interned ids used by struct pattern field names.
// CEP:WHY: CEP-0 forbids std containers; pattern field names are variable length.
// CEP:STATUS: complete
// CEP:FAILURE: push returns false on arena exhaustion; finish returns null for an empty list.
// CEP:ASSUMES: same arena for cells and the finished array.
// CEP:COST: one 16-byte bump per push, one array per finish.
// CEP:EVIDENCE: struct-pattern cases in tests/unit/parser/parser_test.cpp.
struct IdListBuilder {
    struct Cell {
        std::uint32_t id = 0U;
        Cell* next = nullptr;
    };
    Cell* head_ = nullptr;
    Cell* tail_ = nullptr;
    std::uint32_t count_ = 0U;

    [[nodiscard]] auto count() const noexcept -> std::uint32_t { return count_; }

    auto push(BumpArena& arena, std::uint32_t id) noexcept -> bool {
        Cell* cell = static_cast<Cell*>(arena.allocate(sizeof(Cell), alignof(Cell)));
        if (cell == nullptr) {
            return false;
        }
        cell->id = id;
        cell->next = nullptr;
        if (tail_ == nullptr) {
            head_ = cell;
        } else {
            tail_->next = cell;
        }
        tail_ = cell;
        count_ += 1U;
        return true;
    }
    [[nodiscard]] auto finish(BumpArena& arena) noexcept -> std::uint32_t* {
        if (count_ == 0U) {
            return nullptr;
        }
        void* raw = arena.allocate(static_cast<std::size_t>(count_) * sizeof(std::uint32_t), alignof(std::uint32_t));
        if (raw == nullptr) {
            return nullptr;
        }
        std::uint32_t* out = static_cast<std::uint32_t*>(raw);
        Cell* cell = head_;
        for (std::uint32_t index = 0U; index < count_; ++index) {
            out[index] = cell->id;
            cell = cell->next;
        }
        return out;
    }
};
}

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

// CEP:ID: PARSER-241-parse-pattern-endpoint
// CEP:WHAT: Parses a range or literal pattern endpoint: optionally negated literals and constant paths.
// CEP:WHY: range endpoints accept exactly the literal and constant-path forms the exhaustiveness checker can evaluate, so uncheckable endpoints are rejected at parse time.
// CEP:STATUS: complete
// CEP:FAILURE: an unknown start emits parse_invalid_pattern and returns null without consuming.
// CEP:ASSUMES: negative endpoints keep the absolute value in integer_value with is_negative set.
// CEP:COST: O(endpoint tokens).
// CEP:EVIDENCE: range-pattern cases in the parser tests.
auto Parser::parse_pattern_endpoint() noexcept -> Pattern* {
    bool negative = false;
    if (current_.kind == TokenKind::minus) {
        negative = true;
        advance();
    }
    Pattern* pattern = nullptr;
    switch (current_.kind) {
    case TokenKind::integer_literal:
        pattern = make_node<Pattern>(NodeKind::pattern_literal, current_.range);
        if (pattern != nullptr) {
            pattern->integer_value = current_.integer_value;
            pattern->is_negative = negative;
        }
        advance();
        break;
    case TokenKind::float_literal:
        pattern = make_node<Pattern>(NodeKind::pattern_literal, current_.range);
        if (pattern != nullptr) {
            pattern->float_value = current_.float_value;
            pattern->is_negative = negative;
        }
        advance();
        break;
    case TokenKind::char_literal:
        pattern = make_node<Pattern>(NodeKind::pattern_literal, current_.range);
        if (pattern != nullptr) {
            pattern->char_value = current_.char_value;
        }
        advance();
        break;
    case TokenKind::string_literal:
        pattern = make_node<Pattern>(NodeKind::pattern_literal, current_.range);
        if (pattern != nullptr) {
            pattern->name_id = current_.text_id;
        }
        advance();
        break;
    case TokenKind::bool_literal_true:
    case TokenKind::bool_literal_false:
    case TokenKind::null_literal:
        // Bool and null endpoint patterns carry their truth value in
        // integer_value; the parser has no dedicated slot (documented gap).
        pattern = make_node<Pattern>(NodeKind::pattern_literal, current_.range);
        if (pattern != nullptr) {
            pattern->integer_value = current_.kind == TokenKind::bool_literal_true ? 1U : 0U;
        }
        advance();
        break;
    case TokenKind::identifier: {
        std::uint32_t path_id = current_.text_id;
        pattern = make_node<Pattern>(NodeKind::pattern_path, current_.range);
        advance();
        while (current_.kind == TokenKind::double_colon && peek().kind == TokenKind::identifier) {
            advance();
            path_id = make_joined_id(path_id, expect_identifier(DiagId::parse_invalid_pattern));
        }
        if (pattern != nullptr) {
            pattern->name_id = path_id;
        }
        break;
    }
    default:
        emit(DiagId::parse_invalid_pattern, current_);
        break;
    }
    return pattern;
}

// CEP:ID: PARSER-242-parse-struct-pattern-fields
// CEP:WHAT: Parses struct-pattern fields (`name`, `mut name`, or `name : pattern`) into parallel pattern and name arrays.
// CEP:WHY: struct patterns pair every sub-pattern with its field name, and the parallel arrays keep that pairing explicit for sema without a std container.
// CEP:STATUS: complete
// CEP:FAILURE: a malformed field emits parse_invalid_pattern and stops the list; the caller consumes the closing brace.
// CEP:ASSUMES: field shorthand becomes a binding pattern carrying the field name.
// CEP:COST: O(fields).
// CEP:EVIDENCE: struct-pattern case in the parser tests.
auto Parser::parse_struct_pattern_fields(std::uint32_t& count, std::uint32_t** names) noexcept -> Pattern** {
    count = 0U;
    *names = nullptr;
    NodeListBuilder patterns;
    IdListBuilder ids;
    while (!at_end() && current_.kind != TokenKind::brace_r) {
        bool is_mut = accept(TokenKind::keyword_mut);
        const std::uint32_t field_name = expect_identifier(DiagId::parse_invalid_pattern);
        Pattern* value = nullptr;
        if (accept(TokenKind::colon)) {
            value = parse_pattern();
        } else {
            value = make_node<Pattern>(NodeKind::pattern_binding, current_.range);
            if (value != nullptr) {
                value->name_id = field_name;
                value->is_mut = is_mut;
            }
        }
        if (value != nullptr) {
            static_cast<void>(patterns.push(*arena_, value));
        }
        static_cast<void>(ids.push(*arena_, field_name));
        if (!accept(TokenKind::comma)) {
            break;
        }
    }
    count = patterns.count();
    Pattern** fields = patterns.finish<Pattern>(*arena_);
    *names = ids.finish(*arena_);
    if ((fields == nullptr && count > 0U) || (*names == nullptr && count > 0U)) {
        report_capacity();
    }
    return fields;
}

// CEP:ID: PARSER-243-pattern-is-irrefutable
// CEP:WHAT: Reports whether a pattern admits at least one value of its type (irrefutability for let bindings).
// CEP:WHY: let bindings must reject refutable patterns, so classification walks the same closed kind set the pattern parsers produce.
// CEP:STATUS: complete
// CEP:FAILURE: none; pure classification.
// CEP:ASSUMES: or-patterns are irrefutable when either side is; nested fields must all be irrefutable.
// CEP:COST: O(pattern size).
// CEP:EVIDENCE: let-with-pattern cases in the parser tests.
auto Parser::pattern_is_irrefutable(const Pattern* pattern) const noexcept -> bool {
    if (pattern == nullptr) {
        return false;
    }
    switch (pattern->kind) {
    case NodeKind::pattern_wildcard:
    case NodeKind::pattern_binding:
        return true;
    case NodeKind::pattern_or:
        return pattern_is_irrefutable(pattern->left) || pattern_is_irrefutable(pattern->right);
    case NodeKind::pattern_reference:
    case NodeKind::pattern_at:
        return pattern_is_irrefutable(pattern->left);
    case NodeKind::pattern_tuple:
    case NodeKind::pattern_struct: {
        for (std::uint32_t index = 0U; index < pattern->field_count; ++index) {
            if (!pattern_is_irrefutable(pattern->fields[index])) {
                return false;
            }
        }
        return true;
    }
    default:
        return false;
    }
}
}
