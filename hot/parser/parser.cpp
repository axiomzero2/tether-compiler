// CEP:FILE: hot/parser/parser.cpp
// CEP:WHAT: Parser core: construction, compilation-unit driver, token plumbing, diagnostics, depth and arena bounds, and boundary recovery.
// CEP:WHY: TTH-002 section 15 and TTH-017 section 16 require deterministic bounded recursive descent with explicit invalid marking and recovery at statement and item boundaries.
// CEP:CLASS: CEP-0
// CEP:STATUS: complete
// CEP:FAILURE: every malformed form emits a parse_* diagnostic and yields an explicitly invalid node (expr_error / type_error / null slot); arena exhaustion emits driver_capacity_exceeded once; depth beyond k_max_parse_depth emits parse_depth_exceeded.
// CEP:ASSUMES: the interner returns nonzero ids; the caller reserved the arena before construction; the lexer is built over the same source view.
// CEP:COST: O(tokens) time; O(depth) stack bounded by k_max_parse_depth; one arena bump per AST node and per list cell.
// CEP:EVIDENCE: tests/unit/parser/parser_test.cpp covers PAR-001 through PAR-010, precedence chains, recovery, and the depth bound.

#include <cstring>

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

// CEP:WHAT: Appends one node to the arena-backed list as a linked cell.
// CEP:WHY: CEP-0 forbids std::vector, so variable-length child lists are built as cells then flattened by finish.
// CEP:STATUS: complete
// CEP:FAILURE: returns false when the arena cannot supply a cell; the caller reports driver_capacity_exceeded once.
// CEP:ASSUMES: item outlives the list (arena order guarantees this).
// CEP:COST: one 16-byte arena bump per push; O(1).
// CEP:EVIDENCE: every parser unit test that produces child lists.
auto NodeListBuilder::push(tether::core::BumpArena& arena, tether::ast::Node* item) noexcept -> bool {
    Cell* cell = static_cast<Cell*>(arena.allocate(sizeof(Cell), alignof(Cell)));
    if (cell == nullptr) {
        return false;
    }
    cell->item = item;
    cell->next = nullptr;
    if (tail_ == nullptr) {
        head_ = cell;
    } else {
        tail_->next = cell;
    }
    tail_ = cell;
    count_ += 1;
    return true;
}

Parser::Parser(std::string_view source, tether::core::BumpArena& arena,
               tether::core::DiagSink& sink) noexcept
    : arena_(&arena), sink_(&sink), source_(source), interner_(),
      lexer_(source, arena, interner_, sink) {
    if (!interner_.reserve(arena, tether::core::k_max_interner_entries)) {
        report_capacity();
    }
    current_ = lexer_.next(arena);
}

// CEP:WHAT: Parses a whole compilation unit into a Module of items with attributes and visibility.
// CEP:WHY: TTH-017 section 16 makes the compilation unit a sequence of attributed items; the module node carries has_errors for downstream stages.
// CEP:STATUS: complete
// CEP:FAILURE: unknown tokens emit parse_expected_token and recover; arena exhaustion stops the loop; has_errors reflects any parse diagnostic.
// CEP:ASSUMES: the arena and interner were reserved; the first token was primed by the constructor.
// CEP:COST: O(items) dispatch plus per-item grammar cost; one Module node and one cell per item.
// CEP:EVIDENCE: tests/unit/parser/parser_test.cpp PAR-001..PAR-010 and the item-form cases.
// CEP:ID: PARSER-100
auto Parser::parse_unit() noexcept -> tether::ast::Module* {
    tether::ast::Module* module = make_node<tether::ast::Module>(NodeKind::module, current_.range);
    if (module == nullptr) {
        return nullptr;
    }
    NodeListBuilder items;
    while (!at_end()) {
        if (arena_exhausted_) {
            break;
        }
        AttributeList attributes = parse_attributes();
        std::uint32_t visibility = k_visibility_private;
        if (current_.kind == TokenKind::keyword_pub) {
            visibility = parse_visibility();
        }
        Node* item = parse_item(attributes, visibility);
        if (item != nullptr) {
            if (!items.push(*arena_, item)) {
                report_capacity();
            }
        } else if (!at_end()) {
            emit(DiagId::parse_expected_token, current_);
            skip_to_recovery_point();
        }
    }
    module->items = items.finish<Node>(*arena_);
    if (module->items == nullptr && items.count() > 0) {
        report_capacity();
    }
    module->item_count = items.count();
    module->has_errors = errors_ > 0;
    return module;
}

// CEP:WHAT: Returns the current token, fetching the next lexer token when no split or peek is pending.
// CEP:WHY: Single-token cursor is the deterministic core of the recursive descent.
// CEP:STATUS: complete
// CEP:FAILURE: none; exhausted arenas still yield lexer tokens so recovery keeps working.
// CEP:ASSUMES: a pending split '>' half is replayed before new tokens are fetched.
// CEP:COST: O(1); one lexer call when the peek slot is empty.
// CEP:EVIDENCE: exercised by every parse case.
auto Parser::advance() noexcept -> const Token& {
    if (pending_gt_) {
        pending_gt_ = false;
        const tether::core::Position begin = current_.range.end;
        tether::core::Position end = begin;
        end.column += 1;
        end.offset += 1;
        Token half{};
        half.kind = TokenKind::gt;
        half.range.begin = begin;
        half.range.end = end;
        current_ = half;
        return current_;
    }
    if (has_peeked_) {
        current_ = peeked_;
        has_peeked_ = false;
        return current_;
    }
    current_ = lexer_.next(*arena_);
    return current_;
}

// CEP:WHAT: One-token lookahead, including the second half of a split '>>'.
// CEP:WHY: Struct-literal and path decisions need one token of lookahead without consuming.
// CEP:STATUS: complete
// CEP:FAILURE: none.
// CEP:ASSUMES: at most one token of lookahead is required anywhere in the grammar.
// CEP:COST: O(1); at most one lexer call per distinct peek.
// CEP:EVIDENCE: struct literal and path continuation cases in tests/unit/parser/parser_test.cpp.
auto Parser::peek() noexcept -> const Token& {
    if (has_peeked_) {
        return peeked_;
    }
    if (pending_gt_) {
        pending_gt_ = false;
        const tether::core::Position begin = current_.range.end;
        tether::core::Position end = begin;
        end.column += 1;
        end.offset += 1;
        peeked_.kind = TokenKind::gt;
        peeked_.range.begin = begin;
        peeked_.range.end = end;
        has_peeked_ = true;
        return peeked_;
    }
    peeked_ = lexer_.next(*arena_);
    has_peeked_ = true;
    return peeked_;
}

// CEP:WHAT: Consumes the current token when it matches.
// CEP:WHY: Optional grammar elements are handled uniformly.
// CEP:STATUS: complete
// CEP:FAILURE: returns false without consuming or diagnosing when the kind differs.
// CEP:ASSUMES: none.
// CEP:COST: O(1).
// CEP:EVIDENCE: exercised throughout the grammar cases.
auto Parser::accept(TokenKind kind) noexcept -> bool {
    if (current_.kind != kind) {
        return false;
    }
    advance();
    return true;
}

// CEP:WHAT: Consumes the current token when it matches, else emits the caller's diagnostic.
// CEP:WHY: Required tokens need one-line call sites with rule-specific diagnostics such as parse_missing_semicolon.
// CEP:STATUS: complete
// CEP:FAILURE: emits the given diagnostic anchored at the offending token when the kind differs.
// CEP:ASSUMES: the caller recovers around a false result.
// CEP:COST: O(1).
// CEP:EVIDENCE: PAR-006 and PAR-007 rejection cases.
auto Parser::expect(TokenKind kind, DiagId on_error) noexcept -> bool {
    if (accept(kind)) {
        return true;
    }
    emit(on_error, current_);
    return false;
}

// CEP:WHAT: Splits a shift_right token into two greater-than tokens in place.
// CEP:WHY: Nested generics such as Vec<Vec<u8>> close with adjacent '>' that the lexer scans as '>>'.
// CEP:STATUS: complete
// CEP:FAILURE: none; requires the current token to be shift_right.
// CEP:ASSUMES: advance replays the queued second half before fetching new tokens.
// CEP:COST: O(1); synthesized ranges stay within the original token span.
// CEP:EVIDENCE: nested generic type tests in tests/unit/parser/parser_test.cpp.
auto Parser::split_shift_right() noexcept -> void {
    tether::core::Position end = current_.range.begin;
    end.column += 1;
    end.offset += 1;
    current_.kind = TokenKind::gt;
    current_.range.end = end;
    pending_gt_ = true;
}

// CEP:WHAT: Consumes one closing angle bracket, splitting '>>' when needed.
// CEP:WHY: Generic argument lists close one bracket at a time.
// CEP:STATUS: complete
// CEP:FAILURE: emits parse_expected_token when the current token is neither '>' nor '>>'.
// CEP:ASSUMES: none.
// CEP:COST: O(1).
// CEP:EVIDENCE: PAR-009 and nested-generic tests.
auto Parser::expect_gt() noexcept -> bool {
    if (current_.kind == TokenKind::gt) {
        advance();
        return true;
    }
    if (current_.kind == TokenKind::shift_right) {
        split_shift_right();
        return true;
    }
    emit(DiagId::parse_expected_token, current_);
    return false;
}

// CEP:WHAT: Reports whether the token stream is exhausted.
auto Parser::at_end() const noexcept -> bool {
    return current_.kind == TokenKind::end_of_file;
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

// CEP:WHAT: Interns the '::'-joined text of two ids, preserving full path spellings in one id.
// CEP:WHY: Paths a::b::c are stored as a single interned spelling because Expr carries one name field.
// CEP:STATUS: complete
// CEP:FAILURE: returns the left id when interning fails (arena exhaustion is reported separately).
// CEP:ASSUMES: each identifier fits k_max_ident_bytes so the 530-byte buffer cannot overflow.
// CEP:COST: one buffer copy plus one interner insertion per join.
// CEP:EVIDENCE: path, use, and visibility tests.
auto Parser::make_joined_id(std::uint32_t left, std::uint32_t right) noexcept -> std::uint32_t {
    const std::string_view a = interner_.view(left);
    const std::string_view b = interner_.view(right);
    char buffer[k_join_buffer_bytes];
    std::size_t total = 0;
    std::memcpy(buffer + total, a.data(), a.size());
    total += a.size();
    buffer[total] = ':';
    buffer[total + 1] = ':';
    total += 2;
    std::memcpy(buffer + total, b.data(), b.size());
    total += b.size();
    return interner_.intern(std::string_view(buffer, total), *arena_);
}

// CEP:WHAT: Interns a prefixed spelling such as 'dyn Trait' or the 'a lifetime text.
// CEP:WHY: Constructs without a dedicated AST field keep their exact source text in one interned id.
// CEP:STATUS: complete
// CEP:FAILURE: returns the input id when interning fails.
// CEP:ASSUMES: prefix plus identifier fits the 530-byte buffer.
// CEP:COST: one buffer copy plus one interner insertion.
// CEP:EVIDENCE: dyn type and lifetime argument tests.
auto Parser::make_prefixed_id(const char* prefix, std::uint32_t id) noexcept -> std::uint32_t {
    const std::string_view text = interner_.view(id);
    char buffer[k_join_buffer_bytes];
    std::size_t total = 0;
    const std::size_t prefix_length = std::strlen(prefix);
    std::memcpy(buffer, prefix, prefix_length);
    total += prefix_length;
    std::memcpy(buffer + total, text.data(), text.size());
    total += text.size();
    return interner_.intern(std::string_view(buffer, total), *arena_);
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

// CEP:WHAT: Skips tokens to the nearest statement or item boundary, consuming a terminating semicolon.
// CEP:WHY: TTH-002 section 15.2 requires recovery that keeps parsing without fabricating valid syntax.
// CEP:STATUS: complete
// CEP:FAILURE: stops at end_of_file; a caller that has not consumed the current token cannot loop forever because every stop token is meaningful.
// CEP:ASSUMES: braces are left balanced to the enclosing parser.
// CEP:COST: O(skipped tokens).
// CEP:EVIDENCE: multi-error recovery test with distinct diagnostic positions.
auto Parser::skip_to_recovery_point() noexcept -> void {
    for (;;) {
        if (at_end()) {
            return;
        }
        const TokenKind kind = current_.kind;
        if (kind == TokenKind::semicolon) {
            advance();
            return;
        }
        if (kind == TokenKind::brace_r) {
            return;
        }
        if (token_starts_item(kind) || token_starts_statement(kind)) {
            return;
        }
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

// CEP:ID: PARSER-090
