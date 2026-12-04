// CEP:FILE: hot/parser/parser_primary.cpp
// CEP:WHAT: Primary expression layer of the parser: the primary dispatch, literals with mandatory suffixes, struct literals over a consumed path, closures with explicit mode-prefixed captures and the bracket capture list, and the parallel-array allocation helper.
// CEP:WHY: TTH-002 sections 12 and 13.12 fix the primary forms and the closure grammar; isolating the primary layer from the former parser_expr.cpp unit keeps every hot translation unit under the CEP-0 line bound with the capture machinery beside its closure user.
// CEP:CLASS: CEP-0
// CEP:STATUS: complete
// CEP:FAILURE: an unknown start emits parse_expected_token and returns expr_error without consuming structural delimiters; a missing or unknown string or char suffix emits parse_invalid_literal_suffix; missing delimiters emit parse_expected_token or parse_missing_block_brace.
// CEP:ASSUMES: struct literals parse only when allow_struct_literal is set, per the deterministic statement-position rule documented on parse_struct_literal; the control-flow and statement parsers are Parser members in sibling units.
// CEP:COST: O(1) dispatch plus the chosen form; one arena node per element and one pair of value arrays per capture list.
// CEP:EVIDENCE: literal-suffix, struct-literal disambiguation, closure, and capture cases of tests/unit/parser/parser_test.cpp.

#include <cstddef>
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
// Parser-local encodings for string and char literal suffixes stored in the
// high byte of Expr::literal_kind; numeric suffixes use the LiteralSuffix
// enumeration values directly. Sema has no names.hpp constants for these yet
// (contract gap noted in the W1-A report).
constexpr std::uint32_t k_suffix_str = 1U;
constexpr std::uint32_t k_suffix_bytes = 2U;
constexpr std::uint32_t k_suffix_cstr = 3U;
constexpr std::uint32_t k_suffix_char = 1U;
// Closure flag: `move |...|` transfers every mentioned capture (Expr::flags).
constexpr std::uint32_t k_closure_move_all = 0x10U;
// CEP:WHAT: Allocates one arena array of values (not pointers) for parallel capture arrays.
// CEP:WHY: Expr::capture_modes / capture_names are value arrays; NodeListBuilder::finish only produces pointer arrays.
// CEP:STATUS: complete
// CEP:FAILURE: returns null on arena exhaustion; callers report driver_capacity_exceeded once.
// CEP:ASSUMES: count fits the arena reservation.
// CEP:COST: one bump.
// CEP:EVIDENCE: closure and defer capture cases in the parser tests.
template <typename T>
auto allocate_value_array(BumpArena& arena, std::uint32_t count) noexcept -> T* {
    if (count == 0U) {
        return nullptr;
    }
    void* raw = arena.allocate(static_cast<std::size_t>(count) * sizeof(T), alignof(T));
    return static_cast<T*>(raw);
}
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

// CEP:ID: PARSER-233
// CEP:WHAT: Parses primary expressions: literals with mandatory suffixes, self, copy/drop intrinsics, unsafe/const blocks, control flow, closures, tuples/parens, arrays, and identifier paths with struct literals.
// CEP:WHY: The primary layer decides the struct-literal ambiguity and anchors every postfix chain.
// CEP:STATUS: complete
// CEP:FAILURE: an unknown start emits parse_expected_token and returns expr_error without consuming structural delimiters (callers guarantee progress).
// CEP:ASSUMES: struct literals parse only when allow_struct_literal is set (see parse_struct_literal for the deterministic rule).
// CEP:COST: O(1) dispatch plus the chosen form.
// CEP:EVIDENCE: literal, path, tuple, array, and control-flow cases in the parser tests.
auto Parser::parse_primary(bool allow_struct_literal) noexcept -> Expr* {
    if (!enter_depth()) {
        return make_error_expr();
    }
    Expr* expr = nullptr;
    switch (current_.kind) {
    case TokenKind::integer_literal:
    case TokenKind::float_literal:
    case TokenKind::char_literal:
    case TokenKind::string_literal:
    case TokenKind::bool_literal_true:
    case TokenKind::bool_literal_false:
    case TokenKind::null_literal:
        expr = parse_literal_expr(current_);
        break;
    case TokenKind::keyword_self:
        expr = parse_self_expr();
        break;
    case TokenKind::keyword_copy:
        expr = parse_copy_drop_expr(true);
        break;
    case TokenKind::keyword_drop:
        expr = parse_copy_drop_expr(false);
        break;
    case TokenKind::keyword_unsafe:
        expr = parse_unsafe_expr();
        break;
    case TokenKind::keyword_const:
        if (peek().kind == TokenKind::brace_l) {
            expr = parse_const_block_expr();
        } else {
            emit(DiagId::parse_expected_token, current_);
            expr = make_error_expr();
        }
        break;
    case TokenKind::keyword_if:
        expr = parse_if_expr();
        break;
    case TokenKind::keyword_match:
        expr = parse_match_expr();
        break;
    case TokenKind::keyword_loop:
        expr = parse_loop_expr(false, 0U);
        break;
    case TokenKind::keyword_break:
        expr = parse_break_expr();
        break;
    case TokenKind::keyword_continue:
        expr = parse_continue_expr();
        break;
    case TokenKind::keyword_return:
        expr = parse_return_expr();
        break;
    case TokenKind::keyword_move:
        if (peek().kind == TokenKind::or_or || peek().kind == TokenKind::pipe) {
            expr = parse_closure_expr();
        } else {
            expr = parse_unary(allow_struct_literal);
        }
        break;
    case TokenKind::pipe:
    case TokenKind::or_or:
        expr = parse_closure_expr();
        break;
    case TokenKind::paren_l:
        expr = parse_tuple_or_paren();
        break;
    case TokenKind::bracket_l:
        expr = parse_array_expr();
        break;
    case TokenKind::identifier: {
        const Token at = current_;
        std::uint32_t path_id = current_.text_id;
        advance();
        while (current_.kind == TokenKind::double_colon && peek().kind == TokenKind::identifier) {
            advance();
            path_id = make_joined_id(path_id, expect_identifier(DiagId::parse_expected_token));
        }
        expr = make_node<Expr>(NodeKind::expr_path, at.range);
        if (expr != nullptr) {
            expr->name_id = path_id;
            if (allow_struct_literal && current_.kind == TokenKind::brace_l) {
                expr = parse_struct_literal(expr);
            }
        }
        break;
    }
    default:
        emit(DiagId::parse_expected_token, current_);
        expr = make_error_expr();
        break;
    }
    exit_depth();
    return expr;
}

// CEP:ID: PARSER-234
// CEP:WHAT: Builds a literal expression from one token and enforces the mandatory string/char suffix forms (`_str`, `_bytes`, `_cstr`, `_char); numeric suffixes arrive from the lexer's closed set.
// CEP:WHY: TTH-003 forbids untyped literals; the literal_kind encoding is base | suffix << 8 per names.hpp.
// CEP:STATUS: complete
// CEP:FAILURE: a missing or unknown string/char suffix emits parse_invalid_literal_suffix and the literal keeps suffix zero.
// CEP:ASSUMES: the caller passes the current token and this function advances past it.
// CEP:COST: O(1) plus suffix text compare.
// CEP:EVIDENCE: literal-suffix cases in tests/unit/parser/parser_test.cpp.
auto Parser::parse_literal_expr(Token token) noexcept -> Expr* {
    advance();
    std::uint32_t base = builtin::kLiteralBaseInteger;
    std::uint32_t suffix = 0U;
    switch (token.kind) {
    case TokenKind::integer_literal:
        base = builtin::kLiteralBaseInteger;
        suffix = static_cast<std::uint32_t>(token.suffix);
        break;
    case TokenKind::float_literal:
        base = builtin::kLiteralBaseFloat;
        suffix = static_cast<std::uint32_t>(token.suffix);
        break;
    case TokenKind::char_literal:
        base = builtin::kLiteralBaseChar;
        if (current_.kind == TokenKind::identifier && view(current_.text_id) == "_char") {
            suffix = k_suffix_char;
            advance();
        } else {
            emit(DiagId::parse_invalid_literal_suffix, current_);
        }
        break;
    case TokenKind::string_literal:
        base = builtin::kLiteralBaseString;
        if (current_.kind == TokenKind::identifier) {
            const std::string_view name = view(current_.text_id);
            if (name == "_str") {
                suffix = k_suffix_str;
                advance();
            } else if (name == "_bytes") {
                suffix = k_suffix_bytes;
                advance();
            } else if (name == "_cstr") {
                suffix = k_suffix_cstr;
                advance();
            } else {
                emit(DiagId::parse_invalid_literal_suffix, current_);
            }
        } else {
            emit(DiagId::parse_invalid_literal_suffix, current_);
        }
        break;
    case TokenKind::bool_literal_true:
        base = builtin::kLiteralBaseTrue;
        break;
    case TokenKind::bool_literal_false:
        base = builtin::kLiteralBaseFalse;
        break;
    default:
        base = builtin::kLiteralBaseNull;
        break;
    }
    Expr* expr = make_node<Expr>(NodeKind::expr_literal, token.range);
    if (expr == nullptr) {
        return nullptr;
    }
    expr->literal_kind = base | (suffix << builtin::kLiteralKindShift);
    // The value members share one union; only the base-appropriate member is set.
    if (base == builtin::kLiteralBaseInteger) {
        expr->integer_value = token.integer_value;
    } else if (base == builtin::kLiteralBaseFloat) {
        expr->float_value = token.float_value;
    } else if (base == builtin::kLiteralBaseChar) {
        expr->char_value = token.char_value;
    }
    return expr;
}

// CEP:ID: PARSER-235
// CEP:WHAT: Parses a struct literal `Path { field: expr, ... }` after its path was consumed.
// CEP:WHY: The deterministic statement-position rule: brace-literals attach to a preceding path in expression contexts (initializers, arguments, tails); match scrutinees and for iterables pass allow_struct_literal=false so `{` always starts the body — `if`/`while` conditions are parenthesized by the EBNF and therefore never ambiguous.
// CEP:STATUS: complete
// CEP:FAILURE: a missing field name or brace emits parse_expected_token or parse_missing_block_brace; shorthand fields become identifier expressions.
// CEP:ASSUMES: each initializer value carries its field name in Expr::name_id (parser-local encoding, documented gap).
// CEP:COST: O(fields).
// CEP:EVIDENCE: struct-literal and disambiguation cases in tests/unit/parser/parser_test.cpp.
auto Parser::parse_struct_literal(Expr* path_expr) noexcept -> Expr* {
    const Token at = current_;
    Expr* literal = make_node<Expr>(NodeKind::expr_struct, at.range);
    if (literal == nullptr) {
        return nullptr;
    }
    literal->callee = path_expr;
    if (!expect(TokenKind::brace_l, DiagId::parse_missing_block_brace)) {
        return literal;
    }
    NodeListBuilder values;
    while (!at_end() && current_.kind != TokenKind::brace_r) {
        const std::uint32_t field_name = expect_identifier(DiagId::parse_expected_token);
        Expr* value = nullptr;
        if (accept(TokenKind::colon)) {
            value = parse_expression(k_prec_lowest, true);
        } else {
            value = make_node<Expr>(NodeKind::expr_ident, current_.range);
            if (value != nullptr) {
                value->name_id = field_name;
            }
        }
        if (value != nullptr) {
            value->name_id = field_name;
            static_cast<void>(values.push(*arena_, value));
        }
        if (!accept(TokenKind::comma)) {
            break;
        }
    }
    expect(TokenKind::brace_r, DiagId::parse_missing_block_brace);
    literal->args = values.finish<Expr>(*arena_);
    literal->arg_count = values.count();
    if (literal->args == nullptr && values.count() > 0U) {
        report_capacity();
    }
    return literal;
}

// CEP:ID: PARSER-236
// CEP:WHAT: Parses closures with explicit captures: `[move]? `|`` capture-params ``|`` with copy/move/ref/ref-mut modes per item, optional `-> Type`, and a block or expression body.
// CEP:WHY: TTH-002 leaves the closure grammar open (13.12 amendment in TTH-017); 0.1 fixes the Rust-style pipes with mode-prefixed explicit captures, and `move ||` grants the move-all form.
// CEP:STATUS: complete
// CEP:FAILURE: a missing closing pipe emits parse_expected_token; capture-list failures surface through parse_capture_list.
// CEP:ASSUMES: param types after `:` are parsed and discarded (no AST slot, documented gap); the body block is stored void* in Expr::body.
// CEP:COST: O(captures + body).
// CEP:EVIDENCE: closure-with-explicit-captures case in tests/unit/parser/parser_test.cpp.
auto Parser::parse_closure_expr() noexcept -> Expr* {
    if (!enter_depth()) {
        return make_error_expr();
    }
    const Token at = current_;
    Expr* expr = make_node<Expr>(NodeKind::expr_closure, at.range);
    if (expr == nullptr) {
        exit_depth();
        return nullptr;
    }
    if (accept(TokenKind::keyword_move)) {
        // `move |...|` transfers all mentioned captures; the flag rides Expr::flags.
        expr->flags |= k_closure_move_all;
    }
    if (current_.kind == TokenKind::or_or) {
        advance();
    } else if (current_.kind == TokenKind::pipe) {
        advance();
        NodeListBuilder modes;
        NodeListBuilder names;
        while (!at_end() && current_.kind != TokenKind::pipe) {
            std::uint8_t mode = 0U;
            if (accept(TokenKind::keyword_copy)) {
                mode = static_cast<std::uint8_t>(CaptureMode::copy);
            } else if (accept(TokenKind::keyword_move)) {
                mode = static_cast<std::uint8_t>(CaptureMode::move_);
            } else if (accept(TokenKind::keyword_ref)) {
                mode = static_cast<std::uint8_t>(accept(TokenKind::keyword_mut)
                    ? CaptureMode::ref_mut : CaptureMode::ref_);
            } else if (accept(TokenKind::keyword_mut)) {
                mode = static_cast<std::uint8_t>(CaptureMode::ref_mut);
            }
            const std::uint32_t name = expect_identifier(DiagId::parse_expected_token);
            if (accept(TokenKind::colon)) {
                static_cast<void>(parse_type_expr());
            }
            Attribute* mode_node = make_node<Attribute>(NodeKind::module, current_.range);
            Attribute* name_node = make_node<Attribute>(NodeKind::module, current_.range);
            if (mode_node != nullptr) {
                mode_node->name_id = mode;
                static_cast<void>(modes.push(*arena_, mode_node));
            }
            if (name_node != nullptr) {
                name_node->name_id = name;
                static_cast<void>(names.push(*arena_, name_node));
            }
            if (!accept(TokenKind::comma)) {
                break;
            }
        }
        expect(TokenKind::pipe, DiagId::parse_expected_token);
        expr->capture_count = names.count();
        expr->capture_modes = allocate_value_array<CaptureMode>(*arena_, names.count());
        expr->capture_names = allocate_value_array<std::uint32_t>(*arena_, names.count());
        Attribute** mode_nodes = modes.finish<Attribute>(*arena_);
        Attribute** name_nodes = names.finish<Attribute>(*arena_);
        if ((expr->capture_modes == nullptr || expr->capture_names == nullptr
             || mode_nodes == nullptr || name_nodes == nullptr) && names.count() > 0U) {
            report_capacity();
        }
        for (std::uint32_t index = 0U; index < expr->capture_count; ++index) {
            if (expr->capture_modes != nullptr && mode_nodes != nullptr && mode_nodes[index] != nullptr) {
                expr->capture_modes[index] = static_cast<CaptureMode>(mode_nodes[index]->name_id);
            }
            if (expr->capture_names != nullptr && name_nodes != nullptr && name_nodes[index] != nullptr) {
                expr->capture_names[index] = name_nodes[index]->name_id;
            }
        }
    }
    if (accept(TokenKind::arrow)) {
        expr->as_type = parse_type_expr();
    }
    if (current_.kind == TokenKind::brace_l) {
        expr->body = parse_block();
    } else {
        expr->rhs = parse_expression(k_prec_lowest, true);
    }
    exit_depth();
    return expr;
}

// CEP:ID: PARSER-250-parse-capture-list
// CEP:WHAT: Parses the bracket capture list `[name, move name, ref name, mut name]` used by defer and the move-all closure form.
// CEP:WHY: defer and the move-all closure form share one bracketed capture list, and the parallel mode and name arrays must be built identically for both.
// CEP:STATUS: complete
// CEP:FAILURE: a malformed item emits parse_expected_token and stops the list; counts above k_capture_list_limit stop with parse_nested_limit.
// CEP:ASSUMES: bare names capture by copy; arrays are arena-allocated parallel arrays.
// CEP:COST: O(captures).
// CEP:EVIDENCE: defer-capture case in the parser tests.
auto Parser::parse_capture_list() noexcept -> CaptureList {
    CaptureList captures{};
    if (!expect(TokenKind::bracket_l, DiagId::parse_expected_token)) {
        return captures;
    }
    IdListBuilder names;
    NodeListBuilder modes;
    while (!at_end() && current_.kind != TokenKind::bracket_r) {
        if (modes.count() >= k_capture_list_limit) {
            emit(DiagId::parse_nested_limit, current_);
            break;
        }
        std::uint8_t mode = 0U;
        if (accept(TokenKind::keyword_move)) {
            mode = static_cast<std::uint8_t>(CaptureMode::move_);
        } else if (accept(TokenKind::keyword_ref)) {
            mode = static_cast<std::uint8_t>(accept(TokenKind::keyword_mut)
                ? CaptureMode::ref_mut : CaptureMode::ref_);
        } else if (accept(TokenKind::keyword_mut)) {
            mode = static_cast<std::uint8_t>(CaptureMode::ref_mut);
        }
        const std::uint32_t name = expect_identifier(DiagId::parse_expected_token);
        Attribute* mode_node = make_node<Attribute>(NodeKind::module, current_.range);
        if (mode_node != nullptr) {
            mode_node->name_id = mode;
            static_cast<void>(modes.push(*arena_, mode_node));
        }
        static_cast<void>(names.push(*arena_, name));
        if (!accept(TokenKind::comma)) {
            break;
        }
    }
    expect(TokenKind::bracket_r, DiagId::parse_expected_token);
    const std::uint32_t count = names.count();
    captures.count = count;
    if (count == 0U) {
        return captures;
    }
    captures.names = allocate_value_array<std::uint32_t>(*arena_, count);
    captures.modes = allocate_value_array<CaptureMode>(*arena_, count);
    Attribute** mode_nodes = modes.finish<Attribute>(*arena_);
    if (captures.modes != nullptr && mode_nodes != nullptr) {
        for (std::uint32_t index = 0U; index < count; ++index) {
            captures.modes[index] = mode_nodes[index] != nullptr
                ? static_cast<CaptureMode>(mode_nodes[index]->name_id) : CaptureMode::copy;
        }
    }
    if (captures.names == nullptr || captures.modes == nullptr || mode_nodes == nullptr) {
        report_capacity();
    }
    return captures;
}
}
