// CEP:FILE: include/tether/core/source.hpp
// CEP:WHAT: Source position and range types shared by every compiler stage.
// CEP:WHY: Diagnostics and verification reports must name exact byte, line, and column locations deterministically; the file field carries TTH-002 section 3.3 file identity so multi-file programs attribute every diagnostic to its source.
// CEP:CLASS: CC
// CEP:STATUS: complete
// CEP:FAILURE: none; pure value types with no failure paths.
// CEP:ASSUMES: Source offsets fit in 32 bits (bounded by the input size limit of 256 MiB).
// CEP:COST: trivially copyable value types; zero heap use.
// CEP:EVIDENCE: unit tests tests/unit/core/source_test.cpp.

#pragma once

#include <cstdint>

namespace tether::core {

struct Position {
    std::uint32_t line = 1;
    std::uint32_t column = 1;
    std::uint32_t offset = 0;
    std::uint32_t file = 0;
};

struct SourceRange {
    Position begin;
    Position end;

    [[nodiscard]] auto contains(const SourceRange& other) const noexcept -> bool {
        return begin.offset <= other.begin.offset && other.end.offset <= end.offset;
    }
};

}

// CEP:ID: CORE-001
