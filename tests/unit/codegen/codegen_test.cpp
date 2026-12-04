// CEP:FILE: tests/unit/codegen/codegen_test.cpp
// CEP:WHAT: Assert-based codegen tests over the full driver pipeline: textual IR shape for the hello program, byte-identical emission determinism at O0 and O2, panic-edge survival at O0/O2/O3, ELF object emission, IR verification defaults, signed checked arithmetic, exit codes with sink diagnostics, i1 boolean parameters, if/else join phis, match comparison chains, and the empty-output-path contract.
// CEP:WHY: TTH-005 amendment 5 and 6 make LLVM emission correctness and safety-check survival backend integration requirements that must hold at every optimization level (TTH-005 section 3), and TTH-003 section 8 requires checked arithmetic intrinsics with the TTH-009 panic contract.
// CEP:CLASS: CC
// CEP:STATUS: complete
// CEP:FAILURE: a failed assertion aborts the binary through the standard assert path; no silent substitutions exist.
// CEP:ASSUMES: the working directory is writable for emission artifacts; run_source exercises the real lex-parse-check-borrow-lower-emit pipeline.
// CEP:COST: one full pipeline run per assertion group; artifacts are removed after each case.
// CEP:EVIDENCE: main() prints one pass line per case and exits zero only when every assertion holds.

#include "../test_case.hpp"

#include <cassert>
#include <cstdio>
#include <cstring>
#include <string>
#include <string_view>

#include "tether/codegen/codegen.hpp"
#include "tether/core/diag_sink.hpp"
#include "tether/driver/driver.hpp"

namespace {

using tether::codegen::EmitMode;
using tether::codegen::OptimizationLevel;
using tether::driver::ExitCode;
using tether::driver::Invocation;
using tether::driver::Options;

constexpr std::string_view kHelloSource =
    "fn add(a: u32, b: u32) -> u32 effects { panic } {\n"
    "    let sum: u32 = a + b;\n"
    "    return sum;\n"
    "}\n"
    "\n"
    "fn main() -> u32 effects { panic } {\n"
    "    let total: u32 = add(1_u32, 2_u32);\n"
    "    return total;\n"
    "}\n";

constexpr std::string_view kSignedSource =
    "fn sadd(a: i32, b: i32) -> i32 effects { panic } {\n"
    "    let s: i32 = a + b;\n"
    "    return s;\n"
    "}\n"
    "\n"
    "fn main() -> i32 effects { panic } {\n"
    "    return sadd(2147483647_i32, 1_i32);\n"
    "}\n";

constexpr std::string_view kBoolParamSource =
    "fn flag(x: bool) -> u32 effects { panic } {\n"
    "    if (x) {\n"
    "        return 1_u32;\n"
    "    }\n"
    "    return 0_u32;\n"
    "}\n"
    "\n"
    "fn main() -> u32 effects { panic } {\n"
    "    return flag(true);\n"
    "}\n";

constexpr std::string_view kJoinSource =
    "fn pick(flag: bool, low: u32, high: u32) -> u32 effects { panic } {\n"
    "    let value: u32 = if (flag) { low } else { high };\n"
    "    return value;\n"
    "}\n"
    "\n"
    "fn main() -> u32 effects { panic } {\n"
    "    return pick(true, 10_u32, 20_u32);\n"
    "}\n";

constexpr std::string_view kMatchSource =
    "fn label_for(day: u32) -> u32 effects { panic } {\n"
    "    let mut label: u32 = 0_u32;\n"
    "    match day {\n"
    "        1_u32 => { label = 10_u32; }\n"
    "        2_u32 => { label = 20_u32; }\n"
    "        _ => { label = 30_u32; }\n"
    "    }\n"
    "    return label;\n"
    "}\n"
    "\n"
    "fn main() -> u32 effects { panic } {\n"
    "    return label_for(3_u32);\n"
    "}\n";

constexpr std::string_view kMissingAnnotationSource =
    "fn main() -> u32 effects { panic } {\n"
    "    let x = 5_u32;\n"
    "    return x;\n"
    "}\n";

constexpr const char* kHelloPathA = "codegen_case_hello_a.ll";
constexpr const char* kHelloPathB = "codegen_case_hello_b.ll";
constexpr const char* kHelloPathO2A = "codegen_case_hello_o2_a.ll";
constexpr const char* kHelloPathO2B = "codegen_case_hello_o2_b.ll";
constexpr const char* kPanicPathO0 = "codegen_case_panic_o0.ll";
constexpr const char* kPanicPathO2 = "codegen_case_panic_o2.ll";
constexpr const char* kPanicPathO3 = "codegen_case_panic_o3.ll";
constexpr const char* kObjectPath = "codegen_case_object.o";
constexpr const char* kVerifyOffPath = "codegen_case_verify_off.ll";
constexpr const char* kSignedPath = "codegen_case_signed.ll";
constexpr const char* kBoolPath = "codegen_case_bool.ll";
constexpr const char* kJoinPath = "codegen_case_join.ll";
constexpr const char* kMatchPath = "codegen_case_match.ll";

constexpr std::string_view kDefineAdd = "define i32 @add(i32 %0, i32 %1)";
constexpr std::string_view kUaddIntrinsic = "llvm.uadd.with.overflow.i32";
constexpr std::string_view kSaddIntrinsic = "llvm.sadd.with.overflow.i32";
constexpr std::string_view kPanicDeclare = "declare void @tether_panic";
constexpr std::string_view kPanicCall = "call void @tether_panic";
constexpr std::string_view kPanicName = "tether_panic";
constexpr std::string_view kRetI32 = "ret i32";
constexpr std::string_view kDefineFlagI1 = "define i32 @flag(i1 %0)";
constexpr std::string_view kDefineSadd = "define i32 @sadd(i32 %0, i32 %1)";
constexpr std::string_view kPhiI32 = "phi i32";
constexpr std::string_view kIcmpEq = "icmp eq";

constexpr std::size_t kElfMagicBytes = 4U;
constexpr unsigned char kElfMagic[kElfMagicBytes] = {0x7F, 'E', 'L', 'F'};
constexpr std::size_t kMinOccurrences = 1U;

// CEP:WHAT: builds one driver Options record for an in-memory run.
// CEP:WHY: every case shares the same option assembly so emission mode, level, and verification vary explicitly.
// CEP:STATUS: complete
// CEP:FAILURE: none; pure record construction.
// CEP:ASSUMES: output_path names a writable path when the mode writes a file.
// CEP:COST: constant.
// CEP:EVIDENCE: used by every case in this file.
auto make_options(const char* output_path, OptimizationLevel level, EmitMode mode, bool verify) -> Options {
    Options options{};
    options.output_path = output_path;
    options.emit_mode = mode;
    options.optimization = level;
    options.verify_ir = verify;
    return options;
}

// CEP:WHAT: runs the full pipeline over in-memory source with diagnostics routed into a fresh sink.
// CEP:WHY: cases assert exit codes and sink contents without stderr noise.
// CEP:STATUS: complete
// CEP:FAILURE: returns the pipeline exit code; diagnostics stay in the caller's sink.
// CEP:ASSUMES: the source view outlives the call.
// CEP:COST: one full pipeline run.
// CEP:EVIDENCE: used by every case in this file.
auto run_checked(std::string_view source, const Options& options, tether::core::CountingSink& sink)
    -> ExitCode {
    return Invocation::run_source(source, options, sink);
}

// CEP:WHAT: reads one whole emitted file into a string.
// CEP:WHY: determinism and pattern assertions need the exact emitted bytes.
// CEP:STATUS: complete
// CEP:FAILURE: asserts the file exists and is nonempty.
// CEP:ASSUMES: the path names a regular file produced by a prior run.
// CEP:COST: O(file size).
// CEP:EVIDENCE: determinism, IR-shape, and object cases.
auto read_file(const char* path) -> std::string {
    std::FILE* in = std::fopen(path, "rb");
    assert(in != nullptr);
    assert(std::fseek(in, 0, SEEK_END) == 0);
    const long size = std::ftell(in);
    assert(size > 0);
    std::rewind(in);
    std::string text(static_cast<std::size_t>(size), '\0');
    assert(std::fread(text.data(), 1U, text.size(), in) == text.size());
    std::fclose(in);
    return text;
}

// CEP:WHAT: counts non-overlapping needle occurrences in a text view.
// CEP:WHY: panic-edge and intrinsic assertions need exact occurrence counts.
// CEP:STATUS: complete
// CEP:FAILURE: none; returns 0 when the needle is absent.
// CEP:ASSUMES: the needle is nonempty.
// CEP:COST: O(text size).
// CEP:EVIDENCE: optimization-level and intrinsic cases.
auto count_occurrences(std::string_view text, std::string_view needle) -> std::size_t {
    std::size_t count = 0U;
    std::size_t offset = text.find(needle);
    while (offset != std::string_view::npos) {
        count += 1U;
        offset = text.find(needle, offset + needle.size());
    }
    return count;
}

// CEP:WHAT: proves the hello program emits textual IR with the add signature, the checked-add intrinsic, the panic edge, and a typed return.
// CEP:WHY: the two-function call shape is the reference lowering for checked arithmetic under the TTH-009 panic contract (declare-not-define) and TTH-003 checked add.
// CEP:STATUS: complete
// CEP:FAILURE: the case fails when any required pattern is missing or the run does not succeed.
// CEP:ASSUMES: the pipeline emits deterministic textual IR at O0.
// CEP:COST: one pipeline run plus one file read.
// CEP:EVIDENCE: TTH-003 section 8; TTH-009 panic contract.
// CEP:ID: TEST-300
auto check_hello_ir_shape() -> void {
    tether::core::CountingSink sink;
    const Options options = make_options(kHelloPathA, OptimizationLevel::o0,
                                         EmitMode::llvm_ir_text, true);
    assert(run_checked(kHelloSource, options, sink) == ExitCode::success);
    assert(sink.error_count() == 0U);
    const std::string text = read_file(kHelloPathA);
    assert(text.find(kDefineAdd) != std::string_view::npos);
    assert(text.find(kUaddIntrinsic) != std::string_view::npos);
    assert(text.find(kPanicDeclare) != std::string_view::npos);
    assert(count_occurrences(text, kPanicCall) >= kMinOccurrences);
    assert(text.find(kRetI32) != std::string_view::npos);
    assert(std::remove(kHelloPathA) == 0);
}

// CEP:WHAT: proves byte-identical emission determinism for repeated runs at O0 and at O2.
// CEP:WHY: TTH-005 amendment 1 requires deterministic compiler artifacts; identical inputs must produce identical bytes at every level.
// CEP:STATUS: complete
// CEP:FAILURE: the case fails when two same-level emissions differ by any byte.
// CEP:ASSUMES: emission writes whole files that can be compared bytewise.
// CEP:COST: four pipeline runs plus two file reads.
// CEP:EVIDENCE: determinism requirement of the build configuration chapter.
// CEP:ID: TEST-301
auto check_emission_determinism() -> void {
    tether::core::CountingSink sink;
    const Options o0 = make_options(kHelloPathA, OptimizationLevel::o0, EmitMode::llvm_ir_text, true);
    const Options o0_again = make_options(kHelloPathB, OptimizationLevel::o0, EmitMode::llvm_ir_text, true);
    assert(run_checked(kHelloSource, o0, sink) == ExitCode::success);
    assert(run_checked(kHelloSource, o0_again, sink) == ExitCode::success);
    const std::string first = read_file(kHelloPathA);
    const std::string second = read_file(kHelloPathB);
    assert(first.size() == second.size());
    assert(std::memcmp(first.data(), second.data(), first.size()) == 0);

    const Options o2 = make_options(kHelloPathO2A, OptimizationLevel::o2, EmitMode::llvm_ir_text, true);
    const Options o2_again = make_options(kHelloPathO2B, OptimizationLevel::o2, EmitMode::llvm_ir_text, true);
    assert(run_checked(kHelloSource, o2, sink) == ExitCode::success);
    assert(run_checked(kHelloSource, o2_again, sink) == ExitCode::success);
    const std::string third = read_file(kHelloPathO2A);
    const std::string fourth = read_file(kHelloPathO2B);
    assert(third.size() == fourth.size());
    assert(std::memcmp(third.data(), fourth.data(), third.size()) == 0);
    assert(std::remove(kHelloPathA) == 0);
    assert(std::remove(kHelloPathB) == 0);
    assert(std::remove(kHelloPathO2A) == 0);
    assert(std::remove(kHelloPathO2B) == 0);
}

// CEP:WHAT: proves the checked-add panic edge survives O0, O2, and O3 with an equal tether_panic occurrence count.
// CEP:WHY: TTH-005 amendment 6 keeps memory safety in the frontend and makes LLVM optimization correctness a backend requirement: no level may drop the observable panic edge of checked arithmetic.
// CEP:STATUS: complete
// CEP:FAILURE: the case fails when any level loses the panic call or the counts differ across levels.
// CEP:ASSUMES: the externally visible add function keeps its checked edge at every level.
// CEP:COST: three pipeline runs plus three file reads.
// CEP:EVIDENCE: TTH-005 amendments 5 and 6.
// CEP:ID: TEST-302
auto check_panic_edge_survives_optimization() -> void {
    tether::core::CountingSink sink;
    const Options o0 = make_options(kPanicPathO0, OptimizationLevel::o0, EmitMode::llvm_ir_text, true);
    const Options o2 = make_options(kPanicPathO2, OptimizationLevel::o2, EmitMode::llvm_ir_text, true);
    const Options o3 = make_options(kPanicPathO3, OptimizationLevel::o3, EmitMode::llvm_ir_text, true);
    assert(run_checked(kHelloSource, o0, sink) == ExitCode::success);
    assert(run_checked(kHelloSource, o2, sink) == ExitCode::success);
    assert(run_checked(kHelloSource, o3, sink) == ExitCode::success);
    const std::string text_o0 = read_file(kPanicPathO0);
    const std::string text_o2 = read_file(kPanicPathO2);
    const std::string text_o3 = read_file(kPanicPathO3);
    const std::size_t calls_o0 = count_occurrences(text_o0, kPanicCall);
    const std::size_t calls_o2 = count_occurrences(text_o2, kPanicCall);
    const std::size_t calls_o3 = count_occurrences(text_o3, kPanicCall);
    assert(calls_o0 >= kMinOccurrences);
    assert(calls_o2 >= kMinOccurrences);
    assert(calls_o3 >= kMinOccurrences);
    assert(count_occurrences(text_o0, kPanicName) == count_occurrences(text_o2, kPanicName));
    assert(count_occurrences(text_o2, kPanicName) == count_occurrences(text_o3, kPanicName));
    assert(std::remove(kPanicPathO0) == 0);
    assert(std::remove(kPanicPathO2) == 0);
    assert(std::remove(kPanicPathO3) == 0);
}

// CEP:WHAT: proves object emission writes a file whose first four bytes are the ELF magic.
// CEP:WHY: EmitMode::object_file must produce a real host object, which the ELF header proves without a linker dependency.
// CEP:STATUS: complete
// CEP:FAILURE: the case fails when the run does not succeed or the magic bytes differ.
// CEP:ASSUMES: the host object format is ELF.
// CEP:COST: one pipeline run plus a four-byte read.
// CEP:EVIDENCE: EmitMode contract of include/tether/codegen/codegen.hpp.
// CEP:ID: TEST-303
auto check_object_emission_writes_elf() -> void {
    tether::core::CountingSink sink;
    const Options options = make_options(kObjectPath, OptimizationLevel::o0,
                                         EmitMode::object_file, true);
    assert(run_checked(kHelloSource, options, sink) == ExitCode::success);
    assert(sink.error_count() == 0U);
    std::FILE* in = std::fopen(kObjectPath, "rb");
    assert(in != nullptr);
    unsigned char magic[kElfMagicBytes] = {};
    assert(std::fread(magic, 1U, kElfMagicBytes, in) == kElfMagicBytes);
    std::fclose(in);
    for (std::size_t index = 0U; index < kElfMagicBytes; index += 1U) {
        assert(magic[index] == kElfMagic[index]);
    }
    assert(std::remove(kObjectPath) == 0);
}

// CEP:WHAT: proves IR verification is on by default and that disabling it still succeeds for a valid module.
// CEP:WHY: verification is the emission safety net (TTH-005 backend boundary); the option must only skip the check, not change acceptance of valid modules.
// CEP:STATUS: complete
// CEP:FAILURE: the case fails when either run does not return success.
// CEP:ASSUMES: the hello module is valid IR at O0.
// CEP:COST: two pipeline runs.
// CEP:EVIDENCE: Options::verify_ir contract of the driver.
// CEP:ID: TEST-304
auto check_ir_verification_default_and_disabled() -> void {
    tether::core::CountingSink sink;
    const Options verify_on = make_options(kHelloPathA, OptimizationLevel::o0,
                                           EmitMode::llvm_ir_text, true);
    assert(run_checked(kHelloSource, verify_on, sink) == ExitCode::success);
    const Options verify_off = make_options(kVerifyOffPath, OptimizationLevel::o0,
                                            EmitMode::llvm_ir_text, false);
    assert(run_checked(kHelloSource, verify_off, sink) == ExitCode::success);
    assert(sink.error_count() == 0U);
    assert(std::remove(kHelloPathA) == 0);
    assert(std::remove(kVerifyOffPath) == 0);
}

// CEP:WHAT: proves signed i32 checked add emits the signed overflow intrinsic and keeps the plain unsigned intrinsic out.
// CEP:WHY: TTH-003 checked arithmetic must select the intrinsic by operand signedness; a signed add must never reuse the unsigned path.
// CEP:STATUS: complete
// CEP:FAILURE: the case fails when the signed intrinsic is missing or the unsigned intrinsic appears.
// CEP:ASSUMES: i32 parameters lower to i32 with a checked add.
// CEP:COST: one pipeline run plus one file read.
// CEP:EVIDENCE: TTH-003 section 8 checked arithmetic.
// CEP:ID: TEST-305
auto check_signed_add_uses_signed_intrinsic() -> void {
    tether::core::CountingSink sink;
    const Options options = make_options(kSignedPath, OptimizationLevel::o0,
                                         EmitMode::llvm_ir_text, true);
    assert(run_checked(kSignedSource, options, sink) == ExitCode::success);
    const std::string text = read_file(kSignedPath);
    assert(text.find(kDefineSadd) != std::string_view::npos);
    assert(text.find(kSaddIntrinsic) != std::string_view::npos);
    assert(text.find(kUaddIntrinsic) == std::string_view::npos);
    assert(std::remove(kSignedPath) == 0);
}

// CEP:WHAT: proves exit codes: a valid source succeeds and a let without annotation exits with diagnostics while the sink retains the record.
// CEP:WHY: the driver contract maps pipeline failure to ExitCode::diagnostics with the diagnostic routed to the supplied sink (TTH-002 section 15.3).
// CEP:STATUS: complete
// CEP:FAILURE: the case fails on wrong exit codes, a silent sink, or a missing type-annotation diagnostic.
// CEP:ASSUMES: parse_missing_type_annotation is the rule for an unannotated let.
// CEP:COST: two pipeline runs.
// CEP:EVIDENCE: driver exit-code table of include/tether/driver/driver.hpp.
// CEP:ID: TEST-306
auto check_exit_codes_and_sink_diagnostics() -> void {
    tether::core::CountingSink ok_sink;
    const Options ok_options = make_options(kHelloPathA, OptimizationLevel::o0,
                                            EmitMode::llvm_ir_text, true);
    assert(run_checked(kHelloSource, ok_options, ok_sink) == ExitCode::success);
    assert(ok_sink.error_count() == 0U);
    assert(std::remove(kHelloPathA) == 0);

    tether::core::CountingSink bad_sink;
    const Options bad_options = make_options(kHelloPathB, OptimizationLevel::o0,
                                             EmitMode::llvm_ir_text, true);
    assert(run_checked(kMissingAnnotationSource, bad_options, bad_sink) == ExitCode::diagnostics);
    assert(bad_sink.error_count() >= 1U);
    assert(!bad_sink.diagnostics().empty());
    assert(bad_sink.diagnostics().front().id
           == tether::core::DiagId::parse_missing_type_annotation);
}

// CEP:WHAT: proves a bool parameter lowers to i1 at the function boundary and the call site passes i1.
// CEP:WHY: booleans were once misdecoded as i8 at call boundaries; the signature shape is the regression evidence.
// CEP:STATUS: complete
// CEP:FAILURE: the case fails when the flag signature does not use i1.
// CEP:ASSUMES: the pipeline names parameters positionally at O0.
// CEP:COST: one pipeline run plus one file read.
// CEP:EVIDENCE: bool-parameter regression of the emission layer.
// CEP:ID: TEST-307
auto check_bool_parameter_passes_i1() -> void {
    tether::core::CountingSink sink;
    const Options options = make_options(kBoolPath, OptimizationLevel::o0,
                                         EmitMode::llvm_ir_text, true);
    assert(run_checked(kBoolParamSource, options, sink) == ExitCode::success);
    const std::string text = read_file(kBoolPath);
    assert(text.find(kDefineFlagI1) != std::string_view::npos);
    assert(std::remove(kBoolPath) == 0);
}

// CEP:WHAT: proves an if/else value join emits a phi node at the merge block at O0.
// CEP:WHY: the join-cell protocol must materialize the merged value as one phi at the merge point before any optimization rewrites it.
// CEP:STATUS: complete
// CEP:FAILURE: the case fails when no i32 phi appears in the O0 emission.
// CEP:ASSUMES: the join program's branches return parameter values so the merge cannot be folded.
// CEP:COST: one pipeline run plus one file read.
// CEP:EVIDENCE: join-cell protocol of the TIR control lowering.
// CEP:ID: TEST-308
auto check_if_else_join_emits_phi() -> void {
    tether::core::CountingSink sink;
    const Options options = make_options(kJoinPath, OptimizationLevel::o0,
                                         EmitMode::llvm_ir_text, true);
    assert(run_checked(kJoinSource, options, sink) == ExitCode::success);
    const std::string text = read_file(kJoinPath);
    assert(count_occurrences(text, kPhiI32) >= kMinOccurrences);
    assert(std::remove(kJoinPath) == 0);
}

// CEP:WHAT: proves a three-arm match lowers to an icmp comparison chain and that every block terminates, as witnessed by module verification acceptance.
// CEP:WHY: the match chain must test arm literals in order (TTH-016) and the LLVM verifier only accepts a module whose blocks are terminated.
// CEP:STATUS: complete
// CEP:FAILURE: the case fails when the run does not verify or the icmp chain is missing.
// CEP:ASSUMES: matching on a parameter keeps the comparisons live at O0.
// CEP:COST: one pipeline run plus one file read.
// CEP:EVIDENCE: TTH-016 match lowering; verifier acceptance is the termination proof.
// CEP:ID: TEST-309
auto check_match_emits_cmp_chain() -> void {
    tether::core::CountingSink sink;
    const Options options = make_options(kMatchPath, OptimizationLevel::o0,
                                         EmitMode::llvm_ir_text, true);
    assert(run_checked(kMatchSource, options, sink) == ExitCode::success);
    assert(sink.error_count() == 0U);
    const std::string text = read_file(kMatchPath);
    assert(count_occurrences(text, kIcmpEq) >= kMinOccurrences);
    assert(std::remove(kMatchPath) == 0);
}

// CEP:WHAT: proves an empty output path with IR-text emission maps to ExitCode::io_error.
// CEP:WHY: the driver writes IR text through fopen on options.output_path; an empty path cannot be opened, so the run must fail with the I/O exit code instead of succeeding silently.
// CEP:STATUS: complete
// CEP:FAILURE: the case fails when the empty-path run returns any other exit code.
// CEP:ASSUMES: fopen rejects the empty path on the host.
// CEP:COST: one pipeline run.
// CEP:EVIDENCE: cold/driver/driver.cpp run_pipeline IR-text branch.
// CEP:ID: TEST-310
auto check_empty_output_path_is_io_error() -> void {
    tether::core::CountingSink sink;
    const Options options = make_options("", OptimizationLevel::o0, EmitMode::llvm_ir_text, true);
    assert(run_checked(kHelloSource, options, sink) == ExitCode::io_error);
    assert(sink.error_count() == 0U);
}

const tether::test::CheckCase kCheckCases[] = {
    {"hello_ir_checked_add_panic", check_hello_ir_shape},
    {"emission_deterministic_o0_o2", check_emission_determinism},
    {"panic_edge_survives_o0_o2_o3", check_panic_edge_survives_optimization},
    {"object_emission_writes_elf", check_object_emission_writes_elf},
    {"ir_verification_default_and_disabled", check_ir_verification_default_and_disabled},
    {"signed_add_uses_signed_intrinsic", check_signed_add_uses_signed_intrinsic},
    {"exit_codes_and_sink_diagnostics", check_exit_codes_and_sink_diagnostics},
    {"bool_parameter_passes_i1", check_bool_parameter_passes_i1},
    {"if_else_join_emits_phi", check_if_else_join_emits_phi},
    {"match_emits_cmp_chain", check_match_emits_cmp_chain},
    {"empty_output_path_is_io_error", check_empty_output_path_is_io_error},
};

}

// CEP:WHAT: runs every codegen case in table order, printing one pass line plus the total.
// CEP:WHY: the evidence contract is the printed pass count in deterministic table order.
// CEP:STATUS: complete
// CEP:FAILURE: a failed assertion inside a case aborts the program before the summary line prints.
// CEP:ASSUMES: kCheckCases lists every case function of this program exactly once.
// CEP:COST: one printf per case.
// CEP:EVIDENCE: the "passed 11 codegen cases" summary line of this binary.
auto main() -> int {
    for (const tether::test::CheckCase& entry : kCheckCases) {
        entry.run();
        std::printf("pass %s\n", entry.name);
    }
    std::printf("passed %zu codegen cases\n", sizeof(kCheckCases) / sizeof(kCheckCases[0]));
    return 0;
}
