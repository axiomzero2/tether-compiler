// CEP:FILE: tests/conformance/conformance_main.cpp
// CEP:WHAT: spec conformance cases through the real driver pipeline: SYN-001 use after move, SYN-002 uninitialized read, SYN-003 unsafe operation outside an unsafe block, the Wave 2 assign-immutable rule, the golden hello.tth fixture compiled end to end from disk, and the TTH-006 verification profile rows: Profile B obligations directory, Profile C gate acceptance and rejections, and the violated-contract generation row.
// CEP:WHY: design.md section 16 makes the SYN rows mandatory semantic rejections and the golden fixture is the reference accept case for the whole pipeline (TTH-002 section 16, TTH-004, TTH-010); TTH-006 section 4.2 makes Profiles B and C mandatory verification behavior, so the obligations artifact, the verdict gate, and the honest generation-only contract must hold through the real driver.
// CEP:CLASS: CC
// CEP:STATUS: complete
// CEP:FAILURE: a failed assertion aborts the binary through the standard assert path; every rejection row also asserts its exact DiagId through a CountingSink.
// CEP:ASSUMES: run_source exercises lex, parse, typecheck, borrow, verify, TIR, and emission in order; the golden fixture directory is provided by the build; temp artifacts live under /tmp and are removed by the case that made them.
// CEP:COST: one full pipeline run per row.
// CEP:EVIDENCE: main() prints one pass line per row and exits zero only when every assertion holds.

#include "../unit/test_case.hpp"

#include <cassert>
#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "tether/core/diag.hpp"
#include "tether/core/diag_sink.hpp"
#include "tether/driver/driver.hpp"
#include "tether/verify/verify.hpp"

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

constexpr std::uint32_t kInputFileCountTwo = 2U;
constexpr std::string_view kGoldenDefineAdd = "define i32 @add(i32 %0, i32 %1)";
constexpr std::string_view kGoldenUaddIntrinsic = "llvm.uadd.with.overflow.i32";
constexpr std::string_view kGoldenPanicCall = "call void @tether_panic";
constexpr std::string_view kGoldenPhi = "phi i32";
constexpr std::string_view kGoldenIcmpEq = "icmp eq";

// The reference contracted fixture of TTH-006: one requires, one ensures
// binding result, and a checked add whose overflow path diverges.
constexpr std::string_view kContractedSource =
    "fn bump(small: u32, delta: u32) -> u32 effects { panic }\n"
    "requires small <= 2147483647_u32;\n"
    "ensures result >= small;\n"
    "{\n"
    "    let bumped: u32 = small + delta;\n"
    "    return bumped;\n"
    "}\n";

// A violated contract: the ensures cannot hold on the only return path, yet
// generation is not discharge and Profile B must still exit zero.
constexpr std::string_view kViolatedSource =
    "fn guarded(small: u32) -> u32 effects { panic }\n"
    "ensures result >= 1_u32;\n"
    "{\n"
    "    return 0_u32;\n"
    "}\n";

constexpr std::string_view kBumpObligationId = "tether.obl.bump.ensures.1";
constexpr std::string_view kBumpQueryFile = "bump.ensures.1.smt2";
constexpr std::string_view kBumpRequiresPayload = "small <= 2147483647_u32";
constexpr std::string_view kGuardedObligationId = "tether.obl.guarded.ensures.1";
constexpr std::string_view kGuardedPayload = "result >= 1_u32";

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

// CEP:WHAT: Creates a uniquely named directory path under /tmp, removing any leftover tree first.
// CEP:WHY: the Profile B and C rows need isolated obligations roots that tolerate a previous aborted run without stale artifacts.
// CEP:STATUS: complete
// CEP:FAILURE: none; removal failures are ignored because a stale tree only risks extra files and the driver recreates the root.
// CEP:ASSUMES: /tmp is writable; the counter makes paths unique within one process run.
// CEP:COST: one remove_all attempt per call.
// CEP:EVIDENCE: used by every verification profile row of this suite.
// CEP:ID: TEST-410
auto unique_temp_dir(const std::string& leaf) -> std::string {
    static std::uint32_t counter = 0U;
    counter += 1U;
    const std::string path = "/tmp/tether_conformance_" + std::to_string(counter) + "_" + leaf;
    std::error_code ignored{};
    static_cast<void>(std::filesystem::remove_all(path, ignored));
    return path;
}

// CEP:WHAT: Removes one directory tree, ignoring failures.
// CEP:WHY: cases must clean up their /tmp artifacts even when an assert path never ran.
// CEP:STATUS: complete
// CEP:FAILURE: none; a failed removal leaves an empty directory under /tmp at worst.
// CEP:ASSUMES: the path was created by unique_temp_dir of the same run or is already gone.
// CEP:COST: one remove_all attempt per call.
// CEP:EVIDENCE: used by every verification profile row of this suite.
// CEP:ID: TEST-411
auto drop_temp_tree(const std::string& path) -> void {
    std::error_code ignored{};
    static_cast<void>(std::filesystem::remove_all(path, ignored));
}

// CEP:WHAT: Writes one text file completely.
// CEP:WHY: the Profile C rows feed verdict files to the gate and they must land whole before run_source starts.
// CEP:STATUS: complete
// CEP:FAILURE: a failed fopen, a short write, or a failed fclose aborts through the assert contract.
// CEP:ASSUMES: the parent directory exists.
// CEP:COST: O(bytes).
// CEP:EVIDENCE: the Profile C rows of this suite.
// CEP:ID: TEST-412
auto write_text_file(const std::string& path, const std::string& content) -> void {
    std::FILE* out = std::fopen(path.c_str(), "w");
    assert(out != nullptr);
    const std::size_t written = std::fwrite(content.data(), 1U, content.size(), out);
    const bool closed = std::fclose(out) == 0;
    assert(closed);
    assert(written == content.size());
}

// CEP:WHAT: Reads one whole text file into a string.
// CEP:WHY: the Profile B rows assert on the manifest.json and query artifacts the driver wrote to disk.
// CEP:STATUS: complete
// CEP:FAILURE: a missing file, a failed seek, or a short read aborts through the assert contract.
// CEP:ASSUMES: the file is a regular readable file.
// CEP:COST: O(bytes).
// CEP:EVIDENCE: the Profile B rows of this suite.
// CEP:ID: TEST-413
auto read_text_file(const std::string& path) -> std::string {
    std::FILE* in = std::fopen(path.c_str(), "rb");
    assert(in != nullptr);
    assert(std::fseek(in, 0, SEEK_END) == 0);
    const long size = std::ftell(in);
    assert(size >= 0);
    std::rewind(in);
    std::string text(static_cast<std::size_t>(size), '\0');
    if (!text.empty()) {
        assert(std::fread(text.data(), 1U, text.size(), in) == text.size());
    }
    const bool closed = std::fclose(in) == 0;
    assert(closed);
    return text;
}

// CEP:WHAT: Reports whether the sink holds at least one diagnostic with the given id.
// CEP:WHY: the Profile C rejection rows must name the exact gate diagnostic, not merely exit nonzero.
// CEP:STATUS: complete
// CEP:FAILURE: a wrong answer surfaces as a failed assert in the calling row.
// CEP:ASSUMES: the sink keeps every diagnostic of the run in its records.
// CEP:COST: O(diagnostics) scan per call.
// CEP:EVIDENCE: the Profile C rejection rows of this suite.
// CEP:ID: TEST-414
auto sink_contains(const tether::core::CountingSink& sink, DiagId expected) -> bool {
    for (const tether::core::Diagnostic& diagnostic : sink.diagnostics()) {
        if (diagnostic.id == expected) {
            return true;
        }
    }
    return false;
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

// CEP:WHAT: proves the Profile B artifact contract (TTH-006 section 4.2): a contracted program compiles and the obligations directory holds manifest.json with the obligation of record plus the bounded query file.
// CEP:WHY: Profile B reports generated obligations as retainable artifacts; the on-disk manifest and query, not stdout, are the observable evidence this harness checks.
// CEP:STATUS: complete
// CEP:FAILURE: a nonzero exit, a missing manifest.json, a missing obligation record, or a missing query file aborts through the assert contract.
// CEP:ASSUMES: the obligations directory is written before emission continues; the payload text of record is the raw source slice of the requires clause.
// CEP:COST: one full pipeline run plus three file reads.
// CEP:EVIDENCE: tether.obl.bump.ensures.1 and bump.ensures.1.smt2 under a fresh /tmp root.
// CEP:ID: TEST-403
auto check_profile_b_writes_obligations_dir() -> void {
    const std::string obligations_dir = unique_temp_dir("profile_b");
    const std::string output_path = obligations_dir + "_out.ll";
    tether::core::CountingSink sink;
    Options options{};
    options.output_path = output_path;
    options.obligations_dir = obligations_dir;
    options.profile = tether::verify::Profile::verification;
    const ExitCode code = Invocation::run_source(kContractedSource, options, sink);
    assert(code == ExitCode::success);
    assert(sink.error_count() == 0U);
    const std::string manifest_text = read_text_file(obligations_dir + "/manifest.json");
    assert(manifest_text.find(std::string(kBumpObligationId)) != std::string::npos);
    assert(manifest_text.find(std::string(kBumpRequiresPayload)) != std::string::npos);
    const std::string query = read_text_file(obligations_dir + "/" + std::string(kBumpQueryFile));
    assert(query.find("(check-sat)") != std::string::npos);
    assert(std::remove(output_path.c_str()) == 0);
    drop_temp_tree(obligations_dir);
}

// CEP:WHAT: proves the Profile C missing-verdicts arm: a gated run without a verdicts file exits nonzero with verify_missing_verdicts.
// CEP:WHY: a missing or malformed verdict file must fail the gate loudly instead of counting as silence (TTH-RULE-004).
// CEP:STATUS: complete
// CEP:FAILURE: a success exit or a missing gate diagnostic aborts through the assert contract.
// CEP:ASSUMES: load_verdicts yields an empty map for an absent file and the gate short-circuits on it.
// CEP:COST: one pipeline run through the gate.
// CEP:EVIDENCE: verify_missing_verdicts (9013) through the run_source sink.
// CEP:ID: TEST-404
auto check_profile_c_missing_verdicts_rejected() -> void {
    const std::string obligations_dir = unique_temp_dir("profile_c_missing");
    tether::core::CountingSink sink;
    Options options{};
    options.obligations_dir = obligations_dir;
    options.profile = tether::verify::Profile::verified;
    options.verdicts_path = obligations_dir + "_verdicts.txt";
    const ExitCode code = Invocation::run_source(kContractedSource, options, sink);
    assert(code == ExitCode::diagnostics);
    assert(sink.error_count() >= 1U);
    assert(sink_contains(sink, DiagId::verify_missing_verdicts));
    drop_temp_tree(obligations_dir);
}

// CEP:WHAT: proves the Profile C accept path: a verdicts file carrying every obligation proven and the assumption authorized lets the run exit zero through the full pipeline.
// CEP:WHY: the gate trusts discharged verdicts and authorized requires payloads, so an all-proven file compiles the module end to end (TTH-006 section 4.4).
// CEP:STATUS: complete
// CEP:FAILURE: a nonzero exit, any diagnostic, or a missing emission artifact aborts through the assert contract.
// CEP:ASSUMES: the verdict line names tether.obl.bump.ensures.1 and the authorized line repeats the raw requires payload text.
// CEP:COST: one full pipeline run plus one file write.
// CEP:EVIDENCE: the proven/authorized verdicts file for the bump fixture.
// CEP:ID: TEST-405
auto check_profile_c_all_proven_passes() -> void {
    const std::string obligations_dir = unique_temp_dir("profile_c_proven");
    const std::string verdicts_path = obligations_dir + "_verdicts.txt";
    write_text_file(verdicts_path,
                    std::string("proven ") + std::string(kBumpObligationId) + "\n"
                        + std::string("authorized ") + std::string(kBumpRequiresPayload) + "\n");
    const std::string output_path = obligations_dir + "_out.ll";
    tether::core::CountingSink sink;
    Options options{};
    options.output_path = output_path;
    options.obligations_dir = obligations_dir;
    options.profile = tether::verify::Profile::verified;
    options.verdicts_path = verdicts_path;
    const ExitCode code = Invocation::run_source(kContractedSource, options, sink);
    assert(code == ExitCode::success);
    assert(sink.error_count() == 0U);
    assert(std::remove(output_path.c_str()) == 0);
    assert(std::remove(verdicts_path.c_str()) == 0);
    drop_temp_tree(obligations_dir);
}

// CEP:WHAT: proves the Profile C unproven arm: one unproven required obligation exits nonzero with verify_unproven_obligation.
// CEP:WHY: the gate trusts verdicts only when every required id is proven; an unproven entry must block compilation by name.
// CEP:STATUS: complete
// CEP:FAILURE: a success exit or a missing gate diagnostic aborts through the assert contract.
// CEP:ASSUMES: an unproven entry keeps the verdict map nonempty so the missing-verdicts arm does not fire first.
// CEP:COST: one pipeline run through the gate.
// CEP:EVIDENCE: verify_unproven_obligation (9010) through the run_source sink.
// CEP:ID: TEST-406
auto check_profile_c_unproven_obligation_rejected() -> void {
    const std::string obligations_dir = unique_temp_dir("profile_c_unproven");
    const std::string verdicts_path = obligations_dir + "_verdicts.txt";
    write_text_file(verdicts_path, std::string("unproven ") + std::string(kBumpObligationId) + "\n");
    tether::core::CountingSink sink;
    Options options{};
    options.obligations_dir = obligations_dir;
    options.profile = tether::verify::Profile::verified;
    options.verdicts_path = verdicts_path;
    const ExitCode code = Invocation::run_source(kContractedSource, options, sink);
    assert(code == ExitCode::diagnostics);
    assert(sink.error_count() >= 1U);
    assert(sink_contains(sink, DiagId::verify_unproven_obligation));
    assert(std::remove(verdicts_path.c_str()) == 0);
    drop_temp_tree(obligations_dir);
}

// CEP:WHAT: proves the honest generation contract: a violated contract (ensures result >= 1_u32 over a body returning 0_u32) still exits zero under Profile B because generation is not discharge, and the manifest records the obligation the harness will classify SAT.
// CEP:WHY: TTH-006 keeps the compiler and the proof harness separate; the compiler must never claim a verdict it cannot know, so this row pins generation-only behavior and the case name documents the violation.
// CEP:STATUS: complete
// CEP:FAILURE: a nonzero exit or a manifest without tether.obl.guarded.ensures.1 aborts through the assert contract.
// CEP:ASSUMES: the gate trusts verdicts by design, so violation detection belongs to the external harness, not to generation.
// CEP:COST: one full pipeline run plus one file read.
// CEP:EVIDENCE: tether.obl.guarded.ensures.1 with payload "result >= 1_u32" in the on-disk manifest.
// CEP:ID: TEST-407
auto check_violated_contract_generates_obligation() -> void {
    const std::string obligations_dir = unique_temp_dir("violated");
    const std::string output_path = obligations_dir + "_out.ll";
    tether::core::CountingSink sink;
    Options options{};
    options.output_path = output_path;
    options.obligations_dir = obligations_dir;
    options.profile = tether::verify::Profile::verification;
    const ExitCode code = Invocation::run_source(kViolatedSource, options, sink);
    assert(code == ExitCode::success);
    assert(sink.error_count() == 0U);
    const std::string manifest_text = read_text_file(obligations_dir + "/manifest.json");
    assert(manifest_text.find(std::string(kGuardedObligationId)) != std::string::npos);
    assert(manifest_text.find(std::string(kGuardedPayload)) != std::string::npos);
    assert(std::remove(output_path.c_str()) == 0);
    drop_temp_tree(obligations_dir);
}

// CEP:ID: TEST-420
// CEP:WHAT: proves multi-file compilation end to end through the real driver: two input files form one program, the pub-plus-import call resolves, and the merged IR carries both files' symbols.
// CEP:WHY: multi-file is the 0.1 compilation mode for any program that spans sources (TTH-002 sections 2.3 and 13.2); the driver rows pin the CLI contract the unit tests cannot reach.
// CEP:STATUS: complete
// CEP:FAILURE: a nonzero exit, a missing symbol from either file, or a wrong exit code aborts through the assert contract.
// CEP:ASSUMES: the lib file is listed before the main file; the merged output is one textual IR module.
// CEP:COST: two file writes plus one full pipeline run plus one output read.
// CEP:EVIDENCE: define i32 @add and define i32 @run in the emitted IR under a fresh /tmp root.
auto check_multifile_program_compiles() -> void {
    const std::string root = unique_temp_dir("multifile");
    std::filesystem::create_directories(root);
    write_text_file(root + "/lib.tth",
                    "module lib;\n"
                    "pub fn add(a: u32, b: u32) -> u32 effects { } { return a + b; }\n");
    write_text_file(root + "/main.tth",
                    "module main;\n"
                    "import lib;\n"
                    "fn run() -> u32 effects { } { return add(1_u32, 2_u32); }\n");
    const std::string output_path = root + "/out.ll";
    Options options{};
    options.input_paths = {root + "/lib.tth", root + "/main.tth"};
    options.output_path = output_path;
    const ExitCode code = Invocation::run(options);
    assert(code == ExitCode::success);
    const std::string text = read_text_file(output_path);
    assert(text.find("define i32 @add") != std::string::npos);
    assert(text.find("define i32 @run") != std::string::npos);
    drop_temp_tree(root);
}

// CEP:ID: TEST-421
// CEP:WHAT: proves the cross-file visibility gate through the real driver: a call into an imported module without the import line reports name_not_imported and exits with the diagnostics code.
// CEP:WHY: imports are the only cross-module visibility channel (TTH-002 section 2.3); the driver must turn the sema gate into the documented exit code.
// CEP:STATUS: complete
// CEP:FAILURE: the missing-import program compiling cleanly aborts through the assert contract.
// CEP:ASSUMES: the caller-supplied sink receives every diagnostic of the program.
// CEP:COST: two file writes plus one pipeline run that stops at typecheck.
// CEP:EVIDENCE: the name_not_imported record of the sink.
auto check_multifile_missing_import_rejected() -> void {
    const std::string root = unique_temp_dir("multifile_reject");
    std::filesystem::create_directories(root);
    write_text_file(root + "/lib.tth",
                    "module lib;\n"
                    "pub fn add(a: u32, b: u32) -> u32 effects { } { return a + b; }\n");
    write_text_file(root + "/main.tth",
                    "module main;\n"
                    "fn run() -> u32 effects { } { return add(1_u32, 2_u32); }\n");
    Options options{};
    options.input_paths = {root + "/lib.tth", root + "/main.tth"};
    options.output_path = root + "/out.ll";
    tether::core::CountingSink sink;
    const ExitCode code = Invocation::run(options, sink);
    assert(code == ExitCode::diagnostics);
    bool gate_seen = false;
    for (const auto& diagnostic : sink.diagnostics()) {
        if (diagnostic.id == tether::core::DiagId::name_not_imported) {
            gate_seen = true;
        }
    }
    assert(gate_seen);
    drop_temp_tree(root);
}

// CEP:ID: TEST-422
// CEP:WHAT: proves the option grammar accepts every non-option argument as one input file of the program.
// CEP:WHY: multi-file programs are plain input lists; the parse contract must keep input order and file count (TTH-002 section 2.3).
// CEP:STATUS: complete
// CEP:FAILURE: a lost or reordered input path aborts through the assert contract.
// CEP:ASSUMES: arguments arrive as null-terminated CLI strings.
// CEP:COST: one option parse.
// CEP:EVIDENCE: the parsed input_paths of the two-file invocation.
auto check_multifile_option_parse() -> void {
    const char* arguments[] = {"first.tth", "second.tth", "-O2", "-o", "out.ll"};
    const std::span<const char* const> span_arguments(arguments, 5U);
    const std::expected<Options, ExitCode> parsed = Invocation::parse(span_arguments);
    assert(parsed.has_value());
    assert(parsed.value().input_paths.size() == kInputFileCountTwo);
    assert(parsed.value().input_paths[0U] == "first.tth");
    assert(parsed.value().input_paths[1U] == "second.tth");
}

const tether::test::CheckCase kCheckCases[] = {
    {"SYN-001_use_after_move", check_syn001_use_after_move},
    {"SYN-002_uninitialized_read", check_syn002_uninitialized_read},
    {"SYN-003_unsafe_outside_block", check_syn003_unsafe_outside_block},
    {"assign_immutable", check_assign_immutable_rejected},
    {"golden_hello_fixture", check_golden_fixture_compiles},
    {"profile_B_obligations_dir", check_profile_b_writes_obligations_dir},
    {"profile_C_missing_verdicts_rejected", check_profile_c_missing_verdicts_rejected},
    {"profile_C_all_proven_passes", check_profile_c_all_proven_passes},
    {"profile_C_unproven_obligation_rejected", check_profile_c_unproven_obligation_rejected},
    {"case_violated_contract_generates_obligation", check_violated_contract_generates_obligation},
    {"multifile_program_compiles", check_multifile_program_compiles},
    {"multifile_missing_import_rejected", check_multifile_missing_import_rejected},
    {"multifile_option_parse", check_multifile_option_parse},
};

}

// CEP:WHAT: runs every conformance case in table order and prints one pass line plus the total.
// CEP:WHY: the evidence contract is the printed pass count in deterministic table order.
// CEP:STATUS: complete
// CEP:FAILURE: a failed assertion inside a case aborts the program before the summary line prints.
// CEP:ASSUMES: kCheckCases lists every case function of this program exactly once.
// CEP:COST: one printf per case.
// CEP:EVIDENCE: the "passed 13 conformance cases" summary line of this binary.
// CEP:ID: TEST-408
auto main() -> int {
    for (const tether::test::CheckCase& entry : kCheckCases) {
        entry.run();
        std::printf("pass %s\n", entry.name);
    }
    std::printf("passed %zu conformance cases\n", sizeof(kCheckCases) / sizeof(kCheckCases[0]));
    return 0;
}
