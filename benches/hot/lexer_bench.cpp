// CEP:FILE: benches/hot/lexer_bench.cpp
// CEP:WHAT: hot lexer throughput benchmark over a deterministic synthetic 4 MiB Tether corpus: identifiers, suffixed integers and floats, operators, keywords, line and block comments, strings with escapes, and char and lifetime forms, timed with one warmup and five measured full lexes.
// CEP:WHY: the lexer is CEP-0 hot code with a no-allocation-after-reserve contract; a fixed corpus and steady-clock timing give reproducible tokens-per-second and MiB-per-second evidence for every change (CEP&CC chapter 13.1).
// CEP:CLASS: CC
// CEP:STATUS: complete
// CEP:FAILURE: any nonzero diagnostic count aborts through the assert contract and main returns nonzero; a failed interner reservation aborts as well.
// CEP:ASSUMES: the corpus builder is deterministic (no random source, no clock); every literal carries a valid suffix so the error count stays zero; the arena buffer is reserved once before timing.
// CEP:COST: one corpus build, then kRunCount+1 full lexes bounded by the arena reservation; no heap traffic inside a lex beyond the shared arena.
// CEP:EVIDENCE: the summary block reports corpus bytes, token count, error count, and best and median throughput of the measured runs.

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "tether/core/arena.hpp"
#include "tether/core/diag_sink.hpp"
#include "tether/lexer/lexer.hpp"

namespace {

using tether::core::BumpArena;
using tether::core::CountingSink;
using tether::lexer::Interner;
using tether::lexer::Lexer;
using tether::lexer::Token;
using tether::lexer::TokenKind;

constexpr std::size_t kBytesPerMebibyte = 1048576U;
constexpr std::size_t kCorpusMebibytes = 4U;
constexpr std::size_t kCorpusBytes = kCorpusMebibytes * kBytesPerMebibyte;
constexpr std::size_t kArenaMebibytes = 16U;
constexpr std::size_t kArenaBytes = kArenaMebibytes * kBytesPerMebibyte;
constexpr std::size_t kInternerEntries = 4096U;
constexpr std::size_t kRunCount = 5U;
constexpr std::size_t kMedianIndex = 2U;
constexpr std::size_t kMaxLineBytes = 128U;

// Line shapes: $n name, $m second name, $u u32 literal, $U u64 literal,
// $i i64 literal, $f f64 literal, $s string literal. Every shape is a full
// source line that lexes without diagnostics.
constexpr std::string_view kLineShapes[] = {
    "let $n: u32 = $u + $u;\n",
    "let mut $n: u64 = $U * $U;\n",
    "if ($n < $u) { $n = $n + $u; }\n",
    "match $n { $u => { return $n; } _ => { return $u; } }\n",
    "while ($n > $u) { $n = $n - $u; }\n",
    "let $n: f64 = $f / $f;\n",
    "// review $n against $u before the merge\n",
    "/* bounds: $n covers $u */\n",
    "let $n: &'a str = $s;\n",
    "let $n: char = 'c';\n",
    "fn $n($m: u32) -> u32 effects { panic } { return $m; }\n",
    "let $n: i64 = $i << $u;\n",
    "$n &= $u;\n",
    "let $n: u32 = $n ^ $u & $u | $u;\n",
    "let $n: bool = $n && ($n || false);\n",
    "defer end_borrow($n);\n",
    "let $n: usize = size_of(u32);\n",
};

constexpr std::string_view kNamePool[] = {
    "alpha_cell", "buffer_index", "total_count", "frame_base", "scan_cursor",
    "queue_head", "cache_line", "page_index", "token_start", "region_span",
    "slot_mask", "hash_seed", "ring_tail", "wave_front", "state_word",
    "packet_id", "buffer_size", "guard_value", "limit_word", "offset_row",
    "grid_node", "merge_key", "event_tag", "lane_id",
};

constexpr std::string_view kU32Pool[] = {
    "0_u32", "1_u32", "77_u32", "255_u32", "1024_u32",
    "4096_u32", "65535_u32", "1048576_u32", "2147483647_u32", "4294967295_u32",
};

constexpr std::string_view kU64Pool[] = {
    "1_u64", "42_u64", "9007199254740993_u64", "4294967296_u64", "18446744073709551615_u64",
};

constexpr std::string_view kI64Pool[] = {
    "0_i64", "1_i64", "42_i64", "2147483648_i64", "9223372036854775807_i64",
};

constexpr std::string_view kF64Pool[] = {
    "1.5_f64", "0.25_f64", "3.14159_f64", "2.5e10_f64", "1e3_f64",
};

constexpr std::string_view kStringPool[] = {
    "\"alpha\\tbeta\"", "\"row,cell\\n\"", "\"value=\\\"7\\\"\"",
    "\"\\\\path\\\\to\\\\cell\"", "\"quiet\\0\"",
};

constexpr std::size_t kNameOffset = 7U;

// CEP:WHAT: appends one line shape with pool entries selected by the line index.
// CEP:WHY: the corpus must be a pure function of the line index so every build produces identical bytes without a random source.
// CEP:STATUS: complete
// CEP:FAILURE: none; unknown placeholder codes copy through verbatim.
// CEP:ASSUMES: the shape contains only ASCII and well-formed $-placeholders.
// CEP:COST: O(shape bytes).
// CEP:EVIDENCE: byte-identical corpora across builds.
// CEP:ID: BENCH-100
auto append_line(std::string& corpus, std::string_view shape, std::size_t index) -> void {
    for (std::size_t offset = 0U; offset < shape.size(); offset += 1U) {
        if (shape[offset] != '$' || offset + 1U >= shape.size()) {
            corpus.push_back(shape[offset]);
            continue;
        }
        const char code = shape[offset + 1U];
        offset += 1U;
        switch (code) {
        case 'n':
            corpus.append(kNamePool[index % (sizeof(kNamePool) / sizeof(kNamePool[0]))]);
            break;
        case 'm':
            corpus.append(kNamePool[(index + kNameOffset) % (sizeof(kNamePool) / sizeof(kNamePool[0]))]);
            break;
        case 'u':
            corpus.append(kU32Pool[index % (sizeof(kU32Pool) / sizeof(kU32Pool[0]))]);
            break;
        case 'U':
            corpus.append(kU64Pool[index % (sizeof(kU64Pool) / sizeof(kU64Pool[0]))]);
            break;
        case 'i':
            corpus.append(kI64Pool[index % (sizeof(kI64Pool) / sizeof(kI64Pool[0]))]);
            break;
        case 'f':
            corpus.append(kF64Pool[index % (sizeof(kF64Pool) / sizeof(kF64Pool[0]))]);
            break;
        case 's':
            corpus.append(kStringPool[index % (sizeof(kStringPool) / sizeof(kStringPool[0]))]);
            break;
        default:
            corpus.push_back(code);
            break;
        }
    }
}

// CEP:WHAT: builds the synthetic corpus by cycling the line shapes until the byte budget is reached.
// CEP:WHY: a fixed, realistic mix of token classes at a fixed size makes throughput comparable across runs and machines.
// CEP:STATUS: complete
// CEP:FAILURE: none; the result is at most kCorpusBytes and always ends on a line boundary.
// CEP:ASSUMES: every expanded line is at most kMaxLineBytes so the loop terminates at the budget.
// CEP:COST: O(kCorpusBytes).
// CEP:EVIDENCE: the corpus_bytes field of the summary block.
// CEP:ID: BENCH-101
auto generate_corpus() -> std::string {
    constexpr std::size_t kShapeCount = sizeof(kLineShapes) / sizeof(kLineShapes[0]);
    std::string corpus{};
    corpus.reserve(kCorpusBytes + kMaxLineBytes);
    std::size_t index = 0U;
    while (corpus.size() + kMaxLineBytes <= kCorpusBytes) {
        append_line(corpus, kLineShapes[index % kShapeCount], index);
        index += 1U;
    }
    return corpus;
}

// CEP:WHAT: lexes the whole corpus once with a fresh interner and sink over the shared arena.
// CEP:WHY: one full lex is the measured unit; the interner reservation and the token scan are the same work a compiler run performs.
// CEP:STATUS: complete
// CEP:FAILURE: reports ok=false when the interner cannot reserve; diagnostics are counted into errors for the caller's exit decision.
// CEP:ASSUMES: the arena has room for one more interner table set and the corpus string decode buffers.
// CEP:COST: O(corpus bytes) with arena-only allocation.
// CEP:EVIDENCE: the tokens and errors fields of the summary block.
// CEP:ID: BENCH-102
struct LexResult {
    bool ok = false;
    std::uint64_t tokens = 0U;
    std::uint32_t errors = 0U;
};

// CEP:WHAT: lexes the corpus once over the shared arena with a fresh interner and counting sink.
// CEP:WHY: one full lex is the measured unit and the fresh interner is part of the measured cost.
// CEP:STATUS: complete
// CEP:FAILURE: reports ok=false when the interner cannot reserve; diagnostics count into errors.
// CEP:ASSUMES: the arena holds one more interner table; the corpus view outlives the call.
// CEP:COST: O(corpus bytes) with arena-only allocation.
// CEP:EVIDENCE: the tokens and errors fields of the summary block.
// CEP:ID: BENCH-100
auto lex_once(std::string_view corpus, BumpArena& arena) -> LexResult {
    LexResult result{};
    Interner interner{};
    CountingSink sink{};
    result.ok = interner.reserve(arena, kInternerEntries);
    Lexer lexer(corpus, arena, interner, sink);
    while (true) {
        const Token token = lexer.next(arena);
        result.tokens += 1U;
        if (token.kind == TokenKind::end_of_file) {
            break;
        }
    }
    result.errors = sink.error_count() + sink.warning_count();
    return result;
}

// CEP:WHAT: runs the warmup lex, times the measured lexes, and prints the deterministic summary block.
// CEP:WHY: the bench evidence contract is one stable output block: corpus size, token count, error count, and best and median throughput.
// CEP:STATUS: complete
// CEP:FAILURE: returns nonzero when any lex fails to reserve, emits diagnostics, or disagrees on the token count.
// CEP:ASSUMES: steady_clock is monotonic; the process runs single-threaded.
// CEP:COST: one corpus build plus kRunCount+1 lexes.
// CEP:EVIDENCE: the printed summary block of this program.
// CEP:ID: BENCH-103
auto run_bench() -> int {
    const std::string corpus = generate_corpus();
    std::vector<std::byte> storage(kArenaBytes);
    BumpArena arena{};
    arena.reserve(std::span<std::byte>{storage.data(), storage.size()});

    const LexResult warmup = lex_once(corpus, arena);

    double seconds[kRunCount] = {};
    LexResult measured{};
    std::uint32_t total_errors = warmup.errors;
    bool all_ok = warmup.ok;
    for (std::size_t run = 0U; run < kRunCount; run += 1U) {
        const auto begin = std::chrono::steady_clock::now();
        measured = lex_once(corpus, arena);
        const auto end = std::chrono::steady_clock::now();
        seconds[run] = std::chrono::duration<double>(end - begin).count();
        all_ok = all_ok && measured.ok;
        total_errors += measured.errors;
        if (measured.tokens != warmup.tokens) {
            all_ok = false;
        }
    }
    if (!all_ok || total_errors != 0U) {
        std::printf("lexer_bench failed ok=%d errors=%u\n", all_ok ? 1 : 0, total_errors);
        return 1;
    }

    double ordered[kRunCount] = {};
    for (std::size_t run = 0U; run < kRunCount; run += 1U) {
        ordered[run] = seconds[run];
    }
    for (std::size_t left = 0U; left < kRunCount; left += 1U) {
        for (std::size_t right = left + 1U; right < kRunCount; right += 1U) {
            if (ordered[right] < ordered[left]) {
                const double smaller = ordered[right];
                ordered[right] = ordered[left];
                ordered[left] = smaller;
            }
        }
    }
    const double best_seconds = ordered[0];
    const double median_seconds = ordered[kMedianIndex];
    const double corpus_mib = static_cast<double>(corpus.size())
        / static_cast<double>(kBytesPerMebibyte);

    std::printf("lexer_bench corpus_bytes=%zu corpus_mib=%.3f tokens=%llu runs=%zu errors=%u\n",
                corpus.size(), corpus_mib, static_cast<unsigned long long>(measured.tokens),
                kRunCount, total_errors);
    std::printf("best    %.6f s  %.0f tokens/s  %.2f MiB/s\n", best_seconds,
                static_cast<double>(measured.tokens) / best_seconds, corpus_mib / best_seconds);
    std::printf("median  %.6f s  %.0f tokens/s  %.2f MiB/s\n", median_seconds,
                static_cast<double>(measured.tokens) / median_seconds, corpus_mib / median_seconds);
    return 0;
}

}

auto main() -> int {
    return run_bench();
}

// CEP:ID: BENCH-001
