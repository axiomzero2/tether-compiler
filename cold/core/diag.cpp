// CEP:FILE: cold/core/diag.cpp
// CEP:WHAT: CountingSink with deterministically sorted diagnostic storage, the canonical message table, and the text formatter.
// CEP:WHY: Diagnostics must be reproducible byte-for-byte across runs and named by exact rule id (TTH-002 section 15.3).
// CEP:CLASS: CEP-1
// CEP:STATUS: complete
// CEP:FAILURE: none; retained-record overflow drops the record but keeps the counts; no exception escapes this unit.
// CEP:ASSUMES: records arrive from a single thread; Diagnostic values are trivially copyable; the message table is complete over DiagId.
// CEP:COST: bounded vector of at most kMaxStoredDiagnostics records; O(n) sorted insert per emit; one small string per formatted diagnostic.
// CEP:EVIDENCE: tests/unit/core/diag_test.cpp asserts counting, ordering, retention, and text rendering through this sink.

#include "tether/core/diag_sink.hpp"

#include <algorithm>

namespace tether::core {

namespace {

constexpr std::size_t kDiagnosticReserveBytes = 96U;

}


// CEP:ID: DIAG-102
// CEP:WHAT: Orders diagnostics into a canonical total sequence.
// CEP:WHY: Identical input must always produce identical diagnostic order regardless of emission interleaving; the file field keeps multi-file records attributed and ordered per source.
// CEP:STATUS: complete
// CEP:FAILURE: none; pure comparison.
// CEP:ASSUMES: file identity is the primary key, offsets the secondary; id, stage, and severity break ties deterministically.
// CEP:COST: O(1) comparisons; no allocation.
// CEP:EVIDENCE: sema tests assert exact diagnostic sequences after sorting.
auto diagnostic_order_less(const Diagnostic& left, const Diagnostic& right) noexcept -> bool {
    if (left.range.begin.file != right.range.begin.file) {
        return left.range.begin.file < right.range.begin.file;
    }
    if (left.range.begin.offset != right.range.begin.offset) {
        return left.range.begin.offset < right.range.begin.offset;
    }
    if (left.range.begin.line != right.range.begin.line) {
        return left.range.begin.line < right.range.begin.line;
    }
    if (left.range.begin.column != right.range.begin.column) {
        return left.range.begin.column < right.range.begin.column;
    }
    if (left.id != right.id) {
        return static_cast<std::uint32_t>(left.id) < static_cast<std::uint32_t>(right.id);
    }
    if (left.stage != right.stage) {
        return static_cast<std::uint32_t>(left.stage) < static_cast<std::uint32_t>(right.stage);
    }
    return static_cast<std::uint32_t>(left.severity) < static_cast<std::uint32_t>(right.severity);
}

// CEP:WHAT: Appends a diagnostic into sorted storage while always updating the counters.
// CEP:WHY: Storage is bounded; counting must never stop even when retention is full.
// CEP:STATUS: complete
// CEP:FAILURE: none; capacity overflow drops the record and keeps counting.
// CEP:ASSUMES: called from one thread; the vector reserve cost is bounded by kMaxStoredDiagnostics.
// CEP:COST: O(n) insert position scan on a bounded vector; counting is O(1).
// CEP:EVIDENCE: unit tests emit more than the retention cap and still observe exact counters.
auto CountingSink::insert_sorted(const Diagnostic& diagnostic) -> void {
    if (records_.size() < kMaxStoredDiagnostics) {
        const auto position = std::upper_bound(records_.begin(), records_.end(), diagnostic,
                                               diagnostic_order_less);
        records_.insert(position, diagnostic);
    }
}

// CEP:WHAT: Receives one diagnostic, updates severity counters, and retains it in sorted order.
// CEP:WHY: Every stage funnels findings through this single deterministic sink.
// CEP:STATUS: complete
// CEP:FAILURE: none; allocation growth is bounded by kMaxStoredDiagnostics.
// CEP:ASSUMES: severity values are within the Severity enumeration.
// CEP:COST: O(1) counting plus the bounded sorted insert.
// CEP:EVIDENCE: sema tests compare error_count and warning_count after runs.
auto CountingSink::emit(const Diagnostic& diagnostic) -> void {
    switch (diagnostic.severity) {
    case Severity::error:
        errors_ += 1U;
        break;
    case Severity::warning:
        warnings_ += 1U;
        break;
    case Severity::note:
        notes_ += 1U;
        break;
    }
    insert_sorted(diagnostic);
}

// CEP:WHAT: Reports the number of retained-error counted diagnostics.
// CEP:WHY: Stages gate lowering on a nonzero error count.
// CEP:STATUS: complete
// CEP:FAILURE: none.
// CEP:ASSUMES: none.
// CEP:COST: O(1).
// CEP:EVIDENCE: asserted in every sema unit test.
auto CountingSink::error_count() const noexcept -> std::uint32_t {
    return errors_;
}

// CEP:WHAT: Reports the number of counted warnings.
// CEP:WHY: Warning totals feed the deterministic compiler report.
// CEP:STATUS: complete
// CEP:FAILURE: none.
// CEP:ASSUMES: none.
// CEP:COST: O(1).
// CEP:EVIDENCE: asserted in diagnostic unit tests.
auto CountingSink::warning_count() const noexcept -> std::uint32_t {
    return warnings_;
}

// CEP:WHAT: Reports the number of counted notes.
// CEP:WHY: Notes are counted separately so they never mask hard findings.
// CEP:STATUS: complete
// CEP:FAILURE: none.
// CEP:ASSUMES: none.
// CEP:COST: O(1).
// CEP:EVIDENCE: asserted in diagnostic unit tests.
auto CountingSink::note_count() const noexcept -> std::uint32_t {
    return notes_;
}

// CEP:WHAT: Reports the total number of counted diagnostics of every severity.
// CEP:WHY: Resource reports need the unfiltered total.
// CEP:STATUS: complete
// CEP:FAILURE: none.
// CEP:ASSUMES: none.
// CEP:COST: O(1).
// CEP:EVIDENCE: asserted alongside the retention-cap test.
auto CountingSink::total_count() const noexcept -> std::uint32_t {
    return errors_ + warnings_ + notes_;
}

// CEP:WHAT: Exposes the retained, canonically sorted diagnostic records.
// CEP:WHY: Tests and reports consume the sorted sequence directly.
// CEP:STATUS: complete
// CEP:FAILURE: none.
// CEP:ASSUMES: callers do not mutate the returned range.
// CEP:COST: O(1); the vector is already sorted at every emit.
// CEP:EVIDENCE: sema tests scan this sequence for expected ids.
auto CountingSink::diagnostics() const noexcept -> const std::vector<Diagnostic>& {
    return records_;
}

// CEP:WHAT: Maps a severity to its canonical lowercase spelling.
// CEP:WHY: Text output must be stable across compiler versions.
// CEP:STATUS: complete
// CEP:FAILURE: none; unknown values render as "error" through the switch default.
// CEP:ASSUMES: severity fits the enumeration.
// CEP:COST: O(1); no allocation.
// CEP:EVIDENCE: format_diagnostic tests.
auto diagnostic_severity_name(Severity severity) noexcept -> std::string_view {
    switch (severity) {
    case Severity::error:
        return "error";
    case Severity::warning:
        return "warning";
    case Severity::note:
        return "note";
    }
    return "error";
}

// CEP:ID: CORE-100
// CEP:WHAT: Maps a stage to its canonical lowercase spelling.
// CEP:WHY: Machine readers key on the stage token.
// CEP:STATUS: complete
// CEP:FAILURE: none; unknown values render as "lex" through the switch default.
// CEP:ASSUMES: stage fits the enumeration.
// CEP:COST: O(1); no allocation.
// CEP:EVIDENCE: format_diagnostic tests.
auto diagnostic_stage_name(Stage stage) noexcept -> std::string_view {
    switch (stage) {
    case Stage::lex:
        return "lex";
    case Stage::parse:
        return "parse";
    case Stage::name:
        return "name";
    case Stage::types:
        return "types";
    case Stage::borrow:
        return "borrow";
    case Stage::effects:
        return "effects";
    case Stage::match:
        return "match";
    case Stage::lower:
        return "lower";
    case Stage::llvm:
        return "llvm";
    case Stage::verify:
        return "verify";
    }
    return "lex";
}

// CEP:ID: DIAG-100
// CEP:WHAT: Maps every diagnostic identifier to its fixed canonical message text.
// CEP:WHY: The exact violated rule must be named identically on every run (TTH-002 section 15.3).
// CEP:STATUS: complete
// CEP:FAILURE: none; unknown ids render as "unknown diagnostic".
// CEP:ASSUMES: the table covers every DiagId declared in diag.hpp.
// CEP:COST: O(1) per lookup; no allocation; the switch is flat and bounded.
// CEP:EVIDENCE: diag message completeness is asserted by exhaustive id sampling in sema tests.
auto diagnostic_message(DiagId id) noexcept -> std::string_view {
    switch (id) {
    case DiagId::lex_unicode_identifier: return "identifier contains non-ASCII bytes";
    case DiagId::lex_bad_escape: return "invalid escape sequence in literal";
    case DiagId::lex_unsuffixed_integer: return "integer literal has no type suffix";
    case DiagId::lex_integer_overflow: return "integer literal exceeds its suffix range";
    case DiagId::lex_unterminated_block_comment: return "block comment is not terminated";
    case DiagId::lex_unterminated_string: return "string literal is not terminated";
    case DiagId::lex_unknown_character: return "character is not valid in this position";
    case DiagId::lex_invalid_suffix: return "literal suffix is not recognized";
    case DiagId::lex_digit_separator_misplaced: return "digit separator is misplaced";
    case DiagId::lex_reserved_construct: return "reserved word is rejected in this release";
    case DiagId::parse_missing_type_annotation: return "declaration is missing an explicit type annotation";
    case DiagId::parse_missing_return_type: return "function is missing an explicit return type";
    case DiagId::parse_missing_effects: return "function is missing an effect declaration";
    case DiagId::parse_missing_semicolon: return "statement is missing a terminating semicolon";
    case DiagId::parse_missing_block_brace: return "block is missing its closing brace";
    case DiagId::parse_incomplete_match: return "match expression is missing arms or braces";
    case DiagId::parse_invalid_generic_argument: return "generic argument is not valid here";
    case DiagId::parse_invalid_attribute: return "attribute is not valid at this position";
    case DiagId::parse_invalid_pattern: return "pattern is not valid in this position";
    case DiagId::parse_depth_exceeded: return "nesting depth exceeds the parse limit";
    case DiagId::parse_expected_token: return "expected token is missing";
    case DiagId::parse_invalid_operator_grouping: return "operators cannot be grouped this way";
    case DiagId::parse_reserved_construct: return "construct is reserved and rejected in this release";
    case DiagId::parse_missing_fn_body: return "function declaration is missing a body";
    case DiagId::parse_invalid_literal_suffix: return "literal suffix is not valid for this literal";
    case DiagId::parse_nested_limit: return "nesting exceeds the fixed limit";
    case DiagId::parse_module_not_first: return "module declaration must appear once, before imports and items";
    case DiagId::parse_import_not_first: return "import declarations must precede all top-level items";
    case DiagId::name_undefined: return "name is not defined in this scope";
    case DiagId::name_ambiguous: return "name resolves to more than one declaration";
    case DiagId::name_shadowing: return "declaration shadows an existing binding";
    case DiagId::name_visibility: return "declaration is not visible from this scope";
    case DiagId::name_duplicate: return "duplicate declaration of the same name";
    case DiagId::name_cycle: return "declaration cycle detected";
    case DiagId::name_not_imported: return "cross-file reference requires importing the defining module";
    case DiagId::module_unknown_import: return "import names no module of this compilation";
    case DiagId::module_duplicate_path: return "module path is declared by more than one file";
    case DiagId::module_duplicate_import: return "module is imported more than once in this file";
    case DiagId::type_mismatch: return "value type does not match the expected type";
    case DiagId::type_no_inference: return "type must be declared explicitly; inference is prohibited";
    case DiagId::type_implicit_conversion: return "implicit conversion is prohibited; use an explicit conversion";
    case DiagId::type_unknown: return "type name does not resolve to a declaration";
    case DiagId::type_generic_argument_required: return "generic declaration requires explicit arguments";
    case DiagId::type_variance_reserved: return "variance annotations are reserved and rejected in this release";
    case DiagId::type_missing_lifetime: return "reference type is missing its named lifetime";
    case DiagId::type_recursive_indirection: return "type recursion requires explicit indirection";
    case DiagId::type_unsized_local: return "unsized type is not allowed in this storage position";
    case DiagId::type_layout_attribute_required: return "type at an ABI boundary requires a layout attribute";
    case DiagId::borrow_conflict: return "borrow conflicts with an active loan on the same place";
    case DiagId::move_of_borrowed: return "value cannot be moved while a loan on it is active";
    case DiagId::use_after_move: return "value is used after its ownership has moved";
    case DiagId::borrow_escapes_region: return "reference escapes the region that authorizes it";
    case DiagId::double_destruction: return "value is destroyed more than once";
    case DiagId::missing_destruction: return "owned value reaches scope exit without a terminal action";
    case DiagId::use_uninitialized: return "value is read before it is initialized";
    case DiagId::partial_move_destructor: return "field move is prohibited for types with destructors";
    case DiagId::context_crossing: return "borrow crosses a declared execution-context boundary";
    case DiagId::interrupt_shared_violation: return "shared access violates the interrupt access rule";
    case DiagId::reentrant_acquisition: return "exclusive resource is acquired reentrantly";
    case DiagId::self_referential_struct: return "structure contains a reference into its own storage";
    case DiagId::assign_immutable: return "assignment target is not declared mut";
    case DiagId::effect_missing: return "operation requires an effect missing from the declared set";
    case DiagId::effect_authority: return "operation requires an unsafe authority that is not declared";
    case DiagId::effect_operator_restriction: return "operator implementation declares a prohibited effect";
    case DiagId::match_not_exhaustive: return "match does not cover every value of the scrutinee type";
    case DiagId::match_unreachable_arm: return "match arm is covered by an earlier unguarded arm";
    case DiagId::match_mixed_binding_modes: return "or-pattern alternatives bind with different modes";
    case DiagId::loop_missing_break_value: return "loop value is used but a break does not carry a value";
    case DiagId::shadowing: return "binding shadows an existing name";
    case DiagId::unused_owned_value: return "owned value is discarded without an explicit terminal action";
    case DiagId::unsafe_outside_block: return "unsafe operation is not inside an authorized unsafe context";
    case DiagId::unsafe_missing_contract: return "unsafe function is missing requires or ensures clauses";
    case DiagId::unsafe_wrong_authority: return "unsafe operation requires a different authority than the active one";
    case DiagId::lower_unsupported_construct: return "construct cannot be lowered by this backend";
    case DiagId::verify_unproven_obligation: return "required proof obligation is not discharged";
    case DiagId::verify_unsupported_payload: return "contract payload uses a construct the verifier cannot encode";
    case DiagId::verify_contract_not_bool: return "contract clause expression must evaluate to bool";
    case DiagId::verify_missing_verdicts: return "profile C requires an obligation-verdicts file";
    case DiagId::verify_unauthorized_assumption: return "trusted assumption is not authorized by the verdicts file";
    case DiagId::llvm_verification_failed: return "LLVM verification rejected the module";
    case DiagId::driver_usage: return "command line usage is invalid";
    case DiagId::driver_file_read: return "input file could not be read";
    case DiagId::driver_output_write: return "output could not be written";
    case DiagId::driver_capacity_exceeded: return "compiler resource limit exceeded";
    case DiagId::none:
        break;
    }
    return "unknown diagnostic";
}

// CEP:ID: DIAG-101
// CEP:WHAT: Renders one diagnostic as its canonical single-line text form.
// CEP:WHY: Golden tests and CI logs compare this exact rendering.
// CEP:STATUS: complete
// CEP:FAILURE: none; formatting only.
// CEP:ASSUMES: positions are small enough for decimal rendering.
// CEP:COST: one string allocation; components are appended once.
// CEP:EVIDENCE: format assertions in tests/unit/core/diag_test.cpp.
auto format_diagnostic(const Diagnostic& diagnostic) -> std::string {
    std::string text;
    text.reserve(kDiagnosticReserveBytes);
    text.append(diagnostic_severity_name(diagnostic.severity));
    text.append("[");
    text.append(diagnostic_stage_name(diagnostic.stage));
    text.append("] ");
    text.append(diagnostic_message(diagnostic.id));
    text.append(" (");
    text.append(std::to_string(static_cast<unsigned long long>(diagnostic.range.begin.line)));
    text.append(":");
    text.append(std::to_string(static_cast<unsigned long long>(diagnostic.range.begin.column)));
    text.append(")");
    return text;
}

// CEP:WHAT: Copies the retained diagnostics of a counting sink into a fresh vector.
// CEP:WHY: Consumers need an owned snapshot of the sorted record set.
// CEP:STATUS: complete
// CEP:FAILURE: none; bounded by the retention cap.
// CEP:ASSUMES: the sink outlives the returned copy.
// CEP:COST: one bounded vector copy.
// CEP:EVIDENCE: sema tests collect and assert id sequences.
auto collect_diagnostics(const CountingSink& sink) -> std::vector<Diagnostic> {
    return sink.diagnostics();
}

}
