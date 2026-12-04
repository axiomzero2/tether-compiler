// CEP:FILE: tests/unit/lexer/lexer_cases.hpp
// CEP:WHAT: Session fixture and declarations of the case functions that live in lexer_cases.cpp.
// CEP:WHY: The driver keeps the table; case bodies live in the companion translation unit.
// CEP:CLASS: CC
// CEP:STATUS: complete
// CEP:FAILURE: include-only header; the paired cpp carries the assert path of every case.
// CEP:ASSUMES: included once per translation unit; cases call the driver session helpers.
// CEP:COST: microseconds per case; each case reserves a fixed test arena.
// CEP:EVIDENCE: each case declaration below is defined in the paired lexer_cases.cpp file.

#pragma once

#include <cstddef>
#include <string_view>
#include <vector>

#include "tether/core/arena.hpp"
#include "tether/core/diag_sink.hpp"
#include "tether/lexer/lexer.hpp"

namespace tether::lexer_test {

using Token = tether::lexer::Token;
using TokenKind = tether::lexer::TokenKind;
using LiteralSuffix = tether::lexer::LiteralSuffix;
using Lexer = tether::lexer::Lexer;
using Interner = tether::lexer::Interner;

// Shared token and error counts used by both lexer test files.
inline constexpr std::size_t kSingleTokenWithEof = 2U;
inline constexpr std::size_t kTwoTokensWithEof = 3U;
inline constexpr std::size_t kTwoErrors = 2U;

// Session fixture shared by the driver helpers and every case definition.
struct Session {
    std::vector<std::byte> storage{};
    tether::core::BumpArena arena{};
    Interner interner{};
    tether::core::CountingSink sink{};
};

// Session and scan helpers: declared here, defined in the driver lexer_test.cpp.
auto open_session(Session& session) -> void;
auto scan(Session& session, std::string_view source) -> std::vector<Token>;

// Case functions defined in lexer_cases.cpp and referenced by the driver table.
auto check_base_prefixes() -> void;
auto check_suffix_fields_on_tokens() -> void;
auto check_digit_separators_accepted() -> void;
auto check_misplaced_separators_rejected() -> void;
auto check_trailing_identifier_text_rejected() -> void;
auto check_float_suffix_forms() -> void;
auto check_float_exponent_forms() -> void;
auto check_float_with_integer_suffix_rejected() -> void;
auto check_fraction_digit_overflow() -> void;
auto check_string_escapes_decode() -> void;
auto check_string_plain_and_utf8() -> void;
auto check_unterminated_string_rejected() -> void;
auto check_bad_hex_escape_rejected() -> void;
auto check_overlong_string_reports_capacity() -> void;
auto check_char_literal_forms() -> void;
auto check_char_literal_multibyte_scalar() -> void;
auto check_char_literal_rejects_multi_and_empty() -> void;
auto check_lifetime_quotes() -> void;
auto check_keyword_table_tokens() -> void;
auto check_reserved_keywords_all_rejected() -> void;
auto check_operator_table_tokens() -> void;
auto check_operator_longest_match_in_context() -> void;
auto check_column_tracking_within_line() -> void;
auto check_boolean_and_null_literals() -> void;
auto check_unknown_character_rejected() -> void;
auto check_line_comments_and_crlf() -> void;
auto check_token_positions_and_ranges() -> void;
auto check_lexer_cursor_and_error_api() -> void;
auto check_identifier_limit_reports_capacity() -> void;
auto check_suffix_classification_helpers() -> void;
auto check_interner_uniqueness() -> void;
auto check_interner_view_roundtrip() -> void;
auto check_interner_exhaustion() -> void;
auto check_interner_reserve_rejects_bad_capacity() -> void;
auto check_lexer_reports_interner_exhaustion() -> void;
}  // namespace tether::lexer_test
