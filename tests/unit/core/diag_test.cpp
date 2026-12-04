// CEP:FILE: tests/unit/core/diag_test.cpp
// CEP:WHAT: Assert-based unit tests for the diagnostic record, the CountingSink contract, ordering, retention, and canonical text rendering.
// CEP:WHY: Diagnostics must be counted and ordered deterministically and rendered byte-for-byte stably, because the pipeline gates every stage on them (TTH-002 section 15.3).
// CEP:CLASS: CC
// CEP:STATUS: complete
// CEP:FAILURE: a failed assertion aborts the binary through the standard assert path; no silent substitutions exist.
// CEP:ASSUMES: single-threaded emission; the canonical message table covers every DiagId, which the completeness case asserts directly.
// CEP:COST: microseconds per case; standard-container storage bounded by kMaxStoredDiagnostics.
// CEP:EVIDENCE: main() prints one pass line per check case and exits zero only when every assertion holds.

#include <cassert>
#include <cstdint>
#include <cstdio>
#include <string>
#include <vector>

#include "tether/core/diag.hpp"
#include "tether/core/diag_sink.hpp"

namespace {

constexpr std::uint32_t kOffsetTen = 10U;
constexpr std::uint32_t kOffsetTwenty = 20U;
constexpr std::uint32_t kOffsetThirty = 30U;
constexpr std::size_t kTwoRecords = 2U;
constexpr std::size_t kThreeRecords = 3U;
constexpr std::size_t kFourRecords = 4U;
constexpr std::size_t kThirdRecordIndex = 2U;
constexpr std::size_t kOverflowSpareCount = 5U;
constexpr std::size_t kOverflowEmitCount = tether::core::kMaxStoredDiagnostics + kOverflowSpareCount;
constexpr std::uint32_t kUnknownIdValue = 999999U;
constexpr tether::core::SourceRange kSampleRange{
    tether::core::Position{1U, 1U, 0U}, tether::core::Position{1U, 1U, 1U}};

// Every DiagId except the none sentinel; the completeness case asserts each has a canonical message.
constexpr tether::core::DiagId kAllDiagnosticIds[] = {
    tether::core::DiagId::lex_unicode_identifier, tether::core::DiagId::lex_bad_escape,
    tether::core::DiagId::lex_unsuffixed_integer, tether::core::DiagId::lex_integer_overflow,
    tether::core::DiagId::lex_unterminated_block_comment, tether::core::DiagId::lex_unterminated_string,
    tether::core::DiagId::lex_unknown_character, tether::core::DiagId::lex_invalid_suffix,
    tether::core::DiagId::lex_digit_separator_misplaced, tether::core::DiagId::lex_reserved_construct,
    tether::core::DiagId::parse_missing_type_annotation, tether::core::DiagId::parse_missing_return_type,
    tether::core::DiagId::parse_missing_effects, tether::core::DiagId::parse_missing_semicolon,
    tether::core::DiagId::parse_missing_block_brace, tether::core::DiagId::parse_incomplete_match,
    tether::core::DiagId::parse_invalid_generic_argument, tether::core::DiagId::parse_invalid_attribute,
    tether::core::DiagId::parse_invalid_pattern, tether::core::DiagId::parse_depth_exceeded,
    tether::core::DiagId::parse_expected_token, tether::core::DiagId::parse_invalid_operator_grouping,
    tether::core::DiagId::parse_reserved_construct, tether::core::DiagId::parse_missing_fn_body,
    tether::core::DiagId::parse_invalid_literal_suffix, tether::core::DiagId::parse_nested_limit,
    tether::core::DiagId::name_undefined, tether::core::DiagId::name_ambiguous,
    tether::core::DiagId::name_shadowing, tether::core::DiagId::name_visibility,
    tether::core::DiagId::name_duplicate, tether::core::DiagId::name_cycle,
    tether::core::DiagId::type_mismatch, tether::core::DiagId::type_no_inference,
    tether::core::DiagId::type_implicit_conversion, tether::core::DiagId::type_unknown,
    tether::core::DiagId::type_generic_argument_required, tether::core::DiagId::type_variance_reserved,
    tether::core::DiagId::type_missing_lifetime, tether::core::DiagId::type_recursive_indirection,
    tether::core::DiagId::type_unsized_local, tether::core::DiagId::type_layout_attribute_required,
    tether::core::DiagId::borrow_conflict, tether::core::DiagId::move_of_borrowed,
    tether::core::DiagId::use_after_move, tether::core::DiagId::borrow_escapes_region,
    tether::core::DiagId::double_destruction, tether::core::DiagId::missing_destruction,
    tether::core::DiagId::use_uninitialized, tether::core::DiagId::partial_move_destructor,
    tether::core::DiagId::context_crossing, tether::core::DiagId::interrupt_shared_violation,
    tether::core::DiagId::reentrant_acquisition, tether::core::DiagId::self_referential_struct,
    tether::core::DiagId::effect_missing, tether::core::DiagId::effect_authority,
    tether::core::DiagId::effect_operator_restriction, tether::core::DiagId::match_not_exhaustive,
    tether::core::DiagId::match_unreachable_arm, tether::core::DiagId::match_mixed_binding_modes,
    tether::core::DiagId::loop_missing_break_value, tether::core::DiagId::shadowing,
    tether::core::DiagId::unused_owned_value, tether::core::DiagId::unsafe_outside_block,
    tether::core::DiagId::unsafe_missing_contract, tether::core::DiagId::unsafe_wrong_authority,
    tether::core::DiagId::lower_unsupported_construct, tether::core::DiagId::llvm_verification_failed,
    tether::core::DiagId::driver_usage, tether::core::DiagId::driver_file_read,
    tether::core::DiagId::driver_output_write, tether::core::DiagId::driver_capacity_exceeded,
};

// One-statement record builders shared by the sink cases.
auto range_at(std::uint32_t offset) -> tether::core::SourceRange {
    return tether::core::SourceRange{tether::core::Position{1U, 1U, offset}, tether::core::Position{1U, 1U, offset + 1U}};
}
// CEP:WHAT: builds a canonical error record for DiagId::name_undefined at a given byte offset.
// CEP:WHY: sink cases need records differing only in offset so ordering tests isolate sorting.
// CEP:STATUS: complete
// CEP:FAILURE: none; the aggregate initializer cannot fail.
// CEP:ASSUMES: Stage::name and Severity::error are valid members for this diagnostic id.
// CEP:COST: constant time.
// CEP:EVIDENCE: helper of the sink cases in tests/unit/core/diag_test.cpp.
auto error_at(std::uint32_t offset) -> tether::core::Diagnostic {
    return tether::core::Diagnostic{tether::core::DiagId::name_undefined, tether::core::Stage::name,
        tether::core::Severity::error, range_at(offset)};
}

// CEP:WHAT: proves the default Diagnostic record carries the none id, the lex stage, error severity, and an empty range.
// CEP:WHY: stages construct records with designated initializers, so the defaults must be the documented safe state.
// CEP:STATUS: complete
// CEP:FAILURE: the case fails if any default member drifts from the documented value.
// CEP:ASSUMES: Diagnostic aggregates the four members with the initializers declared in diag.hpp.
// CEP:COST: constant time.
// CEP:EVIDENCE: record-default coverage of tests/unit/core/diag_test.cpp.
auto check_diagnostic_record_defaults() -> void {
    const tether::core::Diagnostic diagnostic{};
    assert(diagnostic.id == tether::core::DiagId::none);
    assert(diagnostic.stage == tether::core::Stage::lex);
    assert(diagnostic.severity == tether::core::Severity::error);
    assert(diagnostic.range.begin.line == 1U);
}

// CEP:WHAT: proves the sink counts errors, warnings, and notes independently and totals them.
// CEP:WHY: the pipeline decides whether to continue by reading these counters, so they must be exact.
// CEP:STATUS: complete
// CEP:FAILURE: the case fails if any counter misses or double-counts an emission.
// CEP:ASSUMES: each severity maps to exactly one counter.
// CEP:COST: four emissions plus assertions.
// CEP:EVIDENCE: counting coverage of tests/unit/core/diag_test.cpp.
auto check_sink_counts_severities() -> void {
    tether::core::CountingSink sink{};
    sink.emit(tether::core::Diagnostic{tether::core::DiagId::lex_bad_escape, tether::core::Stage::lex, tether::core::Severity::error, kSampleRange});
    sink.emit(tether::core::Diagnostic{tether::core::DiagId::lex_invalid_suffix, tether::core::Stage::lex, tether::core::Severity::warning, kSampleRange});
    sink.emit(tether::core::Diagnostic{tether::core::DiagId::name_ambiguous, tether::core::Stage::name, tether::core::Severity::note, kSampleRange});
    sink.emit(tether::core::Diagnostic{tether::core::DiagId::type_mismatch, tether::core::Stage::types, tether::core::Severity::error, kSampleRange});
    assert(sink.error_count() == kTwoRecords);
    assert(sink.warning_count() == 1U);
    assert(sink.note_count() == 1U);
    assert(sink.total_count() == kFourRecords);
}

// CEP:WHAT: proves the sink stores records sorted by byte offset regardless of emission order.
// CEP:WHY: identical input must produce an identical diagnostic sequence on every run (determinism requirement).
// CEP:STATUS: complete
// CEP:FAILURE: the case fails if the stored sequence is not ascending by offset.
// CEP:ASSUMES: emissions arrive from a single thread in this test.
// CEP:COST: three emissions plus assertions.
// CEP:EVIDENCE: ordering coverage of tests/unit/core/diag_test.cpp.
auto check_sink_sorts_by_offset() -> void {
    tether::core::CountingSink sink{};
    sink.emit(error_at(kOffsetThirty));
    sink.emit(error_at(kOffsetTen));
    sink.emit(error_at(kOffsetTwenty));
    const std::vector<tether::core::Diagnostic>& stored = sink.diagnostics();
    assert(stored.size() == kThreeRecords);
    assert(stored[0].range.begin.offset == kOffsetTen);
    assert(stored[1].range.begin.offset == kOffsetTwenty);
    assert(stored[kThirdRecordIndex].range.begin.offset == kOffsetThirty);
}

// CEP:WHAT: proves emission beyond the retention cap still counts every record while storing only the cap.
// CEP:WHY: counting must never stop when storage fills, or the pipeline would under-report failures.
// CEP:STATUS: complete
// CEP:FAILURE: the case fails if total or error counts miss a single emission or storage exceeds the cap.
// CEP:ASSUMES: kMaxStoredDiagnostics is the retention bound declared in diag_sink.hpp.
// CEP:COST: kOverflowEmitCount emissions.
// CEP:EVIDENCE: retention coverage of tests/unit/core/diag_test.cpp.
auto check_sink_retention_cap_counts_all() -> void {
    tether::core::CountingSink sink{};
    for (std::uint32_t i = 0U; i < kOverflowEmitCount; i += 1U) {
        sink.emit(error_at(i));
    }
    assert(sink.total_count() == kOverflowEmitCount);
    assert(sink.error_count() == kOverflowEmitCount);
    assert(sink.diagnostics().size() == tether::core::kMaxStoredDiagnostics);
}

// CEP:WHAT: proves the concrete sink satisfies the DiagSink interface through a base-class reference.
// CEP:WHY: compiler stages hold DiagSink references, so virtual dispatch must reach the counting implementation.
// CEP:STATUS: complete
// CEP:FAILURE: the case fails if an emission or counter read through the base reference diverges from the concrete sink.
// CEP:ASSUMES: CountingSink overrides all three pure virtuals of DiagSink.
// CEP:COST: one emission plus assertions.
// CEP:EVIDENCE: interface coverage of tests/unit/core/diag_test.cpp.
auto check_sink_serves_base_interface() -> void {
    tether::core::CountingSink sink{};
    tether::core::DiagSink& interface = sink;
    interface.emit(error_at(kOffsetTen));
    assert(interface.error_count() == 1U);
    assert(interface.warning_count() == 0U);
    assert(sink.diagnostics().size() == 1U);
}

// CEP:WHAT: proves collect_diagnostics returns an owned copy equal to the stored sequence.
// CEP:WHY: consumers snapshot findings without retaining the sink itself.
// CEP:STATUS: complete
// CEP:FAILURE: the case fails if the copy is empty, reordered, or misses a record.
// CEP:ASSUMES: the stored sequence is already sorted at every emission.
// CEP:COST: two emissions plus one bounded copy.
// CEP:EVIDENCE: collection coverage of tests/unit/core/diag_test.cpp.
auto check_collect_diagnostics_copies() -> void {
    tether::core::CountingSink sink{};
    sink.emit(error_at(kOffsetTen));
    sink.emit(error_at(kOffsetTwenty));
    const std::vector<tether::core::Diagnostic> collected = tether::core::collect_diagnostics(sink);
    assert(collected.size() == kTwoRecords);
    assert(collected[0].range.begin.offset == kOffsetTen);
    assert(collected[1].range.begin.offset == kOffsetTwenty);
}

// CEP:WHAT: proves diagnostic_order_less tie-breaks equal offsets by id and is antisymmetric.
// CEP:WHY: the canonical order must be a strict total order for the sorted insert to be stable.
// CEP:STATUS: complete
// CEP:FAILURE: the case fails if the comparator reports the wrong direction or claims a record less than itself.
// CEP:ASSUMES: lex_bad_escape has a smaller enumerator value than lex_integer_overflow.
// CEP:COST: constant time.
// CEP:EVIDENCE: comparator coverage of tests/unit/core/diag_test.cpp.
auto check_order_tiebreaks_by_id() -> void {
    const tether::core::Diagnostic left{tether::core::DiagId::lex_bad_escape, tether::core::Stage::lex, tether::core::Severity::error, kSampleRange};
    const tether::core::Diagnostic right{tether::core::DiagId::lex_integer_overflow, tether::core::Stage::lex, tether::core::Severity::error, kSampleRange};
    assert(tether::core::diagnostic_order_less(left, right));
    assert(!tether::core::diagnostic_order_less(right, left));
    assert(!tether::core::diagnostic_order_less(left, left));
}

// CEP:WHAT: proves format_diagnostic renders the exact canonical error line including position.
// CEP:WHY: golden logs compare this rendering byte for byte across compiler versions.
// CEP:STATUS: complete
// CEP:FAILURE: the case fails if any component of the rendered line drifts.
// CEP:ASSUMES: kSampleRange begins at line one column one so the position suffix is fixed.
// CEP:COST: one string construction.
// CEP:EVIDENCE: text-rendering coverage of tests/unit/core/diag_test.cpp.
auto check_format_error_text() -> void {
    const tether::core::Diagnostic diagnostic{tether::core::DiagId::lex_unicode_identifier, tether::core::Stage::lex, tether::core::Severity::error, kSampleRange};
    const std::string text = tether::core::format_diagnostic(diagnostic);
    assert(text == "error[lex] identifier contains non-ASCII bytes (1:1)");
}

// CEP:WHAT: proves format_diagnostic renders warning and note severities through the same canonical form.
// CEP:WHY: every severity must appear in logs with a stable, distinguishable prefix.
// CEP:STATUS: complete
// CEP:FAILURE: the case fails if either rendered line drifts from its canonical text.
// CEP:ASSUMES: the message table texts for parse_missing_semicolon and name_undefined are fixed.
// CEP:COST: two string constructions.
// CEP:EVIDENCE: text-rendering coverage of tests/unit/core/diag_test.cpp.
auto check_format_warning_and_note_text() -> void {
    const tether::core::Diagnostic warning{tether::core::DiagId::parse_missing_semicolon, tether::core::Stage::parse, tether::core::Severity::warning, kSampleRange};
    const tether::core::Diagnostic note{tether::core::DiagId::name_undefined, tether::core::Stage::name, tether::core::Severity::note, kSampleRange};
    assert(tether::core::format_diagnostic(warning) == "warning[parse] statement is missing a terminating semicolon (1:1)");
    assert(tether::core::format_diagnostic(note) == "note[name] name is not defined in this scope (1:1)");
}

// CEP:WHAT: proves every severity maps to its canonical lowercase name.
// CEP:WHY: machine readers key on the severity token in the rendered line.
// CEP:STATUS: complete
// CEP:FAILURE: the case fails if any severity renders under the wrong name.
// CEP:ASSUMES: the Severity enumeration has exactly the three documented values.
// CEP:COST: constant time.
// CEP:EVIDENCE: name-table coverage of tests/unit/core/diag_test.cpp.
auto check_severity_names() -> void {
    assert(tether::core::diagnostic_severity_name(tether::core::Severity::error) == "error");
    assert(tether::core::diagnostic_severity_name(tether::core::Severity::warning) == "warning");
    assert(tether::core::diagnostic_severity_name(tether::core::Severity::note) == "note");
}

// CEP:WHAT: proves every stage maps to its canonical lowercase name.
// CEP:WHY: machine readers key on the stage token in the rendered line.
// CEP:STATUS: complete
// CEP:FAILURE: the case fails if any stage renders under the wrong name.
// CEP:ASSUMES: the Stage enumeration has exactly the nine documented values.
// CEP:COST: constant time.
// CEP:EVIDENCE: name-table coverage of tests/unit/core/diag_test.cpp.
auto check_stage_names() -> void {
    assert(tether::core::diagnostic_stage_name(tether::core::Stage::lex) == "lex");
    assert(tether::core::diagnostic_stage_name(tether::core::Stage::parse) == "parse");
    assert(tether::core::diagnostic_stage_name(tether::core::Stage::name) == "name");
    assert(tether::core::diagnostic_stage_name(tether::core::Stage::types) == "types");
    assert(tether::core::diagnostic_stage_name(tether::core::Stage::borrow) == "borrow");
    assert(tether::core::diagnostic_stage_name(tether::core::Stage::effects) == "effects");
    assert(tether::core::diagnostic_stage_name(tether::core::Stage::match) == "match");
    assert(tether::core::diagnostic_stage_name(tether::core::Stage::lower) == "lower");
    assert(tether::core::diagnostic_stage_name(tether::core::Stage::llvm) == "llvm");
}

// CEP:WHAT: proves unknown and sentinel ids render as the fixed unknown text instead of failing.
// CEP:WHY: a message lookup must never dereference an unhandled id, matching the documented FAILURE path.
// CEP:STATUS: complete
// CEP:FAILURE: the case fails if either the none id or an out-of-table id renders anything else.
// CEP:ASSUMES: kUnknownIdValue names no enumerator in diag.hpp.
// CEP:COST: constant time.
// CEP:EVIDENCE: unknown-id coverage of tests/unit/core/diag_test.cpp.
auto check_unknown_id_renders_unknown_text() -> void {
    assert(tether::core::diagnostic_message(tether::core::DiagId::none) == "unknown diagnostic");
    const auto unlisted = static_cast<tether::core::DiagId>(kUnknownIdValue);
    assert(tether::core::diagnostic_message(unlisted) == "unknown diagnostic");
}

// CEP:WHAT: proves every real DiagId in the completeness table renders a message other than the unknown text.
// CEP:WHY: the message table must cover the whole enumeration or some finding would render without its rule name.
// CEP:STATUS: complete
// CEP:FAILURE: the case fails if any listed id renders as "unknown diagnostic".
// CEP:ASSUMES: kAllDiagnosticIds lists every DiagId enumerator except none.
// CEP:COST: one table scan.
// CEP:EVIDENCE: completeness coverage of tests/unit/core/diag_test.cpp.
auto check_every_id_has_canonical_message() -> void {
    for (const tether::core::DiagId id : kAllDiagnosticIds) {
        assert(tether::core::diagnostic_message(id) != "unknown diagnostic");
    }
}

struct CheckCase {
    const char* name;
    void (*run)();
};

constexpr CheckCase kCheckCases[] = {
    {"record_defaults", check_diagnostic_record_defaults},
    {"counts_severities", check_sink_counts_severities},
    {"sorts_by_offset", check_sink_sorts_by_offset},
    {"retention_cap_counts_all", check_sink_retention_cap_counts_all},
    {"serves_base_interface", check_sink_serves_base_interface},
    {"collect_copies", check_collect_diagnostics_copies},
    {"order_tiebreaks_by_id", check_order_tiebreaks_by_id},
    {"format_error_text", check_format_error_text},
    {"format_warning_and_note_text", check_format_warning_and_note_text},
    {"severity_names", check_severity_names},
    {"stage_names", check_stage_names},
    {"unknown_id_text", check_unknown_id_renders_unknown_text},
    {"every_id_has_message", check_every_id_has_canonical_message},
};

}

// CEP:WHAT: runs every diag case in table order and prints one pass line per case plus the total.
// CEP:WHY: the evidence contract is the printed pass count in deterministic table order.
// CEP:STATUS: complete
// CEP:FAILURE: a failed assertion inside a case aborts the program before the summary line prints.
// CEP:ASSUMES: kCheckCases lists every case function of this program exactly once.
// CEP:COST: one printf per case.
// CEP:EVIDENCE: the "passed 13 diag cases" summary line of this binary.
auto main() -> int {
    for (const CheckCase& entry : kCheckCases) {
        entry.run();
        std::printf("pass %s\n", entry.name);
    }
    std::printf("passed %zu diag cases\n", sizeof(kCheckCases) / sizeof(kCheckCases[0]));
    return 0;
}
