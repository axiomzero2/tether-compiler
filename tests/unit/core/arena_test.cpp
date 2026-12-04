// CEP:FILE: tests/unit/core/arena_test.cpp
// CEP:WHAT: Assert-based unit tests for the BumpArena reserve, allocate, make, usage, and exhaustion contract.
// CEP:WHY: The arena is the only allocation path for hot compiler data, so exhaustion, alignment, and usage accounting must be exact and observable (TTH-RULE-001).
// CEP:CLASS: CC
// CEP:STATUS: complete
// CEP:FAILURE: a failed assertion aborts the binary through the standard assert path; every case exercises a real allocation path with no silent substitutions.
// CEP:ASSUMES: single-threaded execution; the process aborts on the first failed assertion; std::uint64_t arrays are word-aligned so alignment cases are deterministic.
// CEP:COST: microseconds per case; stack-reserved storage only, no heap traffic outside the standard containers of the test harness.
// CEP:EVIDENCE: main() prints one pass line per check case and exits zero only when every assertion holds.

#include <array>
#include <cassert>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <span>

#include "tether/core/arena.hpp"

namespace {

constexpr std::size_t kArenaTestBytes = 256U;
constexpr std::size_t kArenaWords = 32U;
constexpr std::size_t kExactArenaBytes = 64U;
constexpr std::size_t kWordBytes = 8U;
constexpr std::size_t kWordAlignment = 8U;
constexpr std::size_t kTwoWords = 16U;
constexpr std::size_t kUint32Bytes = 4U;
constexpr std::size_t kNodePadding = 4U;
constexpr std::size_t kNodeBytes = 16U;

struct SampleNode {
    std::uint32_t id = 0;
    std::uint64_t tag = 0;
};

static_assert(sizeof(SampleNode) == kNodeBytes, "test node layout must stay fixed for the usage assertions");
static_assert(alignof(std::uint64_t) == kWordAlignment, "word-aligned storage backing must hold");

// CEP:WHAT: fills an arena word by word until one allocation fails, leaving used equal to capacity.
// CEP:WHY: exhaustion tests need a deterministic full state independent of the backing storage alignment.
// CEP:STATUS: complete
// CEP:FAILURE: none for callers; the loop ends at the first null result by construction.
// CEP:ASSUMES: the arena was reserved before the call; byte-granular requests need no alignment padding.
// CEP:COST: one allocation per arena byte.
// CEP:EVIDENCE: asserted by the exhaustion and usage cases below.
auto fill_arena(tether::core::BumpArena& arena) -> void {
    void* last = arena.allocate(1U, 1U);
    while (last != nullptr) {
        last = arena.allocate(1U, 1U);
    }
}

// CEP:WHAT: proves an unreserved arena serves no allocation and reports zero usage.
// CEP:WHY: every allocation path must fail visibly instead of dereferencing a null base pointer.
// CEP:STATUS: complete
// CEP:FAILURE: the case fails if an unreserved arena hands out storage or reports nonzero capacity.
// CEP:ASSUMES: a freshly default-constructed arena has no backing storage.
// CEP:COST: constant time.
// CEP:EVIDENCE: arena exhaustion coverage of tests/unit/core/arena_test.cpp.
auto check_unreserved_arena_serves_nothing() -> void {
    tether::core::BumpArena arena{};
    assert(arena.allocate(kWordBytes, kWordAlignment) == nullptr);
    assert(arena.used_bytes() == 0U);
    assert(arena.capacity_bytes() == 0U);
    assert(!arena.exhausted());
}

// CEP:WHAT: proves allocations land inside the reservation with the requested alignment.
// CEP:WHY: misaligned hot-path objects would break loads and provenance, so the padding path must be exercised (TTH-RULE-001).
// CEP:STATUS: complete
// CEP:FAILURE: the case fails if a returned pointer is null, misaligned, or the usage accounting misses the padding.
// CEP:ASSUMES: the backing array is word-aligned so the second request needs exactly one word of padding.
// CEP:COST: two allocations plus assertions.
// CEP:EVIDENCE: alignment coverage of tests/unit/core/arena_test.cpp.
auto check_allocate_respects_alignment_and_padding() -> void {
    std::array<std::uint64_t, kArenaWords> storage{};
    tether::core::BumpArena arena{};
    arena.reserve(std::span<std::byte>{reinterpret_cast<std::byte*>(storage.data()), storage.size() * kWordBytes});
    const void* first = arena.allocate(1U, 1U);
    const void* second = arena.allocate(kWordBytes, kWordAlignment);
    assert(first != nullptr);
    assert(second != nullptr);
    assert(reinterpret_cast<std::uintptr_t>(second) % kWordAlignment == 0U);
    assert(arena.used_bytes() == kTwoWords);
}

// CEP:WHAT: proves exact-fill exhaustion returns null from allocate and make and flags the arena.
// CEP:WHY: the arena contract is no hidden growth; callers must observe exhaustion through every entry point (TTH-RULE-001).
// CEP:STATUS: complete
// CEP:FAILURE: the case fails if any allocation succeeds after the reservation is full or the usage counters drift.
// CEP:ASSUMES: byte-granular requests fill the reservation to exactly kExactArenaBytes.
// CEP:COST: one allocation per arena byte.
// CEP:EVIDENCE: arena exhaustion coverage of tests/unit/core/arena_test.cpp.
auto check_arena_exhaustion_returns_null() -> void {
    std::array<std::byte, kExactArenaBytes> storage{};
    tether::core::BumpArena arena{};
    arena.reserve(std::span<std::byte>{storage});
    fill_arena(arena);
    assert(arena.allocate(1U, 1U) == nullptr);
    assert(arena.make<std::uint64_t>() == nullptr);
    assert(arena.make<SampleNode>() == nullptr);
    assert(arena.exhausted());
    assert(arena.used_bytes() == kExactArenaBytes);
    assert(arena.capacity_bytes() == kExactArenaBytes);
}

// CEP:WHAT: proves make() constructs zero-initialized objects and accounts for their exact storage.
// CEP:WHY: hot-path nodes come from the arena, so construction values and byte accounting must both be verifiable.
// CEP:STATUS: complete
// CEP:FAILURE: the case fails if construction skips value initialization or the usage total misses padding or size.
// CEP:ASSUMES: SampleNode has the fixed layout asserted above; uint32 needs four bytes with no padding.
// CEP:COST: two constructions plus assertions.
// CEP:EVIDENCE: arena construction coverage of tests/unit/core/arena_test.cpp.
auto check_make_constructs_and_counts() -> void {
    std::array<std::byte, kArenaTestBytes> storage{};
    tether::core::BumpArena arena{};
    arena.reserve(std::span<std::byte>{storage});
    auto* value = arena.make<std::uint32_t>();
    auto* node = arena.make<SampleNode>();
    assert(value != nullptr && node != nullptr);
    assert(*value == 0U);
    assert(node->id == 0U);
    assert(arena.used_bytes() == kUint32Bytes + kNodePadding + kNodeBytes);
}

// CEP:WHAT: proves the arena rejects zero and oversized alignments and oversized requests without corrupting counters.
// CEP:WHY: invalid arguments and overflows must return null instead of wrapping into in-bounds pointers (Law 7).
// CEP:STATUS: complete
// CEP:FAILURE: the case fails if any invalid request returns storage or moves used_bytes away from zero.
// CEP:ASSUMES: k_max_alignment is the largest supported alignment; the reservation is smaller than the oversize request.
// CEP:COST: constant time.
// CEP:EVIDENCE: arena argument-guard coverage of tests/unit/core/arena_test.cpp.
auto check_arena_rejects_invalid_requests() -> void {
    std::array<std::byte, kArenaTestBytes> storage{};
    tether::core::BumpArena arena{};
    arena.reserve(std::span<std::byte>{storage});
    assert(arena.allocate(kWordBytes, 0U) == nullptr);
    assert(arena.allocate(kWordBytes, tether::core::BumpArena::k_max_alignment + 1U) == nullptr);
    assert(arena.allocate(kArenaTestBytes + 1U, 1U) == nullptr);
    assert(arena.used_bytes() == 0U);
}

// CEP:WHAT: proves a reservation filled exactly to capacity still satisfies one last exact request.
// CEP:WHY: boundary arithmetic at full capacity is the most fragile path and must accept, not reject, exact fits.
// CEP:STATUS: complete
// CEP:FAILURE: the case fails if the exact-fit request returns null or the arena is not flagged exhausted afterwards.
// CEP:ASSUMES: the word-aligned backing allows a first word-sized allocation with zero padding.
// CEP:COST: two allocations plus assertions.
// CEP:EVIDENCE: arena boundary coverage of tests/unit/core/arena_test.cpp.
auto check_arena_accepts_exact_capacity_fit() -> void {
    std::array<std::byte, kWordBytes> storage{};
    tether::core::BumpArena arena{};
    arena.reserve(std::span<std::byte>{storage});
    void* word = arena.allocate(kWordBytes, kWordAlignment);
    assert(word != nullptr);
    assert(arena.used_bytes() == kWordBytes);
    assert(arena.exhausted());
    assert(arena.allocate(1U, 1U) == nullptr);
}

struct CheckCase {
    const char* name;
    void (*run)();
};

constexpr CheckCase kCheckCases[] = {
    {"unreserved_serves_nothing", check_unreserved_arena_serves_nothing},
    {"alignment_and_padding", check_allocate_respects_alignment_and_padding},
    {"exhaustion_returns_null", check_arena_exhaustion_returns_null},
    {"make_constructs_and_counts", check_make_constructs_and_counts},
    {"rejects_invalid_requests", check_arena_rejects_invalid_requests},
    {"accepts_exact_capacity_fit", check_arena_accepts_exact_capacity_fit},
};

}

// CEP:WHAT: runs every arena case in table order and prints one pass line per case plus the total.
// CEP:WHY: the evidence contract is the printed pass count in deterministic table order.
// CEP:STATUS: complete
// CEP:FAILURE: a failed assertion inside a case aborts the program before the summary line prints.
// CEP:ASSUMES: kCheckCases lists every case function of this program exactly once.
// CEP:COST: one printf per case.
// CEP:EVIDENCE: the "passed 6 arena cases" summary line of this binary.
auto main() -> int {
    for (const CheckCase& entry : kCheckCases) {
        entry.run();
        std::printf("pass %s\n", entry.name);
    }
    std::printf("passed %zu arena cases\n", sizeof(kCheckCases) / sizeof(kCheckCases[0]));
    return 0;
}
