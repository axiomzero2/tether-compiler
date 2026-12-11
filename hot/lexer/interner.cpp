// CEP:FILE: hot/lexer/interner.cpp
// CEP:WHAT: The bounded interner over arena-reserved tables plus the shared pure lexical tables and decoders (keyword map, suffix map, UTF-8 sequence decode, identifier classification) and the public suffix classification helpers. The string and char literal scanners that feed the interner live in lexer_literal.cpp.
// CEP:WHY: CEP-0 hot code forbids heap allocation after reservation, so interner storage is carved from the BumpArena up front; the shared tables and the public suffix_bit_width/suffix_is_signed/suffix_is_floating helpers live beside it so both hot translation units stay within the per-file bound while sharing one byte-exact definition set.
// CEP:CLASS: CEP-0
// CEP:STATUS: complete
// CEP:FAILURE: reserve returns false when the arena cannot hold the requested tables or the request exceeds k_max_interner_entries; intern returns k_invalid_id and sets exhausted_ when the table or arena is full or the text exceeds k_max_string_bytes; view returns an empty view for unknown ids; the decoders return zero width or the end_of_file sentinel for malformed input so callers always advance; no exception paths exist.
// CEP:ASSUMES: reserve is called once before first use with the arena that also serves allocation during interning; ids are 1-based so zero means no text; single-threaded use; the shared detail helpers declared in hot/lexer/lexer.cpp match these definitions token for token.
// CEP:COST: O(1) expected per intern via FNV-1a hashing with bounded chain walks; O(n) zero-fill at reserve; pure table scans otherwise; no heap traffic.
// CEP:EVIDENCE: interner uniqueness, round-trip, and exhaustion cases plus the keyword and identifier cases of tests/unit/lexer/lexer_test.cpp.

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

constexpr KeywordEntry kKeywords[] = {
    {"fn", TokenKind::keyword_fn, false}, {"let", TokenKind::keyword_let, false}, {"const", TokenKind::keyword_const, false},
    {"static", TokenKind::keyword_static, false}, {"type", TokenKind::keyword_type, false}, {"struct", TokenKind::keyword_struct, false},
    {"enum", TokenKind::keyword_enum, false}, {"union", TokenKind::keyword_union, false}, {"trait", TokenKind::keyword_trait, false},
    {"impl", TokenKind::keyword_impl, false}, {"mod", TokenKind::keyword_mod, false}, {"use", TokenKind::keyword_use, false},
    {"module", TokenKind::keyword_module, false}, {"import", TokenKind::keyword_import, false},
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

}
