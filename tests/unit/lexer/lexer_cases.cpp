// CEP:FILE: tests/unit/lexer/lexer_cases.cpp
// CEP:WHAT: Definitions of the extended lexer cases moved out of the lexer test driver.
// CEP:WHY: Keeps both lexer test files under the atomic line limit with one binary and table.
// CEP:CLASS: CC
// CEP:STATUS: complete
// CEP:FAILURE: a failed assertion aborts the binary through the standard assert path.
// CEP:ASSUMES: single-threaded execution; each case owns a fresh session with its own arena.
// CEP:COST: microseconds per case; each case reserves a fixed test arena.
// CEP:EVIDENCE: every case defined here appears exactly once in the driver kCheckCases table.

#include <cassert>
#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "tether/core/diag_sink.hpp"
#include "tether/core/limits.hpp"
#include "tether/lexer/lexer.hpp"

#include "lexer_cases.hpp"

namespace tether::lexer_test {
namespace {

constexpr std::size_t kTinyArenaBytes = 4096U;
constexpr std::size_t kTinyInternerCapacity = 2U;

constexpr std::size_t kIndexThird = 2U;
constexpr std::size_t kIndexFourth = 3U;
constexpr std::size_t kIndexFifth = 4U;
constexpr std::size_t kReservedVarIndex = 5U;
constexpr std::size_t kIndexSeventh = 7U;

constexpr std::size_t kThreeTokensWithEof = 4U;
constexpr std::size_t kFourTokensWithEof = 5U;
constexpr std::size_t kFiveTokensWithEof = 6U;
constexpr std::size_t kFourteenTokensWithEof = 15U;
constexpr std::size_t kReservedKeywordCount = 6U;
constexpr std::size_t kTwoEntries = 2U;

constexpr std::uint64_t kFortyTwo = 42U;
constexpr std::uint64_t kTen = 10U;
constexpr std::uint64_t kFifteen = 15U;
constexpr std::uint64_t kNine = 9U;
constexpr std::uint64_t kTwelve = 12U;
constexpr std::uint64_t kDecimalSample = 1000000U;
constexpr std::uint64_t kHexSample = 0xFFFF800000000000ULL;
constexpr std::uint64_t kBinarySample = 170U;

constexpr double kOneEighth = 0.125;
constexpr double kTwoAndHalf = 2.5;
constexpr double kHundred = 100.0;
constexpr double kOnePointTwoFiveE10 = 1.25e10;
constexpr double kQuarter = 0.25;
constexpr double kThreePointFive = 3.5;

constexpr std::uint32_t kNewlineScalar = 10U;
constexpr std::uint32_t kEacuteScalar = 0xE9U;

constexpr std::uint8_t kWidth8 = 8U;
constexpr std::uint8_t kWidth16 = 16U;
constexpr std::uint8_t kWidth32 = 32U;
constexpr std::uint8_t kWidth64 = 64U;

constexpr std::size_t kEscapedSampleBytes = 9U;
constexpr std::size_t kUtf8StringBytes = 6U;

constexpr std::uint32_t kSecondLine = 2U;
constexpr std::uint32_t kColumnThree = 3U;
constexpr std::uint32_t kOffsetFour = 4U;

struct KeywordCase {
    std::string_view text;
    TokenKind kind;
    bool reserved;
};

struct OperatorCase {
    std::string_view text;
    TokenKind kind;
};

constexpr KeywordCase kKeywordCases[] = {
    {"fn", TokenKind::keyword_fn, false}, {"let", TokenKind::keyword_let, false}, {"const", TokenKind::keyword_const, false},
    {"static", TokenKind::keyword_static, false}, {"type", TokenKind::keyword_type, false}, {"struct", TokenKind::keyword_struct, false},
    {"enum", TokenKind::keyword_enum, false}, {"union", TokenKind::keyword_union, false}, {"trait", TokenKind::keyword_trait, false},
    {"impl", TokenKind::keyword_impl, false}, {"mod", TokenKind::keyword_mod, false}, {"use", TokenKind::keyword_use, false},
    {"pub", TokenKind::keyword_pub, false}, {"if", TokenKind::keyword_if, false}, {"else", TokenKind::keyword_else, false},
    {"match", TokenKind::keyword_match, false}, {"while", TokenKind::keyword_while, false}, {"loop", TokenKind::keyword_loop, false},
    {"for", TokenKind::keyword_for, false}, {"in", TokenKind::keyword_in, false}, {"break", TokenKind::keyword_break, false},
    {"continue", TokenKind::keyword_continue, false}, {"return", TokenKind::keyword_return, false}, {"defer", TokenKind::keyword_defer, false},
    {"unsafe", TokenKind::keyword_unsafe, false}, {"extern", TokenKind::keyword_extern, false}, {"as", TokenKind::keyword_as, false},
    {"self", TokenKind::keyword_self, false}, {"Self", TokenKind::keyword_self, false}, {"ref", TokenKind::keyword_ref, false},
    {"move", TokenKind::keyword_move, false}, {"copy", TokenKind::keyword_copy, false}, {"mut", TokenKind::keyword_mut, false},
    {"dyn", TokenKind::keyword_dyn, false}, {"where", TokenKind::keyword_where, false}, {"effects", TokenKind::keyword_effects, false},
    {"drop", TokenKind::keyword_drop, false}, {"_", TokenKind::keyword_underscore, false}, {"true", TokenKind::bool_literal_true, false},
    {"false", TokenKind::bool_literal_false, false}, {"null", TokenKind::null_literal, false},
    {"macro", TokenKind::keyword_macro, true}, {"async", TokenKind::keyword_async, true}, {"await", TokenKind::keyword_await, true},
    {"pinned", TokenKind::keyword_pinned, true}, {"typeof", TokenKind::keyword_typeof, true}, {"var", TokenKind::keyword_var, true},
};

constexpr OperatorCase kOperatorCases[] = {
    {"<<=", TokenKind::shift_left_assign}, {">>=", TokenKind::shift_right_assign}, {"..=", TokenKind::dot_dot_eq},
    {"<<", TokenKind::shift_left}, {">>", TokenKind::shift_right}, {"<=", TokenKind::le}, {">=", TokenKind::ge},
    {"==", TokenKind::eq}, {"!=", TokenKind::not_equal}, {"&&", TokenKind::and_and}, {"||", TokenKind::or_or},
    {"+=", TokenKind::plus_assign}, {"-=", TokenKind::minus_assign}, {"*=", TokenKind::star_assign}, {"/=", TokenKind::slash_assign},
    {"%=", TokenKind::percent_assign}, {"&=", TokenKind::amp_assign}, {"|=", TokenKind::pipe_assign}, {"^=", TokenKind::caret_assign},
    {"->", TokenKind::arrow}, {"=>", TokenKind::fat_arrow}, {"..", TokenKind::dot_dot}, {"::", TokenKind::double_colon},
    {"??", TokenKind::question_question}, {"+", TokenKind::plus}, {"-", TokenKind::minus}, {"*", TokenKind::star},
    {"/", TokenKind::slash}, {"%", TokenKind::percent}, {"^", TokenKind::caret}, {"&", TokenKind::amp},
    {"|", TokenKind::pipe}, {"~", TokenKind::tilde}, {"!", TokenKind::bang}, {"=", TokenKind::assign},
    {"<", TokenKind::lt}, {">", TokenKind::gt}, {"?", TokenKind::question}, {".", TokenKind::dot},
    {",", TokenKind::comma}, {":", TokenKind::colon}, {";", TokenKind::semicolon}, {"#", TokenKind::hash},
    {"@", TokenKind::at_sign}, {"$", TokenKind::dollar}, {"(", TokenKind::paren_l}, {")", TokenKind::paren_r},
    {"{", TokenKind::brace_l}, {"}", TokenKind::brace_r}, {"[", TokenKind::bracket_l}, {"]", TokenKind::bracket_r},
};

}  // namespace

// CEP:WHAT: proves the 0x, 0b, and 0o prefixes decode their digits in the matching base.
// CEP:WHY: TTH-002 section 5.1 fixes exactly these base prefixes and their digit alphabets.
// CEP:STATUS: complete
// CEP:FAILURE: the case fails if any value decodes under the wrong base.
// CEP:ASSUMES: each sample uses only digits valid in its base.
// CEP:COST: three integer tokens.
// CEP:EVIDENCE: base-prefix coverage of tests/unit/lexer/lexer_test.cpp.
auto check_base_prefixes() -> void {
    Session session{};
    open_session(session);
    const std::vector<Token> tokens = scan(session, "0x2A_u64 0b1010_u8 0o17_u16");
    assert(tokens.size() == kThreeTokensWithEof);
    assert(tokens[0].integer_value == kFortyTwo);
    assert(tokens[1].integer_value == kTen);
    assert(tokens[kIndexThird].integer_value == kFifteen);
    assert(session.sink.error_count() == 0U);
}

// CEP:WHAT: proves token suffix fields carry u8, i64, f64, and usize exactly, with floats typed as float tokens.
// CEP:WHY: the parser selects semantics from the suffix field, so the closed suffix set must round-trip through tokens.
// CEP:STATUS: complete
// CEP:FAILURE: the case fails if any suffix field or the float token kind drifts.
// CEP:ASSUMES: 3.5_f64 is a floating literal with an f64 suffix.
// CEP:COST: four tokens.
// CEP:EVIDENCE: suffix-field coverage of tests/unit/lexer/lexer_test.cpp.
auto check_suffix_fields_on_tokens() -> void {
    Session session{};
    open_session(session);
    const std::vector<Token> tokens = scan(session, "1_u8 2_i64 3.5_f64 4_usize");
    assert(tokens.size() == kFourTokensWithEof);
    assert(tokens[0].suffix == LiteralSuffix::u8);
    assert(tokens[1].suffix == LiteralSuffix::i64);
    assert(tokens[kIndexThird].suffix == LiteralSuffix::f64);
    assert(tokens[kIndexThird].kind == TokenKind::float_literal);
    assert(tokens[kIndexThird].float_value == kThreePointFive);
    assert(session.sink.error_count() == 0U);
}

// CEP:WHAT: proves digit separators inside decimal, hexadecimal, and binary literals are accepted.
// CEP:WHY: separators are permitted between digits per TTH-002 section 5.1 and must not corrupt the value.
// CEP:STATUS: complete
// CEP:FAILURE: the case fails if any sampled value is misparsed or a diagnostic fires.
// CEP:ASSUMES: separators sit only between digits of the matching base.
// CEP:COST: three integer tokens.
// CEP:EVIDENCE: digit-separator coverage of tests/unit/lexer/lexer_test.cpp.
auto check_digit_separators_accepted() -> void {
    Session session{};
    open_session(session);
    const std::vector<Token> tokens = scan(session, "1_000_000_u32 0xFFFF_8000_0000_0000_u64 0b1010_1010_u8");
    assert(tokens.size() == kThreeTokensWithEof);
    assert(tokens[0].integer_value == kDecimalSample);
    assert(tokens[1].integer_value == kHexSample);
    assert(tokens[kIndexThird].integer_value == kBinarySample);
    assert(session.sink.error_count() == 0U);
}

// CEP:WHAT: proves a trailing and a doubled separator both emit lex_digit_separator_misplaced.
// CEP:WHY: malformed separators are mandatory rejections and both shapes must name the same rule.
// CEP:STATUS: complete
// CEP:FAILURE: the case fails if either scan misses the diagnostic or the count accumulates wrongly.
// CEP:ASSUMES: both scans share one sink so the second count is two.
// CEP:COST: two integer tokens plus two diagnostics.
// CEP:EVIDENCE: digit-separator rejection coverage of tests/unit/lexer/lexer_test.cpp.
auto check_misplaced_separators_rejected() -> void {
    Session session{};
    open_session(session);
    const std::vector<Token> trailing = scan(session, "42_");
    assert(trailing.size() == kSingleTokenWithEof);
    assert(session.sink.error_count() == 1U);
    assert(session.sink.diagnostics()[0].id == tether::core::DiagId::lex_digit_separator_misplaced);
    const std::vector<Token> doubled = scan(session, "1__2_u8");
    assert(session.sink.error_count() == kTwoErrors);
    assert(session.sink.diagnostics()[1].id == tether::core::DiagId::lex_digit_separator_misplaced);
}

// CEP:WHAT: proves identifier text glued to a digit run is rejected as a misplaced separator with recovery to the suffix.
// CEP:WHY: a digit run followed by letters is malformed in every base and must not silently become a suffix.
// CEP:STATUS: complete
// CEP:FAILURE: the case fails if the value or diagnostic differs from the documented recovery.
// CEP:ASSUMES: the scanner stops the digit run at the first non-digit and resumes at the separator.
// CEP:COST: one integer token plus one diagnostic.
// CEP:EVIDENCE: malformed-literal coverage of tests/unit/lexer/lexer_test.cpp.
auto check_trailing_identifier_text_rejected() -> void {
    Session session{};
    open_session(session);
    const std::vector<Token> tokens = scan(session, "12abc_u8");
    assert(tokens.size() == kSingleTokenWithEof);
    assert(tokens[0].integer_value == kTwelve);
    assert(session.sink.error_count() == 1U);
    assert(session.sink.diagnostics()[0].id == tether::core::DiagId::lex_digit_separator_misplaced);
}

// CEP:WHAT: proves the three floating forms: fraction, exponent-free f32, and exponent-only.
// CEP:WHY: TTH-002 section 5.2 fixes fractions and exponents, and values must round-trip exactly for representable samples.
// CEP:STATUS: complete
// CEP:FAILURE: the case fails if any float value drifts from its exactly representable expected value.
// CEP:ASSUMES: 0.125, 2.5, and 100.0 are exactly representable and computed without precision loss.
// CEP:COST: three float tokens.
// CEP:EVIDENCE: floating-literal coverage of tests/unit/lexer/lexer_test.cpp.
auto check_float_suffix_forms() -> void {
    Session session{};
    open_session(session);
    const std::vector<Token> tokens = scan(session, "0.125_f64 2.5_f32 1e2_f64");
    assert(tokens.size() == kThreeTokensWithEof);
    assert(tokens[0].float_value == kOneEighth);
    assert(tokens[1].float_value == kTwoAndHalf);
    assert(tokens[kIndexThird].float_value == kHundred);
    assert(session.sink.error_count() == 0U);
}

// CEP:WHAT: proves positive and negative exponents scale exactly for representable samples.
// CEP:WHY: exponent notation is part of the floating grammar and both signs must decode correctly.
// CEP:STATUS: complete
// CEP:FAILURE: the case fails if either scaled value drifts or a diagnostic fires.
// CEP:ASSUMES: 1.25e10 and 2.5e-1 are exactly representable through the ten-times scaling loop.
// CEP:COST: two float tokens.
// CEP:EVIDENCE: exponent coverage of tests/unit/lexer/lexer_test.cpp.
auto check_float_exponent_forms() -> void {
    Session session{};
    open_session(session);
    const std::vector<Token> tokens = scan(session, "1.25e10_f64 2.5e-1_f32");
    assert(tokens.size() == kTwoTokensWithEof);
    assert(tokens[0].float_value == kOnePointTwoFiveE10);
    assert(tokens[0].suffix == LiteralSuffix::f64);
    assert(tokens[1].float_value == kQuarter);
    assert(tokens[1].suffix == LiteralSuffix::f32);
    assert(session.sink.error_count() == 0U);
}

// CEP:WHAT: proves a float literal with an integer suffix emits lex_invalid_suffix.
// CEP:WHY: a fractional literal must carry a floating suffix, so an integer suffix names the violated rule.
// CEP:STATUS: complete
// CEP:FAILURE: the case fails if the diagnostic id or the reset suffix field differs.
// CEP:ASSUMES: the invalid suffix is reported and cleared on the token.
// CEP:COST: one float token plus one diagnostic.
// CEP:EVIDENCE: invalid-suffix coverage of tests/unit/lexer/lexer_test.cpp.
auto check_float_with_integer_suffix_rejected() -> void {
    Session session{};
    open_session(session);
    const std::vector<Token> tokens = scan(session, "1.5_u8");
    assert(tokens.size() == kSingleTokenWithEof);
    assert(tokens[0].kind == TokenKind::float_literal);
    assert(tokens[0].suffix == LiteralSuffix::none);
    assert(session.sink.error_count() == 1U);
    assert(session.sink.diagnostics()[0].id == tether::core::DiagId::lex_invalid_suffix);
}

// CEP:WHAT: proves a fraction beyond the fixed digit budget emits lex_integer_overflow.
// CEP:WHY: literal digit budgets are bounded by design and the breach must be reported, never truncated silently (Law 7).
// CEP:STATUS: complete
// CEP:FAILURE: the case fails if the overflow diagnostic is missing.
// CEP:ASSUMES: the fraction digit budget is nineteen digits per the lexer constants.
// CEP:COST: one float token plus one diagnostic.
// CEP:EVIDENCE: digit-budget coverage of tests/unit/lexer/lexer_test.cpp.
auto check_fraction_digit_overflow() -> void {
    Session session{};
    open_session(session);
    const std::vector<Token> tokens = scan(session, "0.12345678901234567890_f64");
    assert(tokens.size() == kSingleTokenWithEof);
    assert(tokens[0].kind == TokenKind::float_literal);
    assert(session.sink.error_count() == 1U);
    assert(session.sink.diagnostics()[0].id == tether::core::DiagId::lex_integer_overflow);
}

// CEP:WHAT: proves every escape of the closed set decodes and the interned value bytes match exactly.
// CEP:WHY: string values reach the parser as interned decoded bytes, so the escape map must be byte-exact.
// CEP:STATUS: complete
// CEP:FAILURE: the case fails if any decoded byte or the diagnostic count differs.
// CEP:ASSUMES: the decoded sample contains nine bytes including one null byte.
// CEP:COST: one string token.
// CEP:EVIDENCE: string-escape coverage of tests/unit/lexer/lexer_test.cpp.
auto check_string_escapes_decode() -> void {
    Session session{};
    open_session(session);
    const std::vector<Token> tokens = scan(session, "\"a\\n\\t\\r\\\\\\\"'\\0z\"");
    assert(tokens.size() == kSingleTokenWithEof);
    assert(tokens[0].kind == TokenKind::string_literal);
    assert((session.interner.view(tokens[0].text_id) == std::string_view{"a\n\t\r\\\"'\0z", kEscapedSampleBytes}));
    assert(session.sink.error_count() == 0U);
}

// CEP:WHAT: proves plain and raw UTF-8 string content round-trips byte for byte through the interner.
// CEP:WHY: Unicode remains permitted inside string literals and must not be decoded or altered.
// CEP:STATUS: complete
// CEP:FAILURE: the case fails if either interned view differs from its source bytes.
// CEP:ASSUMES: the e-acute sample is two raw UTF-8 bytes inside the string.
// CEP:COST: two string tokens.
// CEP:EVIDENCE: string content coverage of tests/unit/lexer/lexer_test.cpp.
auto check_string_plain_and_utf8() -> void {
    Session session{};
    open_session(session);
    const std::vector<Token> tokens = scan(session, "\"hi\" \"h\xC3\xA9llo\"");
    assert(tokens.size() == kTwoTokensWithEof);
    assert(session.interner.view(tokens[0].text_id) == "hi");
    assert((session.interner.view(tokens[1].text_id) == std::string_view{"h\xC3\xA9llo", kUtf8StringBytes}));
    assert(session.sink.error_count() == 0U);
}

// CEP:WHAT: proves an unterminated string emits lex_unterminated_string.
// CEP:WHY: an unclosed string is a mandatory rejection and must name its rule.
// CEP:STATUS: complete
// CEP:FAILURE: the case fails if the diagnostic id or count differs.
// CEP:ASSUMES: the string never sees a closing quote before end of input.
// CEP:COST: one string token plus one diagnostic.
// CEP:EVIDENCE: string rejection coverage of tests/unit/lexer/lexer_test.cpp.
auto check_unterminated_string_rejected() -> void {
    Session session{};
    open_session(session);
    const std::vector<Token> tokens = scan(session, "\"no close");
    assert(tokens.size() == kSingleTokenWithEof);
    assert(tokens[0].kind == TokenKind::string_literal);
    assert(session.sink.error_count() == 1U);
    assert(session.sink.diagnostics()[0].id == tether::core::DiagId::lex_unterminated_string);
}

// CEP:WHAT: proves the hex escape of TTH-002 section 5.6 is rejected in the 0.1 escape set with lex_bad_escape.
// CEP:WHY: the closed 0.1 escape set excludes \x, and the rejection must be named rather than decoded.
// CEP:STATUS: complete
// CEP:FAILURE: the case fails if the diagnostic id differs or the string value is decoded anyway.
// CEP:ASSUMES: the escape set is exactly n, t, r, backslash, quote, apostrophe, and zero.
// CEP:COST: one string token plus one diagnostic.
// CEP:EVIDENCE: escape-set coverage of tests/unit/lexer/lexer_test.cpp.
auto check_bad_hex_escape_rejected() -> void {
    Session session{};
    open_session(session);
    const std::vector<Token> tokens = scan(session, "\"\\x41\"");
    assert(tokens.size() == kSingleTokenWithEof);
    assert(session.sink.error_count() == 1U);
    assert(session.sink.diagnostics()[0].id == tether::core::DiagId::lex_bad_escape);
    assert(session.interner.view(tokens[0].text_id) == "41");
}

// CEP:WHAT: proves string content beyond the byte budget emits driver_capacity_exceeded once.
// CEP:WHY: capacity breaches must be reported loudly and exactly once, never truncated silently (Law 7).
// CEP:STATUS: complete
// CEP:FAILURE: the case fails if the capacity diagnostic is missing or duplicated.
// CEP:ASSUMES: the content exceeds k_max_string_bytes by two bytes.
// CEP:COST: one string token plus one diagnostic.
// CEP:EVIDENCE: string capacity coverage of tests/unit/lexer/lexer_test.cpp.
auto check_overlong_string_reports_capacity() -> void {
    Session session{};
    open_session(session);
    const std::string content(tether::core::k_max_string_bytes + 2U, 'x');
    const std::vector<Token> tokens = scan(session, "\"" + content + "\"");
    assert(tokens[0].kind == TokenKind::string_literal);
    assert(session.sink.error_count() == 1U);
    assert(session.sink.diagnostics()[0].id == tether::core::DiagId::driver_capacity_exceeded);
}

// CEP:WHAT: proves the char literal forms: a plain letter, the newline escape, and the apostrophe escape.
// CEP:WHY: TTH-002 section 5.4 requires exactly one scalar per char literal and the escape set is shared with strings.
// CEP:STATUS: complete
// CEP:FAILURE: the case fails if any scalar value or the diagnostic count differs.
// CEP:ASSUMES: char_value holds the Unicode scalar value of the single content character.
// CEP:COST: three char tokens.
// CEP:EVIDENCE: char-literal coverage of tests/unit/lexer/lexer_test.cpp.
auto check_char_literal_forms() -> void {
    Session session{};
    open_session(session);
    const std::vector<Token> tokens = scan(session, "'a' '\\n' '\\''");
    assert(tokens.size() == kThreeTokensWithEof);
    assert(tokens[0].char_value == static_cast<std::uint32_t>('a'));
    assert(tokens[1].char_value == kNewlineScalar);
    assert(tokens[kIndexThird].char_value == static_cast<std::uint32_t>(static_cast<unsigned char>('\'')));
    assert(session.sink.error_count() == 0U);
}

// CEP:WHAT: proves a multibyte UTF-8 char literal decodes to its full scalar value.
// CEP:WHY: char literals are Unicode scalar values, not bytes, so the two-byte sample must decode as one scalar.
// CEP:STATUS: complete
// CEP:FAILURE: the case fails if the scalar value or the diagnostic count differs.
// CEP:ASSUMES: the e-acute sequence decodes to scalar 0xE9.
// CEP:COST: one char token.
// CEP:EVIDENCE: char-literal coverage of tests/unit/lexer/lexer_test.cpp.
auto check_char_literal_multibyte_scalar() -> void {
    Session session{};
    open_session(session);
    const std::vector<Token> tokens = scan(session, "'\xC3\xA9'");
    assert(tokens.size() == kSingleTokenWithEof);
    assert(tokens[0].kind == TokenKind::char_literal);
    assert(tokens[0].char_value == kEacuteScalar);
    assert(session.sink.error_count() == 0U);
}

// CEP:WHAT: proves multi-char and empty char bodies emit lex_bad_escape.
// CEP:WHY: a char literal must represent exactly one scalar value, so both shapes name the violated rule.
// CEP:STATUS: complete
// CEP:FAILURE: the case fails if either scan misses its diagnostic.
// CEP:ASSUMES: both scans share one sink so the second count is two.
// CEP:COST: two char tokens plus two diagnostics.
// CEP:EVIDENCE: char-literal rejection coverage of tests/unit/lexer/lexer_test.cpp.
auto check_char_literal_rejects_multi_and_empty() -> void {
    Session session{};
    open_session(session);
    const std::vector<Token> multi = scan(session, "'ab'");
    assert(multi[0].kind == TokenKind::char_literal);
    assert(session.sink.error_count() == 1U);
    assert(session.sink.diagnostics()[0].id == tether::core::DiagId::lex_bad_escape);
    const std::vector<Token> empty = scan(session, "''");
    assert(session.sink.error_count() == kTwoErrors);
    assert(session.sink.diagnostics()[1].id == tether::core::DiagId::lex_bad_escape);
}

// CEP:WHAT: proves lifetime quotes intern their name and a following colon stays a separate token.
// CEP:WHY: TTH-002 section 13.15 fixes lifetime as quote plus identifier, consumed by labels and reference types.
// CEP:STATUS: complete
// CEP:FAILURE: the case fails if either name or the colon token differs.
// CEP:ASSUMES: the static lifetime and a loop label cover both lifetime uses.
// CEP:COST: three tokens.
// CEP:EVIDENCE: lifetime coverage of tests/unit/lexer/lexer_test.cpp.
auto check_lifetime_quotes() -> void {
    Session session{};
    open_session(session);
    const std::vector<Token> tokens = scan(session, "'static 'outer:");
    assert(tokens.size() == kThreeTokensWithEof);
    assert(tokens[0].kind == TokenKind::lifetime_quote);
    assert(session.interner.view(tokens[0].text_id) == "'static");
    assert(tokens[1].kind == TokenKind::lifetime_quote);
    assert(session.interner.view(tokens[1].text_id) == "'outer");
    assert(tokens[kIndexThird].kind == TokenKind::colon);
}

// CEP:WHAT: proves every keyword of the closed table maps to its token kind, with reserved words rejected.
// CEP:WHY: the keyword table is closed by TTH-002 section 4 as amended by TTH-017 section 16, so each row is pinned here.
// CEP:STATUS: complete
// CEP:FAILURE: the case fails if any keyword maps to the wrong kind or a reserved word scans without a diagnostic.
// CEP:ASSUMES: kKeywordCases lists the complete keyword table including both receiver spellings.
// CEP:COST: one token per table row.
// CEP:EVIDENCE: keyword coverage and reserved-rejection cases of tests/unit/lexer/lexer_test.cpp.
auto check_keyword_table_tokens() -> void {
    for (const KeywordCase& entry : kKeywordCases) {
        Session session{};
        open_session(session);
        const std::vector<Token> tokens = scan(session, entry.text);
        assert(tokens.size() == kSingleTokenWithEof);
        assert(tokens[0].kind == entry.kind);
        assert(session.sink.error_count() == (entry.reserved ? 1U : 0U));
    }
}

// CEP:WHAT: proves the six reserved-but-rejected keywords all produce tokens plus lex_reserved_construct diagnostics.
// CEP:WHY: reserved words are never identifiers and their rejection is a named conformance behavior of TTH-017 section 16.
// CEP:STATUS: complete
// CEP:FAILURE: the case fails if any reserved word is missing its token or diagnostic.
// CEP:ASSUMES: the reserved set is exactly macro, async, await, pinned, typeof, and var.
// CEP:COST: six tokens plus six diagnostics.
// CEP:EVIDENCE: reserved-rejection cases of tests/unit/lexer/lexer_test.cpp.
auto check_reserved_keywords_all_rejected() -> void {
    Session session{};
    open_session(session);
    const std::vector<Token> tokens = scan(session, "macro async await pinned typeof var");
    assert(tokens.size() == kReservedKeywordCount + 1U);
    assert(tokens[0].kind == TokenKind::keyword_macro);
    assert(tokens[kReservedVarIndex].kind == TokenKind::keyword_var);
    assert(session.sink.error_count() == kReservedKeywordCount);
}

// CEP:WHAT: proves every operator and delimiter tokenizes alone to its exact kind, proving table longest-match order.
// CEP:WHY: TTH-002 section 6 fixes the operator set and longest match, so each standalone row pins one table entry.
// CEP:STATUS: complete
// CEP:FAILURE: the case fails if any operator maps to the wrong kind or emits a diagnostic.
// CEP:ASSUMES: kOperatorCases lists the complete punctuation table of the lexer.
// CEP:COST: one token per table row.
// CEP:EVIDENCE: operator longest-match table of tests/unit/lexer/lexer_test.cpp.
auto check_operator_table_tokens() -> void {
    for (const OperatorCase& entry : kOperatorCases) {
        Session session{};
        open_session(session);
        const std::vector<Token> tokens = scan(session, entry.text);
        assert(tokens.size() == kSingleTokenWithEof);
        assert(tokens[0].kind == entry.kind);
        assert(session.sink.error_count() == 0U);
    }
}

// CEP:WHAT: proves longest match inside a real token stream: >>= beats >>, and ..= beats ..
// CEP:WHY: table ordering is only proven by behavior when a longer form shares a prefix with a shorter one.
// CEP:STATUS: complete
// CEP:FAILURE: the case fails if any prefix split produces extra or wrong tokens.
// CEP:ASSUMES: the five token shapes appear in one line separated by spaces.
// CEP:COST: five tokens.
// CEP:EVIDENCE: operator longest-match coverage of tests/unit/lexer/lexer_test.cpp.
auto check_operator_longest_match_in_context() -> void {
    Session session{};
    open_session(session);
    const std::vector<Token> tokens = scan(session, "a >>= 1_u8 ..= 2_u8");
    assert(tokens.size() == kFiveTokensWithEof);
    assert(tokens[0].kind == TokenKind::identifier);
    assert(tokens[1].kind == TokenKind::shift_right_assign);
    assert(tokens[kIndexThird].kind == TokenKind::integer_literal);
    assert(tokens[kIndexFourth].kind == TokenKind::dot_dot_eq);
    assert(tokens[kIndexFifth].kind == TokenKind::integer_literal);
}

// CEP:WHAT: proves column tracking advances past spaces within one line.
// CEP:WHY: diagnostic rendering names columns, so the column counter must reflect consumed bytes exactly.
// CEP:STATUS: complete
// CEP:FAILURE: the case fails if the second token reports the wrong column.
// CEP:ASSUMES: columns are one-based and count every byte including separators.
// CEP:COST: two tokens.
// CEP:EVIDENCE: column coverage of tests/unit/lexer/lexer_test.cpp.
auto check_column_tracking_within_line() -> void {
    Session session{};
    open_session(session);
    const std::vector<Token> tokens = scan(session, "a b");
    assert(tokens[1].range.begin.column == kColumnThree);
    assert(session.sink.error_count() == 0U);
}

// CEP:WHAT: proves the boolean and null literal keywords map to their dedicated token kinds.
// CEP:WHY: boolean values and null are keywords with intrinsic semantics, not identifiers.
// CEP:STATUS: complete
// CEP:FAILURE: the case fails if any of the three kinds drifts.
// CEP:ASSUMES: true, false, and null are the only literal keywords of the boolean and null group.
// CEP:COST: three tokens.
// CEP:EVIDENCE: literal-keyword coverage of tests/unit/lexer/lexer_test.cpp.
auto check_boolean_and_null_literals() -> void {
    Session session{};
    open_session(session);
    const std::vector<Token> tokens = scan(session, "true false null");
    assert(tokens.size() == kThreeTokensWithEof);
    assert(tokens[0].kind == TokenKind::bool_literal_true);
    assert(tokens[1].kind == TokenKind::bool_literal_false);
    assert(tokens[kIndexThird].kind == TokenKind::null_literal);
    assert(session.sink.error_count() == 0U);
}

// CEP:WHAT: proves a byte outside every token rule emits lex_unknown_character and scanning continues to end_of_file.
// CEP:WHY: recovery must name unrecognized bytes and still terminate the stream for the parser.
// CEP:STATUS: complete
// CEP:FAILURE: the case fails if the diagnostic id or count differs.
// CEP:ASSUMES: the grave accent is in no operator row of the table.
// CEP:COST: one diagnostic.
// CEP:EVIDENCE: unknown-character coverage of tests/unit/lexer/lexer_test.cpp.
auto check_unknown_character_rejected() -> void {
    Session session{};
    open_session(session);
    const std::vector<Token> tokens = scan(session, "`");
    assert(tokens.size() == 1U);
    assert(tokens[0].kind == TokenKind::end_of_file);
    assert(session.sink.error_count() == 1U);
    assert(session.sink.diagnostics()[0].id == tether::core::DiagId::lex_unknown_character);
}

// CEP:WHAT: proves line comments and CRLF endings are skipped and the next token lands on line two.
// CEP:WHY: TTH-002 section 2.1 requires CRLF support and column tracking must survive the two-byte break.
// CEP:STATUS: complete
// CEP:FAILURE: the case fails if the line number or value differs.
// CEP:ASSUMES: the carriage-return line-feed pair counts as one line break.
// CEP:COST: one integer token.
// CEP:EVIDENCE: whitespace and comment coverage of tests/unit/lexer/lexer_test.cpp.
auto check_line_comments_and_crlf() -> void {
    Session session{};
    open_session(session);
    const std::vector<Token> tokens = scan(session, "// leading note\r\n9_u16 // trailing\r\n");
    assert(tokens.size() == kSingleTokenWithEof);
    assert(tokens[0].integer_value == kNine);
    assert(tokens[0].range.begin.line == kSecondLine);
    assert(session.sink.error_count() == 0U);
}

// CEP:WHAT: proves token ranges carry exact line, column, and byte offsets across two source lines.
// CEP:WHY: the parser reports diagnostics against original source, so ranges must be byte-exact.
// CEP:STATUS: complete
// CEP:FAILURE: the case fails if any sampled range field drifts from the source layout.
// CEP:ASSUMES: the second line begins right after the first line feed.
// CEP:COST: fourteen tokens.
// CEP:EVIDENCE: position coverage of tests/unit/lexer/lexer_test.cpp.
auto check_token_positions_and_ranges() -> void {
    Session session{};
    open_session(session);
    const std::vector<Token> tokens = scan(session, "let a: u8 = 7_u8;\nlet b: u8 = 8_u8;");
    assert(tokens.size() == kFourteenTokensWithEof);
    assert(tokens[0].range.begin.line == 1U);
    assert(tokens[0].range.begin.offset == 0U);
    assert(tokens[1].range.begin.offset == kOffsetFour);
    assert(tokens[kIndexSeventh].range.begin.line == kSecondLine);
    assert(tokens[kIndexSeventh].range.begin.column == 1U);
    assert(session.sink.error_count() == 0U);
}

// CEP:WHAT: proves column tracking across spaces and the lexer cursor API between next() calls.
// CEP:WHY: position() and error_count() are public driver APIs the parser uses between token pulls.
// CEP:STATUS: complete
// CEP:FAILURE: the case fails if the cursor offset or the error counter diverges from the consumed text.
// CEP:ASSUMES: the grave accent triggers exactly one error and then end_of_file.
// CEP:COST: two tokens plus one diagnostic.
// CEP:EVIDENCE: cursor-API coverage of tests/unit/lexer/lexer_test.cpp.
auto check_lexer_cursor_and_error_api() -> void {
    Session session{};
    open_session(session);
    Lexer lexer("7_u8 `", session.arena, session.interner, session.sink);
    const Token first = lexer.next(session.arena);
    assert(first.kind == TokenKind::integer_literal);
    const tether::core::Position at = lexer.position();
    assert(at.offset == kOffsetFour);
    const Token bad = lexer.next(session.arena);
    assert(lexer.error_count() == 1U);
    assert(bad.kind == TokenKind::end_of_file);
}

// CEP:WHAT: proves identifiers beyond the byte budget emit driver_capacity_exceeded and intern the capped prefix.
// CEP:WHY: the identifier budget is a named bound and the breach must be visible, never silent (Law 7).
// CEP:STATUS: complete
// CEP:FAILURE: the case fails if the diagnostic is missing or the interned length drifts from the budget.
// CEP:ASSUMES: the interned text is capped at exactly k_max_ident_bytes bytes.
// CEP:COST: one identifier token plus one diagnostic.
// CEP:EVIDENCE: identifier capacity coverage of tests/unit/lexer/lexer_test.cpp.
auto check_identifier_limit_reports_capacity() -> void {
    Session session{};
    open_session(session);
    const std::string name(tether::core::k_max_ident_bytes + 1U, 'a');
    const std::vector<Token> tokens = scan(session, name);
    assert(tokens[0].kind == TokenKind::identifier);
    assert(session.sink.error_count() == 1U);
    assert(session.sink.diagnostics()[0].id == tether::core::DiagId::driver_capacity_exceeded);
    assert(session.interner.view(tokens[0].text_id).size() == tether::core::k_max_ident_bytes);
}

// CEP:WHAT: proves the public suffix classifiers return the exact widths and flags of the closed suffix set.
// CEP:WHY: the parser and the numeric-literal scanner depend on these tables agreeing with the suffix names.
// CEP:STATUS: complete
// CEP:FAILURE: the case fails if any width or flag differs from the suffix table.
// CEP:ASSUMES: the none suffix has width zero and no flag.
// CEP:COST: constant-time table lookups.
// CEP:EVIDENCE: suffix-classification coverage of tests/unit/lexer/lexer_test.cpp.
auto check_suffix_classification_helpers() -> void {
    assert(suffix_bit_width(LiteralSuffix::u8) == kWidth8);
    assert(suffix_bit_width(LiteralSuffix::i16) == kWidth16);
    assert(suffix_bit_width(LiteralSuffix::f32) == kWidth32);
    assert(suffix_bit_width(LiteralSuffix::u64) == kWidth64);
    assert(suffix_bit_width(LiteralSuffix::none) == 0U);
    assert(suffix_is_signed(LiteralSuffix::i8));
    assert(!suffix_is_signed(LiteralSuffix::u64));
    assert(suffix_is_floating(LiteralSuffix::f64));
    assert(!suffix_is_floating(LiteralSuffix::usize));
}

// CEP:WHAT: proves interner uniqueness: equal text shares one id, distinct text gets distinct ids.
// CEP:WHY: token text comparison works only if interning is exactly unique per byte string.
// CEP:STATUS: complete
// CEP:FAILURE: the case fails if any id pair collides or repeats.
// CEP:ASSUMES: alpha and beta are distinct nonempty texts.
// CEP:COST: three intern calls.
// CEP:EVIDENCE: interner uniqueness coverage of tests/unit/lexer/lexer_test.cpp.
auto check_interner_uniqueness() -> void {
    Session session{};
    open_session(session);
    const std::uint32_t first = session.interner.intern("alpha", session.arena);
    const std::uint32_t second = session.interner.intern("beta", session.arena);
    const std::uint32_t repeat = session.interner.intern("alpha", session.arena);
    assert(first != second);
    assert(repeat == first);
    assert(session.interner.size() == kTwoEntries);
}

// CEP:WHAT: proves view round-trips interned bytes and yields empty views for the zero and invalid ids.
// CEP:WHY: consumers print token text by id, so unknown ids must fail soft with empty views.
// CEP:STATUS: complete
// CEP:FAILURE: the case fails if any view differs from the interned bytes or an unknown id returns text.
// CEP:ASSUMES: ids are one-based and zero always means no text.
// CEP:COST: one intern call plus view lookups.
// CEP:EVIDENCE: interner round-trip coverage of tests/unit/lexer/lexer_test.cpp.
auto check_interner_view_roundtrip() -> void {
    Session session{};
    open_session(session);
    const std::uint32_t id = session.interner.intern("kernel_entry", session.arena);
    assert(session.interner.view(id) == "kernel_entry");
    assert(session.interner.view(0U) == std::string_view{});
    assert(session.interner.view(Interner::k_invalid_id) == std::string_view{});
    assert(session.interner.intern("", session.arena) == 0U);
}

// CEP:WHAT: proves interner exhaustion: the third distinct text returns the invalid id and flags the table.
// CEP:WHY: the bounded table must refuse growth visibly instead of overwriting entries (TTH-RULE-001).
// CEP:STATUS: complete
// CEP:FAILURE: the case fails if the overflow intern succeeds or the exhausted flag and size drift.
// CEP:ASSUMES: the table capacity is exactly two entries.
// CEP:COST: three intern calls.
// CEP:EVIDENCE: interner exhaustion coverage of tests/unit/lexer/lexer_test.cpp.
auto check_interner_exhaustion() -> void {
    Session session{};
    session.storage.assign(kTinyArenaBytes, std::byte{0});
    session.arena.reserve(std::span<std::byte>{session.storage.data(), session.storage.size()});
    assert(session.interner.reserve(session.arena, kTinyInternerCapacity));
    const std::uint32_t first = session.interner.intern("alpha", session.arena);
    const std::uint32_t second = session.interner.intern("beta", session.arena);
    const std::uint32_t third = session.interner.intern("gamma", session.arena);
    assert(third == Interner::k_invalid_id);
    assert(session.interner.exhausted());
    assert((session.interner.view(first) == "alpha" && session.interner.view(second) == "beta"));
}

// CEP:WHAT: proves reserve rejects a zero capacity and a capacity beyond the interner limit.
// CEP:WHY: the reservation bound is a named limit and every breach must return a visible false.
// CEP:STATUS: complete
// CEP:FAILURE: the case fails if either invalid reservation succeeds.
// CEP:ASSUMES: k_max_interner_entries is the hard table limit from limits.hpp.
// CEP:COST: two failed reservations.
// CEP:EVIDENCE: interner reservation coverage of tests/unit/lexer/lexer_test.cpp.
auto check_interner_reserve_rejects_bad_capacity() -> void {
    Session session{};
    open_session(session);
    assert(!session.interner.reserve(session.arena, 0U));
    assert(!session.interner.reserve(session.arena, tether::core::k_max_interner_entries + 1U));
}

// CEP:WHAT: proves the lexer reports interner exhaustion through the sink when a third identifier needs an entry.
// CEP:WHY: the scanning path must convert the interner refusal into a named capacity diagnostic.
// CEP:STATUS: complete
// CEP:FAILURE: the case fails if the third identifier keeps a text id or the diagnostic is missing.
// CEP:ASSUMES: the session uses the tiny interner capacity of two entries.
// CEP:COST: three identifier tokens plus one diagnostic.
// CEP:EVIDENCE: interner exhaustion coverage of tests/unit/lexer/lexer_test.cpp.
auto check_lexer_reports_interner_exhaustion() -> void {
    Session session{};
    session.storage.assign(kTinyArenaBytes, std::byte{0});
    session.arena.reserve(std::span<std::byte>{session.storage.data(), session.storage.size()});
    assert(session.interner.reserve(session.arena, kTinyInternerCapacity));
    const std::vector<Token> tokens = scan(session, "aa bb cc");
    assert(tokens.size() == kThreeTokensWithEof);
    assert(tokens[0].text_id != 0U);
    assert(tokens[kIndexThird].text_id == 0U);
    assert(session.sink.error_count() == 1U);
    assert(session.sink.diagnostics()[0].id == tether::core::DiagId::driver_capacity_exceeded);
}

}  // namespace tether::lexer_test
