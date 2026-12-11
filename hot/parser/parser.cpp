// CEP:FILE: hot/parser/parser.cpp
// CEP:FILE-PARTNER: hot/parser/parser_decls.cpp, hot/parser/parser_decls_items.cpp, hot/parser/parser_decls_types.cpp, hot/parser/parser_decls_fns.cpp, hot/parser/parser_diag.cpp
// CEP:WHAT: Parser core: the arena-backed list builder, construction with interner seeding, the compilation-unit driver, and the token plumbing (advance, peek, accept, expect, the split '>>' recovery, and the end-of-stream test). Diagnostics, bounds, recovery, and error slots live in parser_diag.cpp.
// CEP:WHY: TTH-002 section 15 and TTH-017 section 16 require deterministic bounded recursive descent with explicit invalid marking; the single-token cursor with one lookahead slot is the deterministic core every grammar unit builds on.
// CEP:CLASS: CEP-0
// CEP:STATUS: complete
// CEP:FAILURE: every malformed form emits a parse_* diagnostic and yields an explicitly invalid node (expr_error / type_error / null slot); arena exhaustion emits driver_capacity_exceeded once; depth beyond k_max_parse_depth emits parse_depth_exceeded.
// CEP:ASSUMES: the interner returns nonzero ids; the caller reserved the arena before construction; the lexer is built over the same source view; the declaration, statement, and expression grammars are Parser members defined in sibling units.
// CEP:COST: O(tokens) time; O(depth) stack bounded by k_max_parse_depth; one arena bump per AST node and per list cell.
// CEP:EVIDENCE: tests/unit/parser/parser_test.cpp covers PAR-001 through PAR-010, precedence chains, recovery, and the depth bound.

#include <cstdint>

#include "tether/parser/parser.hpp"

namespace tether::parser {

using namespace tether::ast;
using namespace tether::lexer;
using namespace tether::core;

// Defined in hot/parser/parser_decls.cpp; seeds the names.hpp canonical
// vocabulary into the parser-owned interner before the first token is read.
auto parser_seed_vocabulary(tether::lexer::Interner& interner, tether::core::BumpArena& arena) noexcept -> void;

// CEP:ID: PARSER-302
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

// CEP:WHAT: Constructs the parser: reserves the interner, seeds the canonical vocabulary, and primes the first token.
// CEP:WHY: The parser owns its interner so declaration ids are stable across the whole pipeline; reservation up front keeps lexing allocation-free (CEP-0 hot-path rules).
// CEP:STATUS: complete
// CEP:FAILURE: a failed interner reservation reports driver_capacity_exceeded once through report_capacity and parsing continues over whatever capacity remains.
// CEP:ASSUMES: the arena outlives the parser and was reserved by the caller; the sink outlives the parse.
// CEP:COST: one interner reservation plus the fixed seeding scan; O(1) lexer setup.
// CEP:EVIDENCE: every parser test constructs through this path; the interner-id assertions of parser_test depend on the seeding order.
Parser::Parser(std::string_view source, tether::core::BumpArena& arena,
               tether::core::DiagSink& sink) noexcept
    : Parser(source, arena, sink, 0U, nullptr) {}

// CEP:WHAT: Multi-file construction: stamps TTH-002 section 3.3 file identity into every token position and optionally shares the program-wide interner.
// CEP:WHY: Multi-file programs lex each file with its own lexer over one shared identifier space so name ids and module-path ids stay comparable across files (TTH-002 section 2.3).
// CEP:STATUS: complete
// CEP:FAILURE: identical to the single-file constructor; an external interner must already be reserved, which the driver guarantees.
// CEP:ASSUMES: an external interner was reserved exactly once by the first parser of the program; seeding is idempotent because intern returns the existing id for equal text.
// CEP:COST: one interner reservation for the owning constructor; the fixed seeding scan per parser.
// CEP:EVIDENCE: tests/unit/sema/multifile_test.cpp shares one interner across two parsers.
Parser::Parser(std::string_view source, tether::core::BumpArena& arena,
               tether::core::DiagSink& sink, const std::uint32_t file_id,
               tether::lexer::Interner* external_interner) noexcept
    : arena_(&arena), sink_(&sink), source_(source), interner_(),
      lexer_(source, arena, external_interner != nullptr ? *external_interner : interner_, sink, file_id) {
    tether::lexer::Interner& active = external_interner != nullptr ? *external_interner : interner_;
    if (external_interner == nullptr && !active.reserve(arena, tether::core::k_max_interner_entries)) {
        report_capacity();
    }
    parser_seed_vocabulary(active, arena);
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
    // TTH-002 section 13.2: the compilation unit is [module_declaration],
    // { import_declaration }, { top_level_declaration } in that fixed order.
    if (current_.kind == TokenKind::keyword_module) {
        const Token header = current_;
        advance();
        module->module_range = header.range;
        module->module_path_id = parse_path_id();
        expect(TokenKind::semicolon, DiagId::parse_missing_semicolon);
    }
    NodeListBuilder imports;
    while (current_.kind == TokenKind::keyword_import && !arena_exhausted_) {
        Node* import = parse_import_decl();
        if (import != nullptr) {
            if (!imports.push(*arena_, import)) {
                report_capacity();
            }
        } else if (!at_end()) {
            emit(DiagId::parse_expected_token, current_);
            skip_to_recovery_point();
        }
    }
    NodeListBuilder items;
    while (!at_end()) {
        if (arena_exhausted_) {
            break;
        }
        if (current_.kind == TokenKind::keyword_module) {
            emit(DiagId::parse_module_not_first, current_);
            skip_to_recovery_point();
            continue;
        }
        if (current_.kind == TokenKind::keyword_import) {
            emit(DiagId::parse_import_not_first, current_);
            skip_to_recovery_point();
            continue;
        }
        AttributeList attributes = parse_attributes();
        std::uint32_t visibility = k_visibility_private;
        if (current_.kind == TokenKind::keyword_pub) {
            visibility = parse_visibility();
        }
        if (current_.kind == TokenKind::at_sign) {
            emit(DiagId::parse_invalid_attribute, current_);
            skip_to_recovery_point();
            continue;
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
    module->imports = imports.finish<UseDecl>(*arena_);
    if (module->imports == nullptr && imports.count() > 0) {
        report_capacity();
    }
    module->import_count = imports.count();
    module->has_errors = errors_ > 0;
    return module;
}

// CEP:ID: PARSER-101
// CEP:WHAT: Parses one import declaration of the compilation-unit header (TTH-002 section 13.2).
// CEP:WHY: imports share the use-decl grammar (one joined module path, wildcard rejected); routing through parse_use_decl keeps one byte-exact definition of that grammar.
// CEP:STATUS: complete
// CEP:FAILURE: a malformed path emits parse_expected_token, a wildcard emits parse_reserved_construct, a missing semicolon emits parse_missing_semicolon.
// CEP:ASSUMES: current_ is the import keyword; attributes and visibility do not apply to the unit header.
// CEP:COST: one interner insertion per path join.
// CEP:EVIDENCE: module and import cases of tests/unit/parser/parser_cases.cpp.
auto Parser::parse_import_decl() noexcept -> tether::ast::Node* {
    return parse_use_decl(AttributeList{}, k_visibility_private);
}

// CEP:ID: PARSER-303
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

// CEP:ID: PARSER-304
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

}

// CEP:ID: PARSER-090
