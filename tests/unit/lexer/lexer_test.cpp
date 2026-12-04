// CEP:FILE: tests/unit/lexer/lexer_test.cpp
// CEP:WHAT: Assert-based unit and conformance tests for the Tether lexer: LEX-001 through LEX-006 plus keywords, reserved words, operators, numeric suffixes, separators, strings, chars, lifetimes, positions, interner, and capacity bounds.
// CEP:WHY: TTH-002 section 16 makes the six LEX rows mandatory conformance and the parser depends on every token shape asserted here.
// CEP:CLASS: CC
// CEP:STATUS: complete
// CEP:FAILURE: a failed assertion aborts the binary through the standard assert path; no silent substitutions exist.
// CEP:ASSUMES: single-threaded execution; each case owns a fresh Session with its own arena, interner, and sink; identifiers are ASCII-only per TTH-002.
// CEP:COST: microseconds per case; each case reserves a fixed test arena and no heap growth beyond the session vector.
// CEP:EVIDENCE: main() prints one pass line per check case and exits zero only when every assertion holds.

#include <cassert>
#include <cstddef>
#include <cstdio>
#include <span>
#include <string_view>
#include <vector>

#include "tether/core/diag_sink.hpp"
#include "tether/lexer/lexer.hpp"

#include "lexer_cases.hpp"

namespace {

constexpr std::size_t kSessionArenaBytes = 65536U;
constexpr std::size_t kSessionInternerEntries = 128U;

constexpr std::size_t kThreeSequences = 3U;

constexpr std::uint64_t kSeven = 7U;
constexpr std::uint64_t kU8Max = 255U;
constexpr std::uint64_t kU8Overflow = 256U;
constexpr std::uint64_t kI8Max = 127U;
constexpr std::uint64_t kI8Overflow = 128U;
constexpr std::uint64_t kU16Max = 65535U;
constexpr std::uint64_t kU16Overflow = 65536U;
constexpr std::uint64_t kU64Max = 18446744073709551615ULL;
constexpr std::uint64_t kU64MaxOverTen = 1844674407370955161ULL;
}

namespace tether::lexer_test {

// CEP:WHAT: prepares one test session with a fresh arena reservation and interner table.
// CEP:WHY: every case needs an isolated, deterministic memory setup matching the lexer construction contract.
// CEP:STATUS: complete
// CEP:FAILURE: the assertion fails if the interner cannot reserve inside the fixed test arena.
// CEP:ASSUMES: the session storage vector is empty or resizable before the call.
// CEP:COST: one arena reservation per session.
// CEP:EVIDENCE: used by every lexer case of this program.
auto open_session(Session& session) -> void {
    session.storage.assign(kSessionArenaBytes, std::byte{0});
    session.arena.reserve(std::span<std::byte>{session.storage.data(), session.storage.size()});
    assert(session.interner.reserve(session.arena, kSessionInternerEntries));
}

// CEP:WHAT: tokenizes one source view through a fresh Lexer and collects every token through end_of_file.
// CEP:WHY: the checks assert whole token streams, so collection must include the terminating end_of_file token.
// CEP:STATUS: complete
// CEP:FAILURE: none for callers; the loop ends at the first end_of_file token by construction.
// CEP:ASSUMES: the lexer always terminates with end_of_file for any input per its recovery contract.
// CEP:COST: one token per source token.
// CEP:EVIDENCE: used by every lexer case of this program.
auto scan(Session& session, std::string_view source) -> std::vector<Token> {
    std::vector<Token> tokens{};
    Lexer lexer(source, session.arena, session.interner, session.sink);
    while (true) {
        const Token token = lexer.next(session.arena);
        tokens.push_back(token);
        if (token.kind == TokenKind::end_of_file) { break; }
    }
    return tokens;
}

}

namespace {

using namespace tether::lexer_test;

// CEP:WHAT: proves LEX-001: a valid ASCII identifier is accepted and its text round-trips through the interner.
// CEP:WHY: identifier acceptance with stable interned text is the first mandatory conformance row (TTH-002 section 16).
// CEP:STATUS: complete
// CEP:FAILURE: the case fails if the token kind, interned text, or diagnostic count diverges from the contract.
// CEP:ASSUMES: the interner was reserved by open_session before scanning.
// CEP:COST: one identifier token.
// CEP:EVIDENCE: LEX-001 of design.md section 16.
auto check_lex001_accepts_ascii_identifier() -> void {
    Session session{};
    open_session(session);
    const std::vector<Token> tokens = scan(session, "memory_manager");
    assert(tokens.size() == kSingleTokenWithEof);
    assert(tokens[0].kind == TokenKind::identifier);
    assert(tokens[0].text_id != 0U);
    assert(session.interner.view(tokens[0].text_id) == "memory_manager");
    assert(session.sink.error_count() == 0U);
}

// CEP:WHAT: proves LEX-002: an identifier with a non-ASCII tail is rejected with lex_unicode_identifier and recovery keeps the ASCII prefix.
// CEP:WHY: Tether identifiers are ASCII-only in revision 0.1, and the rejection must name the exact rule.
// CEP:STATUS: complete
// CEP:FAILURE: the case fails if the prefix is lost, the diagnostic id differs, or no error is counted.
// CEP:ASSUMES: the two-byte sequence e-acute is valid UTF-8.
// CEP:COST: one identifier token plus one diagnostic.
// CEP:EVIDENCE: LEX-002 of design.md section 16.
auto check_lex002_rejects_unicode_identifier_tail() -> void {
    Session session{};
    open_session(session);
    const std::vector<Token> tokens = scan(session, "caf\xC3\xA9");
    assert(tokens[0].kind == TokenKind::identifier);
    assert(session.interner.view(tokens[0].text_id) == "caf");
    assert(session.sink.error_count() == 1U);
    assert(session.sink.diagnostics()[0].id == tether::core::DiagId::lex_unicode_identifier);
}

// CEP:WHAT: proves LEX-002: a source starting with valid non-ASCII bytes yields one lex_unicode_identifier per sequence and no tokens.
// CEP:WHY: any non-ASCII byte in identifier position must be rejected by name, whether it follows ASCII or starts the token.
// CEP:STATUS: complete
// CEP:FAILURE: the case fails if the sequence count of diagnostics differs or a token is produced.
// CEP:ASSUMES: the source is three valid three-byte UTF-8 sequences.
// CEP:COST: three diagnostics.
// CEP:EVIDENCE: LEX-002 of design.md section 16.
auto check_lex002_rejects_nonascii_start() -> void {
    Session session{};
    open_session(session);
    const std::vector<Token> tokens = scan(session, "\xE6\x97\xA5\xE6\x9C\xAC\xE8\xAA\x9E");
    assert(tokens.size() == 1U);
    assert(tokens[0].kind == TokenKind::end_of_file);
    assert(session.sink.error_count() == kThreeSequences);
    assert(session.sink.diagnostics()[0].id == tether::core::DiagId::lex_unicode_identifier);
}

// CEP:WHAT: proves LEX-003: nested block comments are accepted and scanning resumes at the next token.
// CEP:WHY: TTH-002 section 3.2 permits nested block comments, and the nesting depth must balance exactly.
// CEP:STATUS: complete
// CEP:FAILURE: the case fails if the integer token is missing or any diagnostic is emitted.
// CEP:ASSUMES: the comment opens twice and closes twice.
// CEP:COST: one integer token.
// CEP:EVIDENCE: LEX-003 of design.md section 16.
auto check_lex003_accepts_nested_block_comment() -> void {
    Session session{};
    open_session(session);
    const std::vector<Token> tokens = scan(session, "/* outer /* inner */ still outer */ 7_u8");
    assert(tokens.size() == kSingleTokenWithEof);
    assert(tokens[0].kind == TokenKind::integer_literal);
    assert(tokens[0].integer_value == kSeven);
    assert(session.sink.error_count() == 0U);
}

// CEP:WHAT: proves an unterminated block comment emits lex_unterminated_block_comment.
// CEP:WHY: unterminated trivia must be reported, never silently absorbed (Law 7).
// CEP:STATUS: complete
// CEP:FAILURE: the case fails if the diagnostic id or count differs.
// CEP:ASSUMES: the source contains one unbalanced comment opener.
// CEP:COST: one diagnostic.
// CEP:EVIDENCE: comment rejection coverage of tests/unit/lexer/lexer_test.cpp.
auto check_unterminated_block_comment_rejected() -> void {
    Session session{};
    open_session(session);
    const std::vector<Token> tokens = scan(session, "/* never closed");
    assert(tokens.size() == 1U);
    assert(session.sink.error_count() == 1U);
    assert(session.sink.diagnostics()[0].id == tether::core::DiagId::lex_unterminated_block_comment);
}

// CEP:WHAT: proves LEX-004: a malformed string escape emits lex_bad_escape and scanning continues.
// CEP:WHY: malformed escapes are rejected by TTH-002 section 5.6 and the rule must be named.
// CEP:STATUS: complete
// CEP:FAILURE: the case fails if the escape diagnostic is missing or the string token is not produced.
// CEP:ASSUMES: q is outside the closed escape set.
// CEP:COST: one string token plus one diagnostic.
// CEP:EVIDENCE: LEX-004 of design.md section 16.
auto check_lex004_rejects_bad_string_escape() -> void {
    Session session{};
    open_session(session);
    const std::vector<Token> tokens = scan(session, "\"bad\\qescape\"");
    assert(tokens.size() == kSingleTokenWithEof);
    assert(tokens[0].kind == TokenKind::string_literal);
    assert(session.sink.error_count() == 1U);
    assert(session.sink.diagnostics()[0].id == tether::core::DiagId::lex_bad_escape);
}

// CEP:WHAT: proves LEX-004: a malformed char escape emits lex_bad_escape.
// CEP:WHY: char and string literals share one closed escape set and one diagnostic rule.
// CEP:STATUS: complete
// CEP:FAILURE: the case fails if the escape diagnostic is missing or the char token is not produced.
// CEP:ASSUMES: q is outside the closed escape set.
// CEP:COST: one char token plus one diagnostic.
// CEP:EVIDENCE: LEX-004 of design.md section 16.
auto check_lex004_rejects_bad_char_escape() -> void {
    Session session{};
    open_session(session);
    const std::vector<Token> tokens = scan(session, "'\\q'");
    assert(tokens.size() == kSingleTokenWithEof);
    assert(tokens[0].kind == TokenKind::char_literal);
    assert(session.sink.error_count() == 1U);
    assert(session.sink.diagnostics()[0].id == tether::core::DiagId::lex_bad_escape);
}

// CEP:WHAT: proves LEX-005: a decimal integer without a suffix emits lex_unsuffixed_integer.
// CEP:WHY: Tether prohibits untyped numeric literals, so the missing suffix is a named rejection.
// CEP:STATUS: complete
// CEP:FAILURE: the case fails if the diagnostic id or count differs.
// CEP:ASSUMES: the literal carries no underscore suffix.
// CEP:COST: one integer token plus one diagnostic.
// CEP:EVIDENCE: LEX-005 of design.md section 16.
auto check_lex005_rejects_unsuffixed_integer() -> void {
    Session session{};
    open_session(session);
    const std::vector<Token> tokens = scan(session, "42");
    assert(tokens.size() == kSingleTokenWithEof);
    assert(tokens[0].kind == TokenKind::integer_literal);
    assert(tokens[0].suffix == LiteralSuffix::none);
    assert(session.sink.error_count() == 1U);
    assert(session.sink.diagnostics()[0].id == tether::core::DiagId::lex_unsuffixed_integer);
}

// CEP:WHAT: proves LEX-005: unsuffixed hexadecimal integers and unsuffixed floats are rejected with the same rule.
// CEP:WHY: the no-untyped-literal policy covers every numeric base and the floating form alike.
// CEP:STATUS: complete
// CEP:FAILURE: the case fails if either scan misses its diagnostic or the float shape is lost.
// CEP:ASSUMES: both scans run against the same sink so counts accumulate.
// CEP:COST: two tokens plus two diagnostics.
// CEP:EVIDENCE: LEX-005 of design.md section 16.
auto check_lex005_rejects_unsuffixed_hex_and_float() -> void {
    Session session{};
    open_session(session);
    const std::vector<Token> hex_tokens = scan(session, "0x1F");
    assert(session.sink.error_count() == 1U);
    assert(session.sink.diagnostics()[0].id == tether::core::DiagId::lex_unsuffixed_integer);
    const std::vector<Token> float_tokens = scan(session, "1.5");
    assert(session.sink.error_count() == kTwoErrors);
    assert(session.sink.diagnostics()[1].id == tether::core::DiagId::lex_unsuffixed_integer);
    assert(float_tokens[0].kind == TokenKind::float_literal);
}

// CEP:WHAT: proves LEX-006: an integer beyond its suffix range emits lex_integer_overflow.
// CEP:WHY: out-of-range literals are mandatory rejections and the token still carries its value and suffix.
// CEP:STATUS: complete
// CEP:FAILURE: the case fails if the overflow diagnostic is missing or the recorded value or suffix drifts.
// CEP:ASSUMES: 256 is the first value outside the unsigned 8-bit range.
// CEP:COST: one integer token plus one diagnostic.
// CEP:EVIDENCE: LEX-006 of design.md section 16.
auto check_lex006_rejects_out_of_range_integer() -> void {
    Session session{};
    open_session(session);
    const std::vector<Token> tokens = scan(session, "256_u8");
    assert(tokens.size() == kSingleTokenWithEof);
    assert(tokens[0].kind == TokenKind::integer_literal);
    assert(tokens[0].suffix == LiteralSuffix::u8);
    assert(tokens[0].integer_value == kU8Overflow);
    assert(session.sink.error_count() == 1U);
    assert(session.sink.diagnostics()[0].id == tether::core::DiagId::lex_integer_overflow);
}

// CEP:WHAT: proves the u8 and u64 maximum values are accepted exactly.
// CEP:WHY: the overflow boundary must accept 255_u8 and the 20-digit u64 maximum without spurious diagnostics.
// CEP:STATUS: complete
// CEP:FAILURE: the case fails if either boundary value is misparsed or any diagnostic fires.
// CEP:ASSUMES: k_max_integer_digits is 20 so the u64 maximum fits the digit budget.
// CEP:COST: two integer tokens.
// CEP:EVIDENCE: suffix overflow boundary coverage of tests/unit/lexer/lexer_test.cpp.
auto check_u8_and_u64_boundaries_accepted() -> void {
    Session session{};
    open_session(session);
    const std::vector<Token> tokens = scan(session, "255_u8 18446744073709551615_u64");
    assert(tokens.size() == kTwoTokensWithEof);
    assert(tokens[0].integer_value == kU8Max);
    assert(tokens[1].integer_value == kU64Max);
    assert(session.sink.error_count() == 0U);
}

// CEP:WHAT: proves the first values beyond the u8 and u64 ranges are both rejected as overflow.
// CEP:WHY: the overflow boundary must reject 256_u8 and the 20-digit u64 overshoot with named diagnostics.
// CEP:STATUS: complete
// CEP:FAILURE: the case fails if either diagnostic is missing or the truncated accumulator drifts.
// CEP:ASSUMES: the u64 overshoot stops accumulating at the floor of the maximum divided by ten.
// CEP:COST: two integer tokens plus two diagnostics.
// CEP:EVIDENCE: suffix overflow boundary coverage of tests/unit/lexer/lexer_test.cpp.
auto check_u8_and_u64_overflow_rejected() -> void {
    Session session{};
    open_session(session);
    const std::vector<Token> tokens = scan(session, "256_u8 18446744073709551616_u64");
    assert(tokens.size() == kTwoTokensWithEof);
    assert(tokens[0].integer_value == kU8Overflow);
    assert(tokens[1].integer_value == kU64MaxOverTen);
    assert(session.sink.error_count() == kTwoErrors);
    assert(session.sink.diagnostics()[0].id == tether::core::DiagId::lex_integer_overflow);
    assert(session.sink.diagnostics()[1].id == tether::core::DiagId::lex_integer_overflow);
}

// CEP:WHAT: proves signed suffix boundaries: 127_i8 is accepted and 128_i8 is rejected.
// CEP:WHY: signed suffixes check against the positive maximum because negation is an operator, not part of the literal.
// CEP:STATUS: complete
// CEP:FAILURE: the case fails if the boundary is misjudged in either direction.
// CEP:ASSUMES: the i8 positive maximum is 127.
// CEP:COST: two integer tokens plus one diagnostic.
// CEP:EVIDENCE: signed-boundary coverage of tests/unit/lexer/lexer_test.cpp.
auto check_signed_boundary_overflow() -> void {
    Session session{};
    open_session(session);
    const std::vector<Token> tokens = scan(session, "127_i8 128_i8");
    assert(tokens.size() == kTwoTokensWithEof);
    assert(tokens[0].integer_value == kI8Max);
    assert(tokens[1].integer_value == kI8Overflow);
    assert(session.sink.error_count() == 1U);
    assert(session.sink.diagnostics()[0].id == tether::core::DiagId::lex_integer_overflow);
}

// CEP:WHAT: proves the u16 boundary: 65535_u16 is accepted and 65536_u16 is rejected.
// CEP:WHY: every suffix width must enforce its own range, not only the eight- and sixty-four-bit forms.
// CEP:STATUS: complete
// CEP:FAILURE: the case fails if either boundary is misjudged.
// CEP:ASSUMES: the u16 maximum is 65535.
// CEP:COST: two integer tokens plus one diagnostic.
// CEP:EVIDENCE: suffix width coverage of tests/unit/lexer/lexer_test.cpp.
auto check_u16_boundary_overflow() -> void {
    Session session{};
    open_session(session);
    const std::vector<Token> tokens = scan(session, "65535_u16 65536_u16");
    assert(tokens.size() == kTwoTokensWithEof);
    assert(tokens[0].integer_value == kU16Max);
    assert(tokens[1].integer_value == kU16Overflow);
    assert(session.sink.error_count() == 1U);
    assert(session.sink.diagnostics()[0].id == tether::core::DiagId::lex_integer_overflow);
}

struct CheckCase {
    const char* name;
    void (*run)();
};

constexpr CheckCase kCheckCases[] = {
    {"lex001_ascii_identifier", check_lex001_accepts_ascii_identifier},
    {"lex002_unicode_tail", check_lex002_rejects_unicode_identifier_tail},
    {"lex002_nonascii_start", check_lex002_rejects_nonascii_start},
    {"lex003_nested_block_comment", check_lex003_accepts_nested_block_comment},
    {"unterminated_block_comment", check_unterminated_block_comment_rejected},
    {"lex004_bad_string_escape", check_lex004_rejects_bad_string_escape},
    {"lex004_bad_char_escape", check_lex004_rejects_bad_char_escape},
    {"lex005_unsuffixed_integer", check_lex005_rejects_unsuffixed_integer},
    {"lex005_unsuffixed_hex_and_float", check_lex005_rejects_unsuffixed_hex_and_float},
    {"lex006_out_of_range_integer", check_lex006_rejects_out_of_range_integer},
    {"u8_u64_boundaries_accepted", check_u8_and_u64_boundaries_accepted},
    {"u8_u64_overflow_rejected", check_u8_and_u64_overflow_rejected},
    {"signed_boundary_overflow", check_signed_boundary_overflow},
    {"u16_boundary_overflow", check_u16_boundary_overflow},
    {"base_prefixes", check_base_prefixes},
    {"suffix_fields_on_tokens", check_suffix_fields_on_tokens},
    {"digit_separators_accepted", check_digit_separators_accepted},
    {"misplaced_separators_rejected", check_misplaced_separators_rejected},
    {"trailing_identifier_text_rejected", check_trailing_identifier_text_rejected},
    {"float_suffix_forms", check_float_suffix_forms},
    {"float_exponent_forms", check_float_exponent_forms},
    {"float_with_integer_suffix_rejected", check_float_with_integer_suffix_rejected},
    {"fraction_digit_overflow", check_fraction_digit_overflow},
    {"string_escapes_decode", check_string_escapes_decode},
    {"string_plain_and_utf8", check_string_plain_and_utf8},
    {"unterminated_string_rejected", check_unterminated_string_rejected},
    {"bad_hex_escape_rejected", check_bad_hex_escape_rejected},
    {"overlong_string_reports_capacity", check_overlong_string_reports_capacity},
    {"char_literal_forms", check_char_literal_forms},
    {"char_literal_multibyte_scalar", check_char_literal_multibyte_scalar},
    {"char_literal_rejects_multi_and_empty", check_char_literal_rejects_multi_and_empty},
    {"lifetime_quotes", check_lifetime_quotes},
    {"keyword_table_tokens", check_keyword_table_tokens},
    {"reserved_keywords_all_rejected", check_reserved_keywords_all_rejected},
    {"operator_table_tokens", check_operator_table_tokens},
    {"operator_longest_match_in_context", check_operator_longest_match_in_context},
    {"boolean_and_null_literals", check_boolean_and_null_literals},
    {"column_tracking_within_line", check_column_tracking_within_line},
    {"unknown_character_rejected", check_unknown_character_rejected},
    {"line_comments_and_crlf", check_line_comments_and_crlf},
    {"token_positions_and_ranges", check_token_positions_and_ranges},
    {"lexer_cursor_and_error_api", check_lexer_cursor_and_error_api},
    {"identifier_limit_reports_capacity", check_identifier_limit_reports_capacity},
    {"suffix_classification_helpers", check_suffix_classification_helpers},
    {"interner_uniqueness", check_interner_uniqueness},
    {"interner_view_roundtrip", check_interner_view_roundtrip},
    {"interner_exhaustion", check_interner_exhaustion},
    {"interner_reserve_rejects_bad_capacity", check_interner_reserve_rejects_bad_capacity},
    {"lexer_reports_interner_exhaustion", check_lexer_reports_interner_exhaustion},
};

}

// CEP:WHAT: runs every lexer case in table order and prints one pass line per case plus the total.
// CEP:WHY: the evidence contract is the printed pass count in deterministic table order.
// CEP:STATUS: complete
// CEP:FAILURE: a failed assertion inside a case aborts the program before the summary line prints.
// CEP:ASSUMES: kCheckCases lists every case function of this program exactly once.
// CEP:COST: one printf per case.
// CEP:EVIDENCE: the "passed 49 lexer cases" summary line of this binary.
auto main() -> int {
    for (const CheckCase& entry : kCheckCases) {
        entry.run();
        std::printf("pass %s\n", entry.name);
    }
    std::printf("passed %zu lexer cases\n", sizeof(kCheckCases) / sizeof(kCheckCases[0]));
    return 0;
}
