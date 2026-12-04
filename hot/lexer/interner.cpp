// CEP:FILE: hot/lexer/interner.cpp
// CEP:WHAT: The bounded interner over arena-reserved tables, the shared pure lexical tables and decoders (keyword map, suffix map, escape map, UTF-8 sequence decode, identifier classification), the public suffix classification helpers, and the string and char literal scanners whose decoded text feeds that interner.
// CEP:WHY: CEP-0 hot code forbids heap allocation after reservation, so interner storage is carved from the BumpArena up front; the shared tables and the public suffix_bit_width/suffix_is_signed/suffix_is_floating helpers live beside it and the literal scanners follow, so both hot translation units stay within the per-file bound while sharing one byte-exact definition set.
// CEP:CLASS: CEP-0
// CEP:STATUS: complete
// CEP:FAILURE: reserve returns false when the arena cannot hold the requested tables or the request exceeds k_max_interner_entries; intern returns k_invalid_id and sets exhausted_ when the table or arena is full or the text exceeds k_max_string_bytes; view returns an empty view for unknown ids; the literal scanners emit lex_* diagnostics and the decoders return zero width or false for malformed input so callers always advance; no exception paths exist.
// CEP:ASSUMES: reserve is called once before first use with the arena that also serves allocation during interning; ids are 1-based so zero means no text; single-threaded use; the five shared detail helpers declared in hot/lexer/lexer.cpp match these definitions token for token.
// CEP:COST: O(1) expected per intern via FNV-1a hashing with bounded chain walks; O(n) zero-fill at reserve; O(literal bytes) per scanned string or char; pure table scans otherwise; no heap traffic.
// CEP:EVIDENCE: interner uniqueness, round-trip, and exhaustion cases plus the keyword, escape, string, char, and identifier cases of tests/unit/lexer/lexer_test.cpp.

#include <cstddef>
#include <cstdint>
#include <string_view>

#include "tether/core/arena.hpp"
#include "tether/core/limits.hpp"
#include "tether/lexer/lexer.hpp"

namespace tether::lexer {
namespace {

constexpr std::uint64_t kFnvOffsetBasis = 14695981039346656037ULL;
constexpr std::uint64_t kFnvPrime = 1099511628211ULL;
constexpr std::size_t kMinBucketCount = 16U;
constexpr std::size_t kBucketShiftMax = 62U;
constexpr std::size_t kBucketCountCap = std::size_t{1} << kBucketShiftMax;

// CEP:WHAT: computes the FNV-1a 64-bit hash of a byte view for bucket selection.
// CEP:WHY: interner lookups need a deterministic allocation-free hash so repeated compiles produce identical interned ids.
// CEP:STATUS: complete
// CEP:FAILURE: none; pure computation with no failure path.
// CEP:ASSUMES: text bytes may be arbitrary UTF-8 or ASCII.
// CEP:COST: O(text bytes).
// CEP:EVIDENCE: interner determinism assertions in tests/unit/lexer/lexer_test.cpp.
auto fnv1a_hash(const std::string_view text) noexcept -> std::uint64_t {
    std::uint64_t hash = kFnvOffsetBasis;
    for (const char c : text) {
        hash ^= static_cast<std::uint8_t>(c);
        hash *= kFnvPrime;
    }
    return hash;
}

}

// CEP:ID: LEXER-100
// CEP:WHAT: reserves the entry array and the power-of-two bucket array for at most max_entries interned texts from the arena and zeroes the buckets.
// CEP:WHY: the lexer must know upfront that interning cannot grow without bound; every failure to reserve is a hard, visible capacity result (Law 7).
// CEP:STATUS: complete
// CEP:FAILURE: returns false when max_entries is zero, exceeds k_max_interner_entries, or either arena allocation fails; on failure the interner stays unusable and every later intern returns k_invalid_id.
// CEP:ASSUMES: called before any intern call; the arena outlives the interner.
// CEP:COST: O(bucket count) zero-fill plus two arena allocations at reserve time.
// CEP:EVIDENCE: interner reserve, round-trip, and exhaustion cases of tests/unit/lexer/lexer_test.cpp.
auto Interner::reserve(tether::core::BumpArena& arena, const std::size_t max_entries) noexcept -> bool {
    if (max_entries == 0U || max_entries > tether::core::k_max_interner_entries) { return false; }
    std::size_t buckets = kMinBucketCount;
    while (buckets < max_entries && buckets < kBucketCountCap) { buckets <<= 1U; }
    Entry* entries = static_cast<Entry*>(arena.allocate(max_entries * sizeof(Entry), alignof(Entry)));
    std::uint32_t* bucket_slots = static_cast<std::uint32_t*>(arena.allocate(buckets * sizeof(std::uint32_t), alignof(std::uint32_t)));
    if (entries == nullptr || bucket_slots == nullptr) { return false; }
    for (std::size_t i = 0U; i < buckets; i += 1U) { bucket_slots[i] = 0U; }
    entries_ = entries;
    buckets_ = bucket_slots;
    bucket_count_ = buckets;
    entry_capacity_ = max_entries;
    arena_ = &arena;
    count_ = 0U;
    exhausted_ = false;
    return true;
}

// CEP:ID: LEXER-101
// CEP:WHAT: interns one byte view: returns the existing id for equal text, otherwise stores the bytes and a chained entry in the reserved tables and returns the fresh id.
// CEP:WHY: identical identifier, string, and lifetime text must share one storage location so token text ids can be compared and viewed cheaply.
// CEP:STATUS: complete
// CEP:FAILURE: returns k_invalid_id and sets exhausted_ when the interner was never reserved, the text exceeds k_max_string_bytes, the entry table is full, or the arena cannot hold the bytes; returns 0 for an empty view so zero keeps meaning no text.
// CEP:ASSUMES: text bytes remain valid only until copied; the arena passed here matches the reserve arena.
// CEP:COST: O(text bytes) expected, one arena allocation per new entry.
// CEP:EVIDENCE: interner uniqueness, round-trip, and exhaustion cases of tests/unit/lexer/lexer_test.cpp.
auto Interner::intern(const std::string_view text, tether::core::BumpArena& arena) noexcept -> std::uint32_t {
    if (text.empty()) { return 0U; }
    if (buckets_ == nullptr || entries_ == nullptr || text.size() > tether::core::k_max_string_bytes) {
        exhausted_ = true;
        return k_invalid_id;
    }
    const std::uint64_t hash = fnv1a_hash(text);
    const std::size_t bucket = static_cast<std::size_t>(hash & (bucket_count_ - 1U));
    std::uint32_t slot = buckets_[bucket];
    while (slot != 0U) {
        const Entry& entry = entries_[slot - 1U];
        if (entry.length == text.size() && std::string_view{entry.bytes, entry.length} == text) { return entry.id; }
        slot = entry.next;
    }
    if (count_ >= entry_capacity_) { exhausted_ = true; return k_invalid_id; }
    char* store = static_cast<char*>(arena.allocate(text.size(), 1U));
    if (store == nullptr) { exhausted_ = true; return k_invalid_id; }
    for (std::size_t i = 0U; i < text.size(); i += 1U) { store[i] = text[i]; }
    Entry& fresh = entries_[count_];
    fresh = Entry{store, static_cast<std::uint32_t>(text.size()), count_ + 1U, buckets_[bucket]};
    buckets_[bucket] = fresh.id;
    count_ += 1U;
    return fresh.id;
}

// CEP:WHAT: returns the interned byte view for an id, or an empty view for zero, out-of-range, or never-reserved ids.
// CEP:WHY: the parser and later stages must be able to print token text without owning storage.
// CEP:STATUS: complete
// CEP:FAILURE: none for callers; unknown ids yield an empty view rather than a fault.
// CEP:ASSUMES: ids come from intern calls on this interner.
// CEP:COST: O(1) per call.
// CEP:EVIDENCE: interner round-trip cases of tests/unit/lexer/lexer_test.cpp.
auto Interner::view(const std::uint32_t id) const noexcept -> std::string_view {
    if (id == 0U || id > count_ || entries_ == nullptr) { return std::string_view{}; }
    const Entry& entry = entries_[id - 1U];
    return std::string_view{entry.bytes, entry.length};
}

namespace detail {

struct KeywordEntry {
    std::string_view text;
    TokenKind kind;
    bool reserved;
};

struct SuffixNameEntry {
    std::string_view text;
    LiteralSuffix suffix;
};

constexpr std::size_t kSuffixIdCount = 13U;
static_assert(static_cast<std::size_t>(LiteralSuffix::f64) == kSuffixIdCount - 1U, "suffix enumerator values must stay contiguous for the lookup tables");
constexpr SuffixNameEntry kSuffixNames[] = {
    {"u8", LiteralSuffix::u8}, {"u16", LiteralSuffix::u16}, {"u32", LiteralSuffix::u32}, {"u64", LiteralSuffix::u64},
    {"usize", LiteralSuffix::usize}, {"i8", LiteralSuffix::i8}, {"i16", LiteralSuffix::i16}, {"i32", LiteralSuffix::i32},
    {"i64", LiteralSuffix::i64}, {"isize", LiteralSuffix::isize}, {"f32", LiteralSuffix::f32}, {"f64", LiteralSuffix::f64},
};
constexpr std::uint8_t kSuffixWidthById[kSuffixIdCount] = {0U, 8U, 16U, 32U, 64U, 64U, 8U, 16U, 32U, 64U, 64U, 32U, 64U};
constexpr bool kSuffixSignedById[kSuffixIdCount] = {false, false, false, false, false, false, true, true, true, true, true, false, false};
constexpr bool kSuffixFloatingById[kSuffixIdCount] = {false, false, false, false, false, false, false, false, false, false, false, true, true};

// CEP:WHAT: scans the suffix-name table and yields the suffix, or none when the name is no known suffix.
// CEP:WHY: every numeric literal must carry an explicit suffix from the closed set (TTH-002 section 5, TTH-003-OQ-007).
// CEP:STATUS: complete
// CEP:FAILURE: none for callers; unknown names yield LiteralSuffix::none.
// CEP:ASSUMES: the name is the identifier run that followed the underscore separator.
// CEP:COST: O(table size) per call.
// CEP:EVIDENCE: float suffix and invalid-suffix cases of tests/unit/lexer/lexer_test.cpp.
auto lookup_suffix(const std::string_view name) noexcept -> LiteralSuffix {
    for (const SuffixNameEntry& entry : kSuffixNames) {
        if (entry.text == name) { return entry.suffix; }
    }
    return LiteralSuffix::none;
}

constexpr std::uint8_t kUtf8SeqTwo = 2U, kUtf8SeqThree = 3U, kUtf8SeqFour = 4U;
constexpr std::uint8_t kUtf8ContMin = 0x80U, kUtf8ContMax = 0xBFU;
constexpr std::uint8_t kUtf8LeadTwoMin = 0xC2U, kUtf8LeadThreeMin = 0xE0U, kUtf8LeadFourMin = 0xF0U;
constexpr std::uint8_t kUtf8MaskTwo = 0x1FU, kUtf8MaskThree = 0x0FU, kUtf8MaskFour = 0x07U, kUtf8MaskCont = 0x3FU;
constexpr std::uint32_t kUtf8Shift = 6U;
constexpr std::uint32_t kUtf8SurrogateMin = 0xD800U, kUtf8SurrogateMax = 0xDFFFU;
constexpr std::size_t kEscapeCount = 7U;
constexpr char kEscapeNames[kEscapeCount] = {'n', 't', 'r', '\\', '"', '\'', '0'};
constexpr char kEscapeValues[kEscapeCount] = {'\n', '\t', '\r', '\\', '"', '\'', '\0'};

constexpr KeywordEntry kKeywords[] = {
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

// CEP:WHAT: scans the keyword table and yields the token kind with its reserved flag, or end_of_file when the text is no keyword.
// CEP:WHY: identifier scanning must map reserved words to tokens and never to identifiers (TTH-002 section 4, TTH-017 section 16).
// CEP:STATUS: complete
// CEP:FAILURE: none for callers; unknown texts yield the end_of_file sentinel and leave the flag false.
// CEP:ASSUMES: reserved is a writable bool provided by the caller.
// CEP:COST: O(table size) per call.
// CEP:EVIDENCE: keyword coverage and reserved-rejection cases of tests/unit/lexer/lexer_test.cpp.
auto lookup_keyword(const std::string_view text, bool& reserved) noexcept -> TokenKind {
    for (const KeywordEntry& entry : kKeywords) {
        if (entry.text == text) { reserved = entry.reserved; return entry.kind; }
    }
    return TokenKind::end_of_file;
}

auto is_ident_start(const char c) noexcept -> bool { return (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || c == '_'; }
auto is_ident_continue(const char c) noexcept -> bool { return is_ident_start(c) || (c >= '0' && c <= '9'); }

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

// CEP:ID: LEXER-102
// CEP:WHAT: measures one UTF-8 sequence at an offset, rejecting overlong leads, stray continuation bytes, truncated sequences, and surrogate encodings, and writes the decoded scalar value.
// CEP:WHY: identifiers must stop at non-ASCII bytes with a lex_unicode_identifier diagnostic (LEX-002) while strings copy multibyte text verbatim, and both need the same strict sequence width.
// CEP:STATUS: complete
// CEP:FAILURE: returns a width of zero for a malformed or truncated sequence; the caller consumes one byte and emits its own diagnostic, so scanning always advances.
// CEP:ASSUMES: offset may equal size; data and size describe the whole source; source is UTF-8 per the lexer contract.
// CEP:COST: O(1), bounded by a four-byte sequence.
// CEP:EVIDENCE: LEX-002 plus the UTF-8 string and char cases of tests/unit/lexer/lexer_test.cpp.
auto decode_utf8_sequence(const char* data, const std::size_t size, const std::size_t offset, std::uint32_t& scalar) noexcept -> std::size_t {
    scalar = 0U;
    if (offset >= size) { return 0U; }
    const auto lead = static_cast<std::uint8_t>(data[offset]);
    if (lead < kUtf8ContMin) { scalar = lead; return 1U; }
    const std::size_t length = lead >= kUtf8LeadFourMin ? kUtf8SeqFour : lead >= kUtf8LeadThreeMin ? kUtf8SeqThree : lead >= kUtf8LeadTwoMin ? kUtf8SeqTwo : 0U;
    if (length == 0U || offset + length > size) { return 0U; }
    std::uint32_t value = lead >= kUtf8LeadFourMin ? static_cast<std::uint32_t>(lead & kUtf8MaskFour)
        : lead >= kUtf8LeadThreeMin ? static_cast<std::uint32_t>(lead & kUtf8MaskThree) : static_cast<std::uint32_t>(lead & kUtf8MaskTwo);
    for (std::size_t i = 1U; i < length; i += 1U) {
        const auto cont = static_cast<std::uint8_t>(data[offset + i]);
        if (cont < kUtf8ContMin || cont > kUtf8ContMax) { return 0U; }
        value = (value << kUtf8Shift) | static_cast<std::uint32_t>(cont & kUtf8MaskCont);
    }
    if (value >= kUtf8SurrogateMin && value <= kUtf8SurrogateMax) { return 0U; }
    scalar = value;
    return length;
}

}

// The public suffix classifiers declared in include/tether/lexer/token.hpp; the detail tables above are the
// single definition set shared with the numeric-literal scanner in hot/lexer/lexer.cpp.
auto suffix_bit_width(const LiteralSuffix suffix) noexcept -> std::uint8_t {
    return static_cast<std::size_t>(suffix) < detail::kSuffixIdCount ? detail::kSuffixWidthById[static_cast<std::size_t>(suffix)] : std::uint8_t{0};
}

auto suffix_is_signed(const LiteralSuffix suffix) noexcept -> bool {
    return static_cast<std::size_t>(suffix) < detail::kSuffixIdCount ? detail::kSuffixSignedById[static_cast<std::size_t>(suffix)] : false;
}

auto suffix_is_floating(const LiteralSuffix suffix) noexcept -> bool {
    return static_cast<std::size_t>(suffix) < detail::kSuffixIdCount ? detail::kSuffixFloatingById[static_cast<std::size_t>(suffix)] : false;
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

