// CEP:FILE: include/tether/lexer/token.hpp
// CEP:WHAT: Token kinds and the token record produced by the Tether lexer (TTH-002 sections 3 through 6).
// CEP:WHY: Parsing consumes a deterministic token stream; every literal carries its explicit type suffix because Tether has no default integer type (TTH-003).
// CEP:CLASS: CC
// CEP:STATUS: complete
// CEP:FAILURE: none; value types only, malformed input becomes a diagnostic at lex time.
// CEP:ASSUMES: identifier and string bytes are interned and referenced by 32-bit ids.
// CEP:COST: 24 bytes per token; no heap use per token.
// CEP:EVIDENCE: lexer conformance tests LEX-001 through LEX-006.

#pragma once

#include <cstdint>

#include "tether/core/source.hpp"

namespace tether::lexer {

enum class TokenKind : std::uint16_t {
    end_of_file = 0,
    identifier,
    integer_literal,
    float_literal,
    char_literal,
    string_literal,
    bool_literal_true,
    bool_literal_false,
    null_literal,

    // Keywords (TTH-002 section 4).
    keyword_fn, keyword_let, keyword_const, keyword_static, keyword_type,
    keyword_struct, keyword_enum, keyword_union, keyword_trait, keyword_impl,
    keyword_mod, keyword_use, keyword_module, keyword_import,
    keyword_pub, keyword_if, keyword_else,
    keyword_match, keyword_while, keyword_loop, keyword_for, keyword_in,
    keyword_break, keyword_continue, keyword_return, keyword_defer,
    keyword_unsafe, keyword_extern, keyword_as, keyword_self, keyword_ref,
    keyword_move, keyword_copy, keyword_mut, keyword_dyn, keyword_where,
    keyword_effects, keyword_drop, keyword_underscore,

    // Reserved but rejected (TTH-017 section 16).
    keyword_macro, keyword_async, keyword_await, keyword_pinned, keyword_typeof, keyword_var,

    // Punctuation and operators (TTH-002 section 6).
    plus, minus, star, slash, percent,
    caret, amp, pipe, tilde, bang,
    shift_left, shift_right,
    and_and, or_or,
    eq, not_equal, lt, gt, le, ge,
    assign, plus_assign, minus_assign, star_assign, slash_assign, percent_assign,
    amp_assign, pipe_assign, caret_assign, shift_left_assign, shift_right_assign,
    arrow, fat_arrow, question, question_question, dot, dot_dot, dot_dot_eq, comma, colon,
    double_colon, semicolon, hash, at_sign, dollar, paren_l, paren_r, brace_l, brace_r,
    bracket_l, bracket_r, lifetime_quote,
};

enum class LiteralSuffix : std::uint8_t {
    none = 0,
    u8, u16, u32, u64, usize,
    i8, i16, i32, i64, isize,
    f32, f64,
};

struct Token {
    TokenKind kind = TokenKind::end_of_file;
    LiteralSuffix suffix = LiteralSuffix::none;
    std::uint32_t text_id = 0;
    std::uint64_t integer_value = 0;
    double float_value = 0.0;
    std::uint32_t char_value = 0;
    tether::core::SourceRange range{};
};

[[nodiscard]] auto suffix_bit_width(LiteralSuffix suffix) noexcept -> std::uint8_t;
[[nodiscard]] auto suffix_is_signed(LiteralSuffix suffix) noexcept -> bool;
[[nodiscard]] auto suffix_is_floating(LiteralSuffix suffix) noexcept -> bool;

}

// CEP:ID: LEXER-002
