// CEP:FILE: include/tether/core/diag.hpp
// CEP:WHAT: Diagnostic identifiers, severities, records, and the sink interface used by every compiler stage.
// CEP:WHY: The specification requires deterministic, machine-readable diagnostics that name the exact rule violated (TTH-002 section 15.3).
// CEP:CLASS: CC
// CEP:STATUS: complete
// CEP:FAILURE: none; the sink interface returns void, the pipeline counts findings.
// CEP:ASSUMES: Diagnostic text is UTF-8; identifiers are stable across the 0.1 release.
// CEP:COST: value types and one virtual call per emitted diagnostic; no allocation inside the record.
// CEP:EVIDENCE: unit tests tests/unit/core/diag_test.cpp.

#pragma once

#include <cstdint>

#include "tether/core/source.hpp"

namespace tether::core {

enum class Severity : std::uint8_t {
    error = 0,
    warning = 1,
    note = 2,
};

enum class Stage : std::uint8_t {
    lex = 0,
    parse = 1,
    name = 2,
    types = 3,
    borrow = 4,
    effects = 5,
    match = 6,
    lower = 7,
    llvm = 8,
    verify = 9,
};

enum class DiagId : std::uint32_t {
    none = 0,

    // Lexer (TTH-002 conformance LEX-*).
    lex_unicode_identifier = 1001,
    lex_bad_escape = 1002,
    lex_unsuffixed_integer = 1003,
    lex_integer_overflow = 1004,
    lex_unterminated_block_comment = 1005,
    lex_unterminated_string = 1006,
    lex_unknown_character = 1007,
    lex_invalid_suffix = 1008,
    lex_digit_separator_misplaced = 1009,
    lex_reserved_construct = 1010,

    // Parser (TTH-002 conformance PAR-*).
    parse_missing_type_annotation = 2001,
    parse_missing_return_type = 2002,
    parse_missing_effects = 2003,
    parse_missing_semicolon = 2004,
    parse_missing_block_brace = 2005,
    parse_incomplete_match = 2006,
    parse_invalid_generic_argument = 2007,
    parse_invalid_attribute = 2008,
    parse_invalid_pattern = 2009,
    parse_depth_exceeded = 2010,
    parse_expected_token = 2011,
    parse_invalid_operator_grouping = 2012,
    parse_reserved_construct = 2013,
    parse_missing_fn_body = 2014,
    parse_invalid_literal_suffix = 2015,
    parse_nested_limit = 2016,
    parse_module_not_first = 2017,
    parse_import_not_first = 2018,

    // Name resolution.
    name_undefined = 3001,
    name_ambiguous = 3002,
    name_shadowing = 3003,
    name_visibility = 3004,
    name_duplicate = 3005,
    name_cycle = 3006,
    name_not_imported = 3007,
    module_unknown_import = 3008,
    module_duplicate_path = 3009,
    module_duplicate_import = 3010,

    // Types (TTH-003).
    type_mismatch = 4001,
    type_no_inference = 4002,
    type_implicit_conversion = 4003,
    type_unknown = 4004,
    type_generic_argument_required = 4005,
    type_variance_reserved = 4006,
    type_missing_lifetime = 4007,
    type_recursive_indirection = 4008,
    type_unsized_local = 4009,
    type_layout_attribute_required = 4010,

    // Ownership and borrowing (TTH-004).
    borrow_conflict = 5001,
    move_of_borrowed = 5002,
    use_after_move = 5003,
    borrow_escapes_region = 5004,
    double_destruction = 5005,
    missing_destruction = 5006,
    use_uninitialized = 5007,
    partial_move_destructor = 5008,
    context_crossing = 5009,
    interrupt_shared_violation = 5010,
    reentrant_acquisition = 5011,
    self_referential_struct = 5012,
    assign_immutable = 5013,

    // Effects (TTH-007).
    effect_missing = 6001,
    effect_authority = 6002,
    effect_operator_restriction = 6003,

    // Match and control flow (TTH-016).
    match_not_exhaustive = 7001,
    match_unreachable_arm = 7002,
    match_mixed_binding_modes = 7003,
    loop_missing_break_value = 7004,
    shadowing = 7005,
    unused_owned_value = 7006,

    // Unsafe (TTH-010).
    unsafe_outside_block = 8001,
    unsafe_missing_contract = 8002,
    unsafe_wrong_authority = 8003,

    // Lowering and backend.
    lower_unsupported_construct = 9001,
    llvm_verification_failed = 9002,

    // Verification engine (TTH-006, CEP-SMT-01).
    verify_unproven_obligation = 9010,
    verify_unsupported_payload = 9011,
    verify_contract_not_bool = 9012,
    verify_missing_verdicts = 9013,
    verify_unauthorized_assumption = 9014,
    driver_usage = 9500,
    driver_file_read = 9501,
    driver_output_write = 9502,
    driver_capacity_exceeded = 9503,
};

struct Diagnostic {
    DiagId id = DiagId::none;
    Stage stage = Stage::lex;
    Severity severity = Severity::error;
    SourceRange range{};
};

class DiagSink {
public:
    DiagSink() = default;
    virtual ~DiagSink() = default;
    DiagSink(const DiagSink&) = delete;
    DiagSink& operator=(const DiagSink&) = delete;
    DiagSink(DiagSink&&) = delete;
    DiagSink& operator=(DiagSink&&) = delete;

    virtual auto emit(const Diagnostic& diagnostic) -> void = 0;

    [[nodiscard]] virtual auto error_count() const noexcept -> std::uint32_t = 0;
    [[nodiscard]] virtual auto warning_count() const noexcept -> std::uint32_t = 0;
};

}

// CEP:ID: CORE-002
