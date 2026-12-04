// CEP:FILE: hot/lexer/lexer_literal.cpp
// CEP:WHAT: The string and char literal scanners of the lexer: double-quoted strings with escape decoding and verbatim UTF-8 copying interned in two bounded passes, and every single-quote form (char literals with escapes or one UTF-8 scalar, and lifetime quotes whose interned name follows the quote), over the shared escape map.
// CEP:WHY: TTH-002 sections 5.4, 5.5, and 13.15 fix the literal forms and the quote ambiguity; isolating the scanners beside their escape table keeps both hot lexer units within the per-file bound while the interner, keyword tables, and decoders stay in interner.cpp.
// CEP:CLASS: CEP-0
// CEP:STATUS: complete
// CEP:FAILURE: an unterminated string at end of input, carriage return, or line feed emits lex_unterminated_string; unsupported escapes emit lex_bad_escape; decoded content beyond k_max_string_bytes, arena exhaustion, or interner exhaustion emits driver_capacity_exceeded; an empty or multi-character char body emits lex_bad_escape; lifetime names beyond k_max_ident_bytes or interner exhaustion emit driver_capacity_exceeded; no exception paths exist.
// CEP:ASSUMES: the current byte is the opening quote on entry; string and char content contains no raw line breaks so cursor columns stay exact; the shared detail decoders declared below match the definitions in interner.cpp token for token.
// CEP:COST: O(literal bytes) per scanned string or char with one bounded interner walk for lifetimes; the decode buffer is arena-reserved once per string.
// CEP:EVIDENCE: string escape, UTF-8, unterminated, capacity, char literal, lifetime, and quote-ambiguity cases of tests/unit/lexer/lexer_test.cpp.

#include <cstddef>
#include <cstdint>
#include <string_view>

#include "tether/core/arena.hpp"
#include "tether/core/limits.hpp"
#include "tether/lexer/lexer.hpp"

namespace tether::lexer {

namespace detail {

// Defined in hot/lexer/interner.cpp; the shared decode and classification
// helpers used by both literal scanners.
auto is_ident_start(char c) noexcept -> bool;
auto is_ident_continue(char c) noexcept -> bool;
auto decode_utf8_sequence(const char* data, std::size_t size, std::size_t offset, std::uint32_t& scalar) noexcept -> std::size_t;

constexpr std::size_t kEscapeCount = 7U;
constexpr char kEscapeNames[kEscapeCount] = {'n', 't', 'r', '\\', '"', '\'', '0'};
constexpr char kEscapeValues[kEscapeCount] = {'\n', '\t', '\r', '\\', '"', '\'', '\0'};

// CEP:WHAT: maps one escape follower character to its decoded byte value.
// CEP:WHY: string and char literals share one escape decoder so both scanning passes agree on width and value (TTH-002 section 5.6).
// CEP:STATUS: complete
// CEP:FAILURE: unsupported followers return false and leave decoded untouched; the caller emits lex_bad_escape.
// CEP:ASSUMES: the follower byte is inside the source bounds (callers check before calling).
// CEP:COST: O(1) scan of at most kEscapeCount entries.
// CEP:EVIDENCE: string escape and char escape cases of tests/unit/lexer/lexer_test.cpp.
auto escape_value(const char follower, char& decoded) noexcept -> bool {
    for (std::size_t i = 0U; i < kEscapeCount; i += 1U) {
        if (kEscapeNames[i] == follower) { decoded = kEscapeValues[i]; return true; }
    }
    return false;
}

}

// CEP:ID: LEXER-106
// CEP:WHAT: scans a double-quoted string literal, decoding the supported escapes and copying UTF-8 bytes verbatim, then interns the decoded value bytes in two bounded passes.
// CEP:WHY: string values must reach the parser as interned decoded bytes with exact ranges, and capacity breaches must be reported rather than truncated silently (TTH-002 sections 5.5 and 5.6).
// CEP:STATUS: complete
// CEP:FAILURE: an unterminated string at end of input, carriage return, or line feed emits lex_unterminated_string; unsupported escapes emit lex_bad_escape; decoded content beyond k_max_string_bytes, arena exhaustion, or interner exhaustion emits driver_capacity_exceeded.
// CEP:ASSUMES: the current byte is an opening double quote; string content contains no raw line breaks so cursor columns stay exact.
// CEP:COST: O(literal bytes) across two passes; the decode buffer is arena-reserved once per string.
// CEP:EVIDENCE: string escape, UTF-8, unterminated, and capacity cases of tests/unit/lexer/lexer_test.cpp.
auto Lexer::lex_string(tether::core::BumpArena& arena) noexcept -> Token {
    const Cursor start = cursor_;
    advance();
    const Cursor content = cursor_;
    std::size_t count = 0U;
    bool terminated = false;
    bool over_limit = false;
    while (cursor_.offset < cursor_.size) {
        const char c = peek();
        if (c == '"') { terminated = true; advance(); break; }
        if (c == '\n' || c == '\r') { break; }
        if (c == '\\') {
            if (cursor_.offset + 1U >= cursor_.size) { advance(); break; }
            const Cursor at_escape = cursor_;
            char decoded = '\0';
            const bool valid = detail::escape_value(cursor_.data[cursor_.offset + 1U], decoded);
            advance(); advance();
            if (!valid) { emit(tether::core::DiagId::lex_bad_escape, at_escape); }
            else if (count < tether::core::k_max_string_bytes) { count += 1U; }
            else if (!over_limit) { over_limit = true; emit(tether::core::DiagId::driver_capacity_exceeded, content); }
            continue;
        }
        std::uint32_t scalar = 0U;
        const std::size_t seq = detail::decode_utf8_sequence(cursor_.data, cursor_.size, cursor_.offset, scalar);
        if (seq == 0U) { const Cursor at = cursor_; advance(); emit(tether::core::DiagId::lex_unknown_character, at); continue; }
        for (std::size_t i = 0U; i < seq; i += 1U) { advance(); }
        if (count + seq <= tether::core::k_max_string_bytes) { count += seq; }
        else if (!over_limit) { over_limit = true; emit(tether::core::DiagId::driver_capacity_exceeded, content); }
    }
    const Cursor end = cursor_;
    std::uint32_t text_id = 0U;
    if (count > 0U) {
        char* buffer = static_cast<char*>(arena.allocate(count, 1U));
        if (buffer == nullptr) { emit(tether::core::DiagId::driver_capacity_exceeded, start); }
        else {
            cursor_ = content;
            std::size_t written = 0U;
            while (written < count && cursor_.offset < end.offset) {
                if (peek() == '\\') {
                    char decoded = '\0';
                    const bool valid = detail::escape_value(cursor_.data[cursor_.offset + 1U], decoded);
                    advance(); advance();
                    if (valid && written < count) { buffer[written] = decoded; written += 1U; }
                    continue;
                }
                std::uint32_t scalar = 0U;
                const std::size_t seq = detail::decode_utf8_sequence(cursor_.data, cursor_.size, cursor_.offset, scalar);
                if (seq == 0U) { advance(); continue; }
                for (std::size_t i = 0U; i < seq && written < count; i += 1U) { buffer[written] = cursor_.data[cursor_.offset + i]; written += 1U; }
                for (std::size_t i = 0U; i < seq; i += 1U) { advance(); }
            }
            cursor_ = end;
            text_id = interner_->intern(std::string_view{buffer, written}, arena);
            if (text_id == Interner::k_invalid_id) { text_id = 0U; emit(tether::core::DiagId::driver_capacity_exceeded, start); }
        }
    }
    if (!terminated) { emit(tether::core::DiagId::lex_unterminated_string, start); }
    Token token = make_token(TokenKind::string_literal, start);
    token.text_id = text_id;
    return token;
}

// CEP:ID: LEXER-107
// CEP:WHAT: scans every token introduced by a single quote: char literals with escapes or one UTF-8 scalar, and lifetime quotes whose interned name follows the quote.
// CEP:WHY: the quote character is ambiguous between char literals and lifetimes, so the scanner decides by content shape: one content character followed by a closing quote is a char, any other identifier-shaped content is a lifetime (TTH-002 sections 5.4 and 13.15).
// CEP:STATUS: complete
// CEP:FAILURE: an empty or multi-character char body emits lex_bad_escape; a char or escape missing its closing quote before a line break or end of input emits lex_unterminated_string; unsupported escapes emit lex_bad_escape; lifetime names beyond k_max_ident_bytes or interner exhaustion emit driver_capacity_exceeded.
// CEP:ASSUMES: the current byte is a single quote; char content contains no raw line breaks.
// CEP:COST: O(content bytes) with one bounded interner walk for lifetimes.
// CEP:EVIDENCE: char literal, lifetime, and quote-ambiguity cases of tests/unit/lexer/lexer_test.cpp.
auto Lexer::lex_char_literal(tether::core::BumpArena& arena) noexcept -> Token {
    const Cursor start = cursor_;
    advance();
    if (cursor_.offset >= cursor_.size || peek() == '\n' || peek() == '\r') {
        emit(tether::core::DiagId::lex_unterminated_string, start);
        return make_token(TokenKind::char_literal, start);
    }
    const char c = peek();
    if (c == '\'') {
        advance();
        emit(tether::core::DiagId::lex_bad_escape, start);
        return make_token(TokenKind::char_literal, start);
    }
    if (c == '\\') {
        const Cursor at_escape = cursor_;
        const bool bounded = cursor_.offset + 1U < cursor_.size;
        char decoded = '\0';
        const bool valid = bounded && detail::escape_value(cursor_.data[cursor_.offset + 1U], decoded);
        advance();
        if (bounded) { advance(); }
        if (bounded && !valid) { emit(tether::core::DiagId::lex_bad_escape, at_escape); }
        if (cursor_.offset >= cursor_.size || peek() != '\'') { emit(tether::core::DiagId::lex_unterminated_string, start); }
        else { advance(); }
        Token token = make_token(TokenKind::char_literal, start);
        token.char_value = valid ? static_cast<std::uint32_t>(static_cast<unsigned char>(decoded)) : 0U;
        return token;
    }
    if (detail::is_ident_start(c)) {
        const Cursor content = cursor_;
        while (detail::is_ident_continue(peek())) { advance(); }
        std::size_t length = cursor_.offset - content.offset;
        if (length > tether::core::k_max_ident_bytes) { length = tether::core::k_max_ident_bytes; emit(tether::core::DiagId::driver_capacity_exceeded, start); }
        if (peek() == '\'' && length == 1U) {
            advance();
            Token token = make_token(TokenKind::char_literal, start);
            token.char_value = static_cast<std::uint32_t>(static_cast<unsigned char>(cursor_.data[content.offset]));
            return token;
        }
        if (peek() == '\'') {
            advance();
            emit(tether::core::DiagId::lex_bad_escape, start);
            return make_token(TokenKind::char_literal, start);
        }
        // Lifetime text interns with its leading quote so identifiers like `f`
        // never share an id with the lifetime vocabulary (TTH-002-OQ-002).
        char lifetime_buffer[tether::core::k_max_ident_bytes + 1U];
        lifetime_buffer[0U] = '\'';
        const std::size_t lifetime_length = length < tether::core::k_max_ident_bytes
            ? length : tether::core::k_max_ident_bytes;
        for (std::size_t index = 0U; index < lifetime_length; ++index) {
            lifetime_buffer[index + 1U] = cursor_.data[content.offset + index];
        }
        const std::string_view text{lifetime_buffer, lifetime_length + 1U};
        Token token = make_token(TokenKind::lifetime_quote, start);
        token.text_id = interner_->intern(text, arena);
        if (token.text_id == Interner::k_invalid_id) { token.text_id = 0U; emit(tether::core::DiagId::driver_capacity_exceeded, start); }
        return token;
    }
    std::uint32_t scalar = 0U;
    const std::size_t seq = detail::decode_utf8_sequence(cursor_.data, cursor_.size, cursor_.offset, scalar);
    if (seq == 0U) { const Cursor at = cursor_; advance(); emit(tether::core::DiagId::lex_bad_escape, at); }
    else {
        for (std::size_t i = 0U; i < seq; i += 1U) { advance(); }
        if (peek() == '\'') { advance(); } else { emit(tether::core::DiagId::lex_unterminated_string, start); }
    }
    Token token = make_token(TokenKind::char_literal, start);
    token.char_value = scalar;
    return token;
}

}
