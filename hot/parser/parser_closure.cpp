// CEP:FILE: hot/parser/parser_closure.cpp
// CEP:WHAT: Closure grammar of the parser: closures with explicit mode-prefixed pipe captures and the optional `move` form, the bracketed capture list shared with defer, and the parallel-array allocation helper and id list builder that back both. The primary dispatch and literals live in parser_primary.cpp.
// CEP:WHY: TTH-002 section 13.12 (amended by TTH-017) fixes the closure grammar with mode-prefixed explicit captures; isolating the capture machinery beside its closure and defer users keeps every hot translation unit under the CEP-0 line bound.
// CEP:CLASS: CEP-0
// CEP:STATUS: complete
// CEP:FAILURE: a missing closing pipe or bracket emits parse_expected_token; capture-list failures surface through parse_capture_list; counts above k_capture_list_limit stop with parse_nested_limit; arena exhaustion is reported once.
// CEP:ASSUMES: capture modes and names are arena value arrays built through file-local helpers because CEP-0 forbids std containers in hot code; the id list builder is duplicated from parser_pattern_fields.cpp beside its capture user.
// CEP:COST: O(captures + body); one arena node per element and one pair of value arrays per capture list.
// CEP:EVIDENCE: closure-with-explicit-captures and defer-capture cases of tests/unit/parser/parser_test.cpp.

#include <cstddef>
#include <cstdint>

#include "tether/parser/parser.hpp"

namespace tether::parser {

using namespace tether::ast;
using namespace tether::lexer;
using namespace tether::core;

namespace {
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

// CEP:WHAT: Arena-backed growable list of interned ids used by capture names.
// CEP:WHY: CEP-0 forbids std containers; capture name lists are variable length.
// CEP:STATUS: complete
// CEP:FAILURE: push returns false on arena exhaustion; finish returns null for an empty list.
// CEP:ASSUMES: same arena for cells and the finished array.
// CEP:COST: one 16-byte bump per push, one array per finish.
// CEP:EVIDENCE: closure and defer capture cases in tests/unit/parser/parser_test.cpp.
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
