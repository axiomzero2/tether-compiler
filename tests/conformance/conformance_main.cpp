// CEP:FILE: tests/conformance/conformance_main.cpp
// CEP:WHAT: spec conformance cases through the real driver pipeline: SYN-001 use after move, SYN-002 uninitialized read, SYN-003 unsafe operation outside an unsafe block, the Wave 2 assign-immutable rule, and the golden hello.tth fixture compiled end to end from disk.
// CEP:WHY: design.md section 16 makes the SYN rows mandatory semantic rejections and the golden fixture is the reference accept case for the whole pipeline (TTH-002 section 16, TTH-004, TTH-010).
// CEP:CLASS: CC
// CEP:STATUS: complete
// CEP:FAILURE: a failed assertion aborts the binary through the standard assert path; every rejection row also asserts its exact DiagId through a CountingSink.
// CEP:ASSUMES: run_source exercises lex, parse, typecheck, borrow, TIR, and emission in order; the golden fixture directory is provided by the build.
// CEP:COST: one full pipeline run per row.
// CEP:EVIDENCE: main() prints one pass line per row and exits zero only when every assertion holds.

#include "../unit/test_case.hpp"

#include <cassert>
#include <cstdio>
#include <string>
#include <string_view>

#include "tether/core/diag.hpp"
#include "tether/core/diag_sink.hpp"
#include "tether/driver/driver.hpp"

#ifndef CEP_GOLDEN_FIXTURE_DIR
#define CEP_GOLDEN_FIXTURE_DIR "tests/golden/fixtures"
#endif

namespace {

using tether::core::DiagId;
using tether::driver::ExitCode;
using tether::driver::Invocation;
using tether::driver::Options;

constexpr std::string_view kUseAfterMoveSource =
    "fn main() -> u32 effects { panic } {\n"
    "    let x: u32 = 5_u32;\n"
    "    let y: u32 = move x;\n"
    "    return x;\n"
    "}\n";

constexpr std::string_view kUninitializedReadSource =
    "fn main() -> u32 effects { panic } {\n"
    "    let x: u32;\n"
    "    return x;\n"
    "}\n";

constexpr std::string_view kUnsafeOutsideBlockSource =
    "fn main() -> u32 effects { panic } {\n"
    "    let x: u32 = 7_u32;\n"
    "    let p: *const u32 = &x;\n"
    "    let v: u32 = *p;\n"
    "    return v;\n"
    "}\n";

constexpr std::string_view kAssignImmutableSource =
    "fn main() -> u32 effects { panic } {\n"
    "    let x: u32 = 1_u32;\n"
    "    x = 2_u32;\n"
    "    return x;\n"
    "}\n";

constexpr const char* kGoldenOutputPath = "conformance_golden.ll";
constexpr std::string_view kGoldenFixtureName = "hello.tth";

constexpr std::string_view kGoldenDefineAdd = "define i32 @add(i32 %0, i32 %1)";
constexpr std::string_view kGoldenUaddIntrinsic = "llvm.uadd.with.overflow.i32";
constexpr std::string_view kGoldenPanicCall = "call void @tether_panic";
constexpr std::string_view kGoldenPhi = "phi i32";
constexpr std::string_view kGoldenIcmpEq = "icmp eq";

// CEP:WHAT: asserts one source is rejected by the pipeline with the given diagnostic id.
// CEP:WHY: every SYN row must name the exact violated rule through the sink, not merely exit nonzero.
// CEP:STATUS: complete
// CEP:FAILURE: aborts when the exit code is not diagnostics or the expected id is absent.
// CEP:ASSUMES: the source fails at exactly one stage of the pipeline.
// CEP:COST: one pipeline run plus a diagnostic scan.
// CEP:EVIDENCE: used by every rejection row of this suite.
// CEP:ID: TEST-400
auto assert_rejected_with(std::string_view source, DiagId expected) -> void {
    tether::core::CountingSink sink;
    Options options{};
    options.output_path = "conformance_reject.ll";
    const ExitCode code = Invocation::run_source(source, options, sink);
    assert(code == ExitCode::diagnostics);
    assert(sink.error_count() >= 1U);
    assert(!sink.diagnostics().empty());
    bool found = false;
    for (const tether::core::Diagnostic& diagnostic : sink.diagnostics()) {
        if (diagnostic.id == expected) {
            found = true;
        }
    }
    assert(found);
}

// CEP:WHAT: reads the golden fixture source from disk into a string.
// CEP:WHY: the golden row must compile the on-disk artifact itself, not an in-memory copy, so fixture and test stay in sync.
// CEP:STATUS: complete
// CEP:FAILURE: aborts when the fixture file is missing or empty.
// CEP:ASSUMES: CEP_GOLDEN_FIXTURE_DIR names the fixtures directory at build time.
// CEP:COST: one file read.
// CEP:EVIDENCE: golden accept row of this suite.
// CEP:ID: TEST-401
auto read_golden_fixture() -> std::string {
    const std::string path = std::string{CEP_GOLDEN_FIXTURE_DIR} + "/"
        + std::string{kGoldenFixtureName};
    std::FILE* in = std::fopen(path.c_str(), "rb");
    assert(in != nullptr);
    assert(std::fseek(in, 0, SEEK_END) == 0);
    const long size = std::ftell(in);
    assert(size > 0);
    std::rewind(in);
    std::string source(static_cast<std::size_t>(size), '\0');
    assert(std::fread(source.data(), 1U, source.size(), in) == source.size());
    std::fclose(in);
    return source;
}

// CEP:WHAT: proves SYN-001: an invalid ownership transfer (use after an explicit move) is rejected with use_after_move.
// CEP:WHY: affine ownership forbids any use of a moved-from place (TTH-004 sections 2.5 and 9.1).
// CEP:STATUS: complete
// CEP:FAILURE: the case fails when the program is accepted or the diagnostic id differs.
// CEP:ASSUMES: the explicit move form is `move x`.
// CEP:COST: one pipeline run.
// CEP:EVIDENCE: SYN-001 of design.md section 16.
auto check_syn001_use_after_move() -> void {
    assert_rejected_with(kUseAfterMoveSource, DiagId::use_after_move);
}

// CEP:WHAT: proves SYN-002: an uninitialized variable read is rejected with use_uninitialized.
// CEP:WHY: definite initialization requires a value before any read of a binding (TTH-004 section 9.3).
// CEP:STATUS: complete
// CEP:FAILURE: the case fails when the program is accepted or the diagnostic id differs.
// CEP:ASSUMES: a let without an initializer leaves the binding uninitialized.
// CEP:COST: one pipeline run.
// CEP:EVIDENCE: SYN-002 of design.md section 16.
auto check_syn002_uninitialized_read() -> void {
    assert_rejected_with(kUninitializedReadSource, DiagId::use_uninitialized);
}

// CEP:WHAT: proves SYN-003: an unsafe operation outside an unsafe block is rejected with unsafe_outside_block.
// CEP:WHY: raw-pointer dereference demands bare-unsafe authorization (TTH-010); safe code must not reach it.
// CEP:STATUS: complete
// CEP:FAILURE: the case fails when the program is accepted or the diagnostic id differs.
// CEP:ASSUMES: `*p` on a raw pointer is the privileged operation under test.
// CEP:COST: one pipeline run.
// CEP:EVIDENCE: SYN-003 of design.md section 16.
auto check_syn003_unsafe_outside_block() -> void {
    assert_rejected_with(kUnsafeOutsideBlockSource, DiagId::unsafe_outside_block);
}

// CEP:WHAT: proves the Wave 2 mutation-consent rule: assignment to a non-mut binding is rejected with assign_immutable.
// CEP:WHY: TTH-004 section 7 requires mutability consent; a plain let binding must reject writes by name.
// CEP:STATUS: complete
// CEP:FAILURE: the case fails when the program is accepted or the diagnostic id differs.
// CEP:ASSUMES: the target is a direct local binding, not a dereference.
// CEP:COST: one pipeline run.
// CEP:EVIDENCE: assign_immutable (5013) Wave 2 rule.
auto check_assign_immutable_rejected() -> void {
    assert_rejected_with(kAssignImmutableSource, DiagId::assign_immutable);
}

// CEP:WHAT: proves the golden hello.tth fixture compiles end to end from disk and its IR carries the expected lowering shapes.
// CEP:WHY: the fixture is the reference accept case: parameters, checked add, let mut assignment, an if/else join value, a three-arm match, and explicit return must all survive the real pipeline.
// CEP:STATUS: complete
// CEP:FAILURE: the case fails on any nonzero exit, any diagnostic, or a missing IR pattern.
// CEP:ASSUMES: the emitted textual IR is written to the working directory.
// CEP:COST: one pipeline run plus one file read.
// CEP:EVIDENCE: golden fixture tests/golden/fixtures/hello.tth.
// CEP:ID: TEST-402
auto check_golden_fixture_compiles() -> void {
    const std::string source = read_golden_fixture();
    tether::core::CountingSink sink;
    Options options{};
    options.output_path = kGoldenOutputPath;
    const ExitCode code = Invocation::run_source(source, options, sink);
    assert(code == ExitCode::success);
    assert(sink.error_count() == 0U);

    std::FILE* in = std::fopen(kGoldenOutputPath, "rb");
    assert(in != nullptr);
    assert(std::fseek(in, 0, SEEK_END) == 0);
    const long size = std::ftell(in);
    assert(size > 0);
    std::rewind(in);
    std::string text(static_cast<std::size_t>(size), '\0');
    assert(std::fread(text.data(), 1U, text.size(), in) == text.size());
    std::fclose(in);
    assert(std::remove(kGoldenOutputPath) == 0);

    assert(text.find(kGoldenDefineAdd) != std::string_view::npos);
    assert(text.find(kGoldenUaddIntrinsic) != std::string_view::npos);
    assert(text.find(kGoldenPanicCall) != std::string_view::npos);
    assert(text.find(kGoldenPhi) != std::string_view::npos);
    assert(text.find(kGoldenIcmpEq) != std::string_view::npos);
}

const tether::test::CheckCase kCheckCases[] = {
    {"SYN-001_use_after_move", check_syn001_use_after_move},
    {"SYN-002_uninitialized_read", check_syn002_uninitialized_read},
    {"SYN-003_unsafe_outside_block", check_syn003_unsafe_outside_block},
    {"assign_immutable", check_assign_immutable_rejected},
    {"golden_hello_fixture", check_golden_fixture_compiles},
};

}

// CEP:WHAT: runs every conformance case in table order and prints one pass line plus the total.
// CEP:WHY: the evidence contract is the printed pass count in deterministic table order.
// CEP:STATUS: complete
// CEP:FAILURE: a failed assertion inside a case aborts the program before the summary line prints.
// CEP:ASSUMES: kCheckCases lists every case function of this program exactly once.
// CEP:COST: one printf per case.
// CEP:EVIDENCE: the "passed 5 conformance cases" summary line of this binary.
auto main() -> int {
    for (const tether::test::CheckCase& entry : kCheckCases) {
        entry.run();
        std::printf("pass %s\n", entry.name);
    }
    std::printf("passed %zu conformance cases\n", sizeof(kCheckCases) / sizeof(kCheckCases[0]));
    return 0;
}
