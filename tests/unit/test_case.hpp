// CEP:FILE: tests/unit/test_case.hpp
// CEP:WHAT: Shared case-table runner for the standalone unit-test programs.
// CEP:WHY: Every component ships its own test program with a deterministic case table; one runner keeps output stable and sortable.
// CEP:CLASS: CC
// CEP:STATUS: complete
// CEP:FAILURE: a failing case aborts through the assert contract compiled into tests (-UNDEBUG).
// CEP:ASSUMES: case functions never throw; failures stop the process via assert.
// CEP:COST: constant per case.
// CEP:EVIDENCE: all tests/unit programs.

#pragma once

#include <cstdio>

namespace tether::test {

struct CheckCase {
    const char* name;
    void (*run)();
};

}

// CEP:ID: TEST-001
