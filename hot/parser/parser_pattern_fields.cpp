// CEP:FILE: hot/parser/parser_pattern_fields.cpp
// CEP:WHAT: Pattern endpoints, struct-pattern fields, and irrefutability of the parser: literal and constant-path endpoints with optional negation, the struct-pattern field list with its parallel name and pattern arrays over the file-local id list builder, and the let-binding irrefutability classifier. The pattern core lives in parser_patterns.cpp.
// CEP:WHY: TTH-002 section 13.11 fixes the endpoint set the exhaustiveness checker can evaluate and the struct-pattern field grammar; isolating these members keeps every hot translation unit under the CEP-0 line bound with the id list builder kept file-local beside its user.
// CEP:CLASS: CEP-0
// CEP:STATUS: complete
// CEP:FAILURE: an unknown endpoint start emits parse_invalid_pattern and returns null without consuming; a malformed struct-pattern field emits parse_invalid_pattern and stops the list; irrefutability returns false for every kind it cannot prove.
// CEP:ASSUMES: the pattern atom switch (parser_patterns.cpp) dispatches into these members; struct patterns build parallel arrays because CEP-0 forbids std containers in hot code.
// CEP:COST: O(pattern tokens); one arena node per pattern, one cell per field, and one id array per struct pattern.
// CEP:EVIDENCE: range-pattern, struct-pattern, and let-with-pattern cases of tests/unit/parser/parser_test.cpp.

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
