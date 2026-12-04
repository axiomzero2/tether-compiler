// CEP:FILE: tests/unit/core/source_test.cpp
// CEP:WHAT: Assert-based unit tests for the Position and SourceRange value types shared by every stage.
// CEP:WHY: Diagnostics and token ranges name exact byte, line, and column locations, so the containment and default rules must hold exactly (TTH-002 section 3.1).
// CEP:CLASS: CC
// CEP:STATUS: complete
// CEP:FAILURE: a failed assertion aborts the binary through the standard assert path; no silent substitutions exist.
// CEP:ASSUMES: contains() orders by byte offset only; line and column are descriptive fields carried by Position.
// CEP:COST: microseconds per case; pure value-type assertions with no allocation.
// CEP:EVIDENCE: main() prints one pass line per check case and exits zero only when every assertion holds.

#include <cassert>
#include <cstdint>
#include <cstdio>

#include "tether/core/source.hpp"

namespace {

constexpr std::uint32_t kOuterBegin = 10U;
constexpr std::uint32_t kOuterEnd = 20U;
constexpr std::uint32_t kInnerBegin = 12U;
constexpr std::uint32_t kInnerEnd = 18U;
constexpr std::uint32_t kLeftEnd = 15U;
constexpr std::uint32_t kRightBegin = 30U;
constexpr std::uint32_t kRightEnd = 40U;

// CEP:WHAT: proves a default Position names the first line, first column, and zero offset.
// CEP:WHY: the lexer starts every cursor at exactly this state, so the defaults are part of the contract.
// CEP:STATUS: complete
// CEP:FAILURE: the case fails if any default field drifts from line one, column one, offset zero.
// CEP:ASSUMES: Position is default-constructible with fixed member initializers.
// CEP:COST: constant time.
// CEP:EVIDENCE: position coverage of tests/unit/core/source_test.cpp.
auto check_position_defaults() -> void {
    const tether::core::Position position{};
    assert(position.line == 1U);
    assert(position.column == 1U);
    assert(position.offset == 0U);
}

// CEP:WHAT: proves contains() accepts nested and identical ranges and rejects reversed containment.
// CEP:WHY: downstream stages decide whether a diagnostic range belongs to a declaration by containment.
// CEP:STATUS: complete
// CEP:FAILURE: the case fails if a nested or identical range is rejected or an enclosing range is accepted.
// CEP:ASSUMES: containment compares byte offsets as a closed interval on both ends.
// CEP:COST: constant time.
// CEP:EVIDENCE: containment coverage of tests/unit/core/source_test.cpp.
auto check_range_contains_nested_and_self() -> void {
    const tether::core::SourceRange outer{tether::core::Position{1U, 1U, kOuterBegin}, tether::core::Position{1U, 1U, kOuterEnd}};
    const tether::core::SourceRange inner{tether::core::Position{1U, 1U, kInnerBegin}, tether::core::Position{1U, 1U, kInnerEnd}};
    assert(outer.contains(inner));
    assert(outer.contains(outer));
    assert(!inner.contains(outer));
}

// CEP:WHAT: proves containment honors both interval ends, accepting a touching start and rejecting an end past the outer bound.
// CEP:WHY: off-by-one acceptance at range boundaries would silently widen diagnostic attribution.
// CEP:STATUS: complete
// CEP:FAILURE: the case fails if a touching-start range is rejected or a past-end range is accepted.
// CEP:ASSUMES: the outer interval is closed at both ends; offsets increase monotonically.
// CEP:COST: constant time.
// CEP:EVIDENCE: containment boundary coverage of tests/unit/core/source_test.cpp.
auto check_range_contains_boundaries() -> void {
    const tether::core::SourceRange outer{tether::core::Position{1U, 1U, kOuterBegin}, tether::core::Position{1U, 1U, kOuterEnd}};
    const tether::core::SourceRange touching_start{tether::core::Position{1U, 1U, kOuterBegin}, tether::core::Position{1U, 1U, kLeftEnd}};
    const tether::core::SourceRange past_end{tether::core::Position{1U, 1U, kInnerBegin}, tether::core::Position{1U, 1U, kOuterEnd + 1U}};
    assert(outer.contains(touching_start));
    assert(!outer.contains(past_end));
}

// CEP:WHAT: proves disjoint ranges never contain each other in either direction.
// CEP:WHY: overlapping diagnostic attribution must be impossible for separated source spans.
// CEP:STATUS: complete
// CEP:FAILURE: the case fails if either disjoint range reports containment.
// CEP:ASSUMES: the two intervals do not touch.
// CEP:COST: constant time.
// CEP:EVIDENCE: disjointness coverage of tests/unit/core/source_test.cpp.
auto check_range_rejects_disjoint() -> void {
    const tether::core::SourceRange left{tether::core::Position{1U, 1U, kOuterBegin}, tether::core::Position{1U, 1U, kLeftEnd}};
    const tether::core::SourceRange right{tether::core::Position{1U, 1U, kRightBegin}, tether::core::Position{1U, 1U, kRightEnd}};
    assert(!left.contains(right));
    assert(!right.contains(left));
}

struct CheckCase {
    const char* name;
    void (*run)();
};

constexpr CheckCase kCheckCases[] = {
    {"position_defaults", check_position_defaults},
    {"contains_nested_and_self", check_range_contains_nested_and_self},
    {"contains_boundaries", check_range_contains_boundaries},
    {"rejects_disjoint", check_range_rejects_disjoint},
};

}

// CEP:WHAT: runs every source case in table order and prints one pass line plus the total.
// CEP:WHY: the evidence contract is the printed pass count in deterministic table order.
// CEP:STATUS: complete
// CEP:FAILURE: a failed assertion inside a case aborts the program before the summary line prints.
// CEP:ASSUMES: kCheckCases lists every case function of this program exactly once.
// CEP:COST: one printf per case.
// CEP:EVIDENCE: the "passed 4 source cases" summary line of this binary.
auto main() -> int {
    for (const CheckCase& entry : kCheckCases) {
        entry.run();
        std::printf("pass %s\n", entry.name);
    }
    std::printf("passed %zu source cases\n", sizeof(kCheckCases) / sizeof(kCheckCases[0]));
    return 0;
}
