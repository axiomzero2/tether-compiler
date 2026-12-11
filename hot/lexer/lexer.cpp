// CEP:FILE: hot/lexer/lexer.cpp
// CEP:WHAT: Hot-path tokenizer for UTF-8 Tether source: identifiers, keywords, suffixed integer and float literals, comments, lifetimes, operators, and the token driver per TTH-002 sections 2 through 6 and TTH-017 section 16.
// CEP:WHY: The parser requires a deterministic, bounded token stream with exact source positions; every malformed construct must become a named diagnostic instead of silent truncation (TTH-002 section 15.3, Law 7).
// CEP:CLASS: CEP-0
// CEP:STATUS: complete
// CEP:FAILURE: each malformed construct emits its lex_* diagnostic through the DiagSink and scanning continues to end_of_file; identifier and digit-budget breaches emit driver_capacity_exceeded; no exception paths and no heap traffic outside the passed BumpArena.
// CEP:ASSUMES: source bytes are UTF-8 with ASCII-only identifiers; the interner was reserved before the first token; byte offsets fit 32 bits (k_max_source_bytes); single-threaded use; the string and char literal scanners, keyword and suffix tables, and shared decoders live in hot/lexer/interner.cpp beside the interner they feed.
// CEP:COST: O(source bytes) single pass; O(1) per token plus bounded interner chain walks; no heap traffic after the interner reservation.
// CEP:EVIDENCE: tests/unit/lexer/lexer_test.cpp covers LEX-001 through LEX-006 plus keyword, operator, separator, float, string, char, capacity, and range assertions.

#include <cstddef>
#include <cstdint>
#include <string_view>

#include "tether/lexer/lexer.hpp"

namespace tether::lexer {
namespace detail {

// The shared decoders and table lookups used below are defined in hot/lexer/interner.cpp.
auto lookup_keyword(std::string_view text, bool& reserved) noexcept -> TokenKind;
auto lookup_suffix(std::string_view name) noexcept -> LiteralSuffix;
auto is_ident_start(char c) noexcept -> bool;
auto is_ident_continue(char c) noexcept -> bool;
auto decode_utf8_sequence(const char* data, std::size_t size, std::size_t offset, std::uint32_t& scalar) noexcept -> std::size_t;

}

namespace {

constexpr std::uint8_t kBaseBinary = 2U, kBaseOctal = 8U;
constexpr std::uint8_t kBaseDecimal = 10U, kBaseHex = 16U;
constexpr std::uint64_t kBaseWide = 10U;
constexpr int kDigitNone = -1, kHexLetterOffset = 10;
constexpr std::uint32_t kExponentBase = 10U;
constexpr std::uint64_t kU64Max = ~std::uint64_t{0};
constexpr std::uint8_t kWidthU64 = 64U;
constexpr std::size_t kMaxHexDigits = 16U, kMaxOctalDigits = 22U;
constexpr std::size_t kMaxBinaryDigits = 64U, kMaxFractionDigits = 19U;
constexpr std::uint32_t kMaxExponentDigits = 2U;
constexpr std::size_t k_exponent_peek_ahead = 2U;
constexpr double kTen = 10.0;
constexpr std::uint8_t kUtf8ContMin = 0x80U;

struct OperatorEntry {
    std::string_view text;
    TokenKind kind;
};

// Longest-match operator table: three-character forms first, then two, then one.
constexpr OperatorEntry kOperators[] = {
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

auto is_decimal_digit(const char c) noexcept -> bool { return c >= '0' && c <= '9'; }
auto exponent_follows(const char c1, const char c2) noexcept -> bool { return is_decimal_digit(c1) || ((c1 == '+' || c1 == '-') && is_decimal_digit(c2)); }

// CEP:WHAT: maps one character to its digit value in the given base, or a negative value when the character is not a digit of that base.
// CEP:WHY: integer and float scanning must accept decimal digits in every base and hexadecimal letters only in base 16 (TTH-002 section 5.1).
// CEP:STATUS: complete
// CEP:FAILURE: none; pure classification with no failure path.
// CEP:ASSUMES: base is 2, 8, 10, or 16.
// CEP:COST: O(1) comparisons per call.
// CEP:EVIDENCE: exercised by the integer literal cases of tests/unit/lexer/lexer_test.cpp.
auto digit_value(const char c, const std::uint8_t base) noexcept -> int {
    const int raw = (c >= '0' && c <= '9') ? c - '0' : (base == kBaseHex && c >= 'a' && c <= 'f') ? (c - 'a') + kHexLetterOffset
        : (base == kBaseHex && c >= 'A' && c <= 'F') ? (c - 'A') + kHexLetterOffset : kDigitNone;
    return raw < static_cast<int>(base) ? raw : kDigitNone;
}

}

// CEP:WHAT: binds the source view, arena, interner, and diagnostic sink and rejects oversized sources up front.
// CEP:WHY: the lexer is a single-pass cursor over bytes, and the source-size bound keeps every byte offset representable in 32 bits (TTH-002 section 3.1).
// CEP:STATUS: complete
// CEP:FAILURE: a source beyond k_max_source_bytes emits driver_capacity_exceeded once at construction and scanning still proceeds over the actual view.
// CEP:ASSUMES: the source view outlives the lexer; the interner was reserved from the same arena.
// CEP:COST: O(1) at construction.
// CEP:EVIDENCE: source bound and range assertions in tests/unit/lexer/lexer_test.cpp.
Lexer::Lexer(const std::string_view source, tether::core::BumpArena& arena, Interner& interner,
             tether::core::DiagSink& sink, const std::uint32_t file_id) noexcept
    : cursor_{source.data(), source.size(), std::size_t{0}, std::uint32_t{1}, std::uint32_t{1}, file_id},
      arena_(&arena), sink_(&sink), interner_(&interner) {
    if (source.size() > tether::core::k_max_source_bytes) { emit(tether::core::DiagId::driver_capacity_exceeded, cursor_); }
}

auto Lexer::position() const noexcept -> tether::core::Position { return tether::core::Position{cursor_.line, cursor_.column, static_cast<std::uint32_t>(cursor_.offset), cursor_.file}; }
auto Lexer::error_count() const noexcept -> std::uint32_t { return errors_; }

// CEP:WHAT: advances the cursor by one source byte, tracking offset, line, and column, with CRLF counted as one line break.
// CEP:WHY: every token and diagnostic range must name exact line and column positions (TTH-002 section 3.1, section 15.3).
// CEP:STATUS: complete
// CEP:FAILURE: none for in-bounds calls; callers must confirm bounds via peek() before advancing.
// CEP:ASSUMES: the byte at cursor_.offset is inside the source view.
// CEP:COST: O(1) per byte.
// CEP:EVIDENCE: position cases of tests/unit/lexer/lexer_test.cpp including the CRLF sequence.
auto Lexer::advance() noexcept -> char {
    const char current = cursor_.data[cursor_.offset];
    cursor_.offset += 1U;
    if (current == '\n' || (current == '\r' && peek() != '\n')) { cursor_.line += 1U; cursor_.column = 1U; return current; }
    if (current != '\r' || peek() != '\n') { cursor_.column += 1U; }
    return current;
}

auto Lexer::peek(const std::size_t ahead) const noexcept -> char { return cursor_.offset + ahead < cursor_.size ? cursor_.data[cursor_.offset + ahead] : '\0'; }

// CEP:WHAT: builds a token of the given kind spanning from the captured start cursor to now.
// CEP:WHY: every token must carry an exact source range built from its captured start cursor.
// CEP:STATUS: complete
// CEP:FAILURE: none; the token is a plain value with no diagnostic path.
// CEP:ASSUMES: the start cursor was captured before consuming the token's bytes.
// CEP:COST: O(1).
// CEP:EVIDENCE: token-range assertions across tests/unit/lexer/lexer_test.cpp.
auto Lexer::make_token(const TokenKind kind, const Cursor& start) const noexcept -> Token {
    return Token{kind, LiteralSuffix::none, 0U, 0U, 0.0, 0U, tether::core::SourceRange{
        tether::core::Position{start.line, start.column, static_cast<std::uint32_t>(start.offset), start.file},
        tether::core::Position{cursor_.line, cursor_.column, static_cast<std::uint32_t>(cursor_.offset), cursor_.file}}};
}

// CEP:WHAT: reports one diagnostic for the range from the captured cursor to the current cursor and counts errors.
// CEP:WHY: all lexer failures flow through the DiagSink interface with exact ranges; error_count() drives the pipeline failure decision (TTH-002 section 15.3).
// CEP:STATUS: complete
// CEP:FAILURE: none; the sink receives the record and scanning continues.
// CEP:ASSUMES: sink_ was supplied at construction and outlives the lexer.
// CEP:COST: one sink call per diagnostic.
// CEP:EVIDENCE: diagnostic-count assertions across tests/unit/lexer/lexer_test.cpp.
auto Lexer::emit(const tether::core::DiagId id, const Cursor& at, const tether::core::Severity severity) noexcept -> void {
    const tether::core::Diagnostic diagnostic{id, tether::core::Stage::lex, severity, tether::core::SourceRange{
        tether::core::Position{at.line, at.column, static_cast<std::uint32_t>(at.offset), at.file},
        tether::core::Position{cursor_.line, cursor_.column, static_cast<std::uint32_t>(cursor_.offset), cursor_.file}}};
    sink_->emit(diagnostic);
    if (severity == tether::core::Severity::error) { errors_ += 1U; }
}

// CEP:ID: LEXER-103
// CEP:WHAT: skips whitespace and line comments and consumes possibly nested block comments until the next token start or end of input.
// CEP:WHY: comments are discarded after lexical analysis while nested block comments must balance before the token stream resumes (TTH-002 section 3.2, LEX-003).
// CEP:STATUS: complete
// CEP:FAILURE: an unterminated block comment emits lex_unterminated_block_comment at the comment start and scanning resumes at end of input.
// CEP:ASSUMES: whitespace is space, tab, line feed, and carriage return; a lone carriage return counts as a line break.
// CEP:COST: O(consumed bytes); comment nesting depth is bounded by source size.
// CEP:EVIDENCE: LEX-003 plus the comment cases of tests/unit/lexer/lexer_test.cpp.
auto Lexer::skip_whitespace_and_comments() noexcept -> void {
    while (true) {
        const char c = peek();
        if (c == ' ' || c == '\t' || c == '\n' || c == '\r') { advance(); continue; }
        if (c == '/' && peek(1U) == '/') { advance(); advance(); while (cursor_.offset < cursor_.size && peek() != '\n' && peek() != '\r') { advance(); } continue; }
        if (c != '/' || peek(1U) != '*') { break; }
        const Cursor start = cursor_;
        std::uint32_t depth = 1U;
        advance();
        advance();
        while (depth > 0U && cursor_.offset < cursor_.size) {
            if (peek() == '/' && peek(1U) == '*') { depth += 1U; advance(); advance(); }
            else if (peek() == '*' && peek(1U) == '/') { depth -= 1U; advance(); advance(); }
            else { advance(); }
        }
        if (depth > 0U) { emit(tether::core::DiagId::lex_unterminated_block_comment, start); }
    }
}

// CEP:ID: LEXER-104
// CEP:WHAT: scans an ASCII identifier, maps it to a keyword, a reserved keyword, the underscore, or an interned identifier, and stops with lex_unicode_identifier at the first non-ASCII byte (LEX-001, LEX-002).
// CEP:WHY: identifiers are ASCII-only by specification and reserved-but-rejected words are tokens with diagnostics, never identifiers (TTH-002 section 2.2, TTH-017 section 16).
// CEP:STATUS: complete
// CEP:FAILURE: identifiers beyond k_max_ident_bytes emit driver_capacity_exceeded and the interned text is capped at the limit; interner exhaustion emits driver_capacity_exceeded with a zero text id; reserved keywords emit lex_reserved_construct.
// CEP:ASSUMES: the current byte starts an identifier; the interner was reserved.
// CEP:COST: O(identifier bytes) plus one bounded interner walk.
// CEP:EVIDENCE: LEX-001, LEX-002, keyword coverage, and the identifier-limit case of tests/unit/lexer/lexer_test.cpp.
auto Lexer::lex_identifier_or_keyword(tether::core::BumpArena& arena) noexcept -> Token {
    const Cursor start = cursor_;
    while (detail::is_ident_continue(peek())) { advance(); }
    std::size_t length = cursor_.offset - start.offset;
    if (length > tether::core::k_max_ident_bytes) { length = tether::core::k_max_ident_bytes; emit(tether::core::DiagId::driver_capacity_exceeded, start); }
    const std::string_view text{cursor_.data + start.offset, length};
    bool reserved = false;
    const TokenKind keyword = detail::lookup_keyword(text, reserved);
    Token token = make_token(TokenKind::identifier, start);
    if (keyword == TokenKind::end_of_file) {
        token.text_id = interner_->intern(text, arena);
        if (token.text_id == Interner::k_invalid_id) { token.text_id = 0U; emit(tether::core::DiagId::driver_capacity_exceeded, start); }
    } else {
        token.kind = keyword;
        if (reserved) { emit(tether::core::DiagId::lex_reserved_construct, start); }
    }
    if (static_cast<std::uint8_t>(peek()) >= kUtf8ContMin) {
        const Cursor at = cursor_;
        std::uint32_t scalar = 0U;
        const std::size_t seq = detail::decode_utf8_sequence(cursor_.data, cursor_.size, cursor_.offset, scalar);
        const std::size_t step = seq == 0U ? 1U : seq;
        for (std::size_t i = 0U; i < step; i += 1U) { advance(); }
        emit(tether::core::DiagId::lex_unicode_identifier, at);
    }
    return token;
}

// CEP:ID: LEXER-105
// CEP:WHAT: scans integer and floating literals with base prefixes 0b, 0o, 0x, digit separators, optional fraction and exponent, and a mandatory suffix from the closed suffix set (LEX-005, LEX-006).
// CEP:WHY: Tether forbids untyped numeric literals, so every numeric token carries an explicit suffix, and out-of-range values are rejected against the suffix width (TTH-002 section 5).
// CEP:STATUS: complete
// CEP:FAILURE: a missing suffix emits lex_unsuffixed_integer; a value beyond the suffix width or the 64-bit accumulator, a fraction above 19 digits, an exponent above 2 digits, or a decimal run above 20 digits emits lex_integer_overflow; a misplaced separator emits lex_digit_separator_misplaced; an unknown or mismatched suffix emits lex_invalid_suffix.
// CEP:ASSUMES: the current byte is a decimal digit; the token contains no newline so cursor columns stay exact.
// CEP:COST: O(literal bytes) with O(1) accumulation per digit.
// CEP:EVIDENCE: LEX-005, LEX-006, separator, base, float, and digit-boundary cases of tests/unit/lexer/lexer_test.cpp.
auto Lexer::lex_number(tether::core::BumpArena& arena) noexcept -> Token {
    static_cast<void>(arena);
    const Cursor start = cursor_;
    std::uint8_t base = kBaseDecimal;
    bool prefixed = false;
    if (peek() == '0' && (peek(1U) == 'x' || peek(1U) == 'b' || peek(1U) == 'o')) {
        base = peek(1U) == 'x' ? kBaseHex : (peek(1U) == 'b' ? kBaseBinary : kBaseOctal);
        prefixed = true;
        advance();
        advance();
        if (digit_value(peek(), base) < 0) { emit(tether::core::DiagId::lex_digit_separator_misplaced, start); }
    }
    const std::uint64_t base_wide = base;
    const std::size_t digit_cap = base == kBaseDecimal ? tether::core::k_max_integer_digits
        : base == kBaseHex ? kMaxHexDigits : base == kBaseBinary ? kMaxBinaryDigits : kMaxOctalDigits;
    std::uint64_t value = 0U;
    std::size_t digits = 0U;
    bool overflow = false;
    bool malformed = false;
    while (true) {
        const int digit = digit_value(peek(), base);
        if (digit >= 0) {
            const std::uint64_t wide = static_cast<std::uint64_t>(digit);
            if (digits < digit_cap) {
                digits += 1U;
                if (value > (kU64Max - wide) / base_wide) { overflow = true; } else { value = value * base_wide + wide; }
            } else { overflow = true; }
            advance();
        } else if (peek() == '_' && digit_value(peek(1U), base) >= 0) { advance(); }
        else if (!prefixed && (peek() == 'e' || peek() == 'E')
                 && exponent_follows(peek(1U), peek(k_exponent_peek_ahead))) { break; }
        else { break; }
    }
    bool has_fraction = false;
    std::uint64_t fraction = 0U;
    std::size_t fraction_digits = 0U;
    if (!prefixed && peek() == '.' && is_decimal_digit(peek(1U))) {
        has_fraction = true;
        advance();
        while (true) {
            if (is_decimal_digit(peek())) {
                if (fraction_digits < kMaxFractionDigits) { fraction = fraction * kBaseWide + static_cast<std::uint64_t>(peek() - '0'); fraction_digits += 1U; }
                else { overflow = true; }
                advance();
            } else if (peek() == '_' && is_decimal_digit(peek(1U))) { advance(); }
            else if ((peek() == 'e' || peek() == 'E')
                     && exponent_follows(peek(1U), peek(k_exponent_peek_ahead))) { break; }
            else { break; }
        }
    }
    bool has_exponent = false;
    bool exponent_negative = false;
    std::uint32_t exponent = 0U;
    if ((has_fraction || !prefixed) && (peek() == 'e' || peek() == 'E')
        && exponent_follows(peek(1U), peek(k_exponent_peek_ahead))) {
        has_exponent = true;
        advance();
        if (peek() == '+') { advance(); } else if (peek() == '-') { exponent_negative = true; advance(); }
        std::uint32_t exponent_digits = 0U;
        while (is_decimal_digit(peek())) {
            if (exponent_digits < kMaxExponentDigits) { exponent = exponent * kExponentBase + static_cast<std::uint32_t>(peek() - '0'); exponent_digits += 1U; }
            else { overflow = true; }
            advance();
        }
    }
    if (detail::is_ident_continue(peek()) && peek() != '_') {
        malformed = true;
        const Cursor at_bad = cursor_;
        while (detail::is_ident_continue(peek()) && peek() != '_') { advance(); }
        emit(tether::core::DiagId::lex_digit_separator_misplaced, at_bad);
    }
    LiteralSuffix suffix = LiteralSuffix::none;
    bool suffix_error = false;
    if (peek() == '_') {
        const Cursor at_suffix = cursor_;
        advance();
        const Cursor name_start = cursor_;
        while (detail::is_ident_continue(peek())) { advance(); }
        const std::string_view name{cursor_.data + name_start.offset, cursor_.offset - name_start.offset};
        suffix = detail::lookup_suffix(name);
        if (name.empty() || name.front() == '_') { suffix_error = true; emit(tether::core::DiagId::lex_digit_separator_misplaced, at_suffix); }
        else if (suffix == LiteralSuffix::none || ((has_fraction || has_exponent) && !suffix_is_floating(suffix))) {
            suffix_error = true;
            suffix = LiteralSuffix::none;
            emit(tether::core::DiagId::lex_invalid_suffix, at_suffix);
        }
    } else if (!malformed) { emit(tether::core::DiagId::lex_unsuffixed_integer, start); }
    const bool floating = has_fraction || has_exponent || suffix_is_floating(suffix);
    Token token = make_token(floating ? TokenKind::float_literal : TokenKind::integer_literal, start);
    token.suffix = suffix;
    if (floating) {
        double result = static_cast<double>(value);
        if (fraction_digits > 0U) {
            double scale = 1.0;
            for (std::size_t i = 0U; i < fraction_digits; i += 1U) { scale *= kTen; }
            result += static_cast<double>(fraction) / scale;
        }
        if (exponent_negative) { for (std::uint32_t i = 0U; i < exponent; i += 1U) { result /= kTen; } }
        else { for (std::uint32_t i = 0U; i < exponent; i += 1U) { result *= kTen; } }
        token.float_value = result;
    } else {
        token.integer_value = value;
        if (!suffix_error && suffix != LiteralSuffix::none) {
            const std::uint8_t width = suffix_bit_width(suffix);
            const std::uint64_t limit = suffix_is_signed(suffix) ? (std::uint64_t{1} << (width - std::uint8_t{1})) - std::uint64_t{1}
                : (width == kWidthU64 ? kU64Max : (std::uint64_t{1} << width) - std::uint64_t{1});
            if (value > limit) { overflow = true; }
        }
    }
    if (overflow) { emit(tether::core::DiagId::lex_integer_overflow, start); }
    return token;
}

// CEP:WHAT: matches the longest operator or punctuation form at the cursor using the ordered kOperators table.
// CEP:WHY: longest-match ordering (for example >>= before >> before >=) is mandated by TTH-002 section 6 and the table encodes it as data instead of nested branches.
// CEP:STATUS: complete
// CEP:FAILURE: a character outside the operator set yields a zero-width end_of_file sentinel token; the driver loop converts that sentinel into a lex_unknown_character diagnostic and advances one UTF-8 sequence.
// CEP:ASSUMES: at least one byte remains; kOperators lists longer forms before their prefixes.
// CEP:COST: O(table size) per token with O(1) view comparisons.
// CEP:EVIDENCE: operator longest-match and single-character cases of tests/unit/lexer/lexer_test.cpp.
auto Lexer::lex_punctuation() noexcept -> Token {
    const Cursor start = cursor_;
    const std::string_view rest{cursor_.data + cursor_.offset, cursor_.size - cursor_.offset};
    for (const OperatorEntry& entry : kOperators) {
        if (rest.substr(0U, entry.text.size()) == entry.text) {
            for (std::size_t i = 0U; i < entry.text.size(); i += 1U) { advance(); }
            return make_token(entry.kind, start);
        }
    }
    return make_token(TokenKind::end_of_file, start);
}

// CEP:ID: LEXER-108
// CEP:WHAT: produces the next token: skips trivia, dispatches on the leading byte to identifiers, numbers, strings, quotes, or operators, and converts every unrecognized byte sequence into one diagnostic.
// CEP:WHY: the parser consumes a linear token stream that must terminate at end_of_file while recovering from arbitrary malformed bytes without silent truncation (TTH-002 section 3); at token-start position a valid non-ASCII sequence can only be identifier content, so it reports lex_unicode_identifier (LEX-002) and only malformed bytes report lex_unknown_character.
// CEP:STATUS: complete
// CEP:FAILURE: malformed bytes emit lex_unknown_character and valid non-ASCII sequences in token-start position emit lex_unicode_identifier, one per sequence or single byte, and scanning continues; end of input yields a zero-width end_of_file token.
// CEP:ASSUMES: source data lives as long as the lexer; the interner was reserved.
// CEP:COST: O(source bytes) overall; O(1) per token.
// CEP:EVIDENCE: LEX-001 through LEX-006 end to end plus the unknown-character cases of tests/unit/lexer/lexer_test.cpp.
auto Lexer::next(tether::core::BumpArena& arena) noexcept -> Token {
    while (true) {
        skip_whitespace_and_comments();
        if (cursor_.offset >= cursor_.size) { return make_token(TokenKind::end_of_file, cursor_); }
        const char c = peek();
        if (detail::is_ident_start(c)) { return lex_identifier_or_keyword(arena); }
        if (c >= '0' && c <= '9') { return lex_number(arena); }
        if (c == '"') { return lex_string(arena); }
        if (c == '\'') { return lex_char_literal(arena); }
        const Token token = lex_punctuation();
        if (token.kind != TokenKind::end_of_file) { return token; }
        std::uint32_t scalar = 0U;
        const std::size_t seq = detail::decode_utf8_sequence(cursor_.data, cursor_.size, cursor_.offset, scalar);
        const Cursor at = cursor_;
        const bool unicode = seq != 0U && scalar >= kUtf8ContMin;
        for (std::size_t i = 0U; i < (seq == 0U ? std::size_t{1} : seq); i += 1U) { advance(); }
        emit(unicode ? tether::core::DiagId::lex_unicode_identifier : tether::core::DiagId::lex_unknown_character, at);
    }
}

}
