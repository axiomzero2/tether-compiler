// CEP:FILE: include/tether/lexer/lexer.hpp
// CEP:WHAT: Lexer and byte interner over a UTF-8 source view (TTH-002 sections 2 through 6).
// CEP:WHY: The parser requires a deterministic, bounded token stream with source positions and interned text.
// CEP:CLASS: CC
// CEP:STATUS: complete
// CEP:FAILURE: emits lex_* diagnostics through the sink and continues to end_of_file; never throws, never allocates after reserve.
// CEP:ASSUMES: source bytes are valid UTF-8 overall; invalid bytes are rejected with lex_unknown_character; identifiers are ASCII-only per TTH-002.
// CEP:COST: O(source bytes) single pass; O(1) per token; interner is a bounded open-addressing table reserved at construction.
// CEP:EVIDENCE: conformance tests LEX-001 through LEX-006; bench benches/hot/lexer_bench.cpp.

#pragma once

#include <span>
#include <string_view>

#include "tether/core/arena.hpp"
#include "tether/core/diag.hpp"
#include "tether/core/limits.hpp"
#include "tether/lexer/token.hpp"

namespace tether::lexer {

class Interner {
public:
    Interner() noexcept = default;

    auto reserve(tether::core::BumpArena& arena, std::size_t max_entries) noexcept -> bool;
    [[nodiscard]] auto intern(std::string_view text, tether::core::BumpArena& arena) noexcept -> std::uint32_t;
    [[nodiscard]] auto view(std::uint32_t id) const noexcept -> std::string_view;
    [[nodiscard]] auto size() const noexcept -> std::uint32_t { return count_; }
    [[nodiscard]] auto exhausted() const noexcept -> bool { return exhausted_; }

    static constexpr std::uint32_t k_invalid_id = 0xFFFFFFFFU;

private:
    struct Entry {
        const char* bytes = nullptr;
        std::uint32_t length = 0;
        std::uint32_t id = 0;
        std::uint32_t next = 0;
    };

    tether::core::BumpArena* arena_ = nullptr;
    std::uint32_t* buckets_ = nullptr;
    Entry* entries_ = nullptr;
    std::size_t bucket_count_ = 0;
    std::size_t entry_capacity_ = 0;
    std::uint32_t count_ = 0;
    bool exhausted_ = false;
};

class Lexer {
public:
    Lexer(std::string_view source, tether::core::BumpArena& arena,
          Interner& interner, tether::core::DiagSink& sink,
          std::uint32_t file_id = 0) noexcept;

    [[nodiscard]] auto next(tether::core::BumpArena& arena) noexcept -> tether::lexer::Token;

    [[nodiscard]] auto position() const noexcept -> tether::core::Position;
    [[nodiscard]] auto error_count() const noexcept -> std::uint32_t;

private:
    struct Cursor {
        const char* data = nullptr;
        std::size_t size = 0;
        std::size_t offset = 0;
        std::uint32_t line = 1;
        std::uint32_t column = 1;
        std::uint32_t file = 0;
    };

    auto advance() noexcept -> char;
    auto peek(std::size_t ahead = 0) const noexcept -> char;
    auto skip_whitespace_and_comments() noexcept -> void;
    auto lex_identifier_or_keyword(tether::core::BumpArena& arena) noexcept -> Token;
    auto lex_number(tether::core::BumpArena& arena) noexcept -> Token;
    auto lex_string(tether::core::BumpArena& arena) noexcept -> Token;
    auto lex_char_literal(tether::core::BumpArena& arena) noexcept -> Token;
    auto lex_punctuation() noexcept -> Token;
    auto make_token(TokenKind kind, const Cursor& start) const noexcept -> Token;
    auto emit(tether::core::DiagId id, const Cursor& at, tether::core::Severity severity =
                  tether::core::Severity::error) noexcept -> void;

    Cursor cursor_{};
    tether::core::BumpArena* arena_ = nullptr;
    tether::core::DiagSink* sink_ = nullptr;
    Interner* interner_ = nullptr;
    std::uint32_t errors_ = 0;
};

}

// CEP:ID: LEXER-003
