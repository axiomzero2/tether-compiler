// CEP:FILE: tests/conformance/conformance_main.cpp
// CEP:WHAT: spec conformance cases LEX/PAR/TYPE/OWN through the driver case program (Wave 1 lands the cases with the owning component).
// CEP:CLASS: CC
// CEP:STATUS: stub
// CEP:FAILURE: a failing case aborts through the assert contract compiled into tests (-UNDEBUG).
// CEP:ASSUMES: the component under test is linked into this program.
// CEP:COST: case-table dispatch only.
// CEP:EVIDENCE: none until the owning component lands its cases.

#include "../unit/test_case.hpp"

namespace {

void placeholder_case() {
    // CEP:STATUS: stub; replaced when the owning component lands its cases.
}

const tether::test::CheckCase kCheckCases[] = {
    {"placeholder", placeholder_case},
};

}

auto main() -> int {
    for (const tether::test::CheckCase& entry : kCheckCases) {
        entry.run();
        std::printf("pass %s\n", entry.name);
    }
    std::printf("passed %zu conformance cases\n", sizeof(kCheckCases) / sizeof(kCheckCases[0]));
    return 0;
}
