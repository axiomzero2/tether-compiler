// CEP:FILE: tests/unit/parser/parser_cases.hpp
// CEP:WHAT: Shared parser-test fixture, constants, and case-function declarations.
// CEP:WHY: TTH-002 section 15 makes the PAR rows mandatory conformance and every downstream stage consumes the AST shapes asserted here.
// CEP:CLASS: CC
// CEP:STATUS: complete
// CEP:FAILURE: a failed assertion aborts the binary through the standard assert path; no silent substitutions exist.
// CEP:ASSUMES: single-threaded execution; each case owns a fresh Session with its own arena and sink; the parser owns its interner and reserves it from the session arena; one parse per session.
// CEP:COST: microseconds per case except the depth cases, which build bounded nested sources; no heap growth beyond the session storage vector.
// CEP:EVIDENCE: bound by the case table in parser_test.cpp; zero exit proves every assertion held.

#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>
#include <vector>

#include "tether/ast/ast.hpp"
#include "tether/core/arena.hpp"
#include "tether/core/diag.hpp"
#include "tether/core/diag_sink.hpp"
#include "tether/core/limits.hpp"
#include "tether/lexer/token.hpp"
#include "tether/parser/parser.hpp"
#include "tether/sema/names.hpp"

namespace tether::parser_test {

namespace ast = tether::ast;
namespace core = tether::core;
namespace lexer = tether::lexer;
namespace parser = tether::parser;
namespace builtin = tether::sema::builtin;

using DiagId = core::DiagId;
using NodeKind = ast::NodeKind;
using BinaryOp = ast::BinaryOp;
using UnaryOp = ast::UnaryOp;
using CaptureMode = ast::CaptureMode;
using LiteralSuffix = lexer::LiteralSuffix;

// --- Constants (no bare numeric literals beyond zero and one in case bodies). ---

constexpr std::size_t kSessionArenaBytes = 1U << 23U;

constexpr std::uint32_t kIndexThird = 2U;
constexpr std::uint32_t kIndexFourth = 3U;
constexpr std::uint32_t kIndexFifth = 4U;
constexpr std::uint32_t kIndexSixth = 5U;
constexpr std::uint32_t kIndexSeventh = 6U;
constexpr std::uint32_t kIndexEighth = 7U;
constexpr std::uint32_t kIndexNinth = 8U;
constexpr std::uint32_t kIndexTenth = 9U;
constexpr std::uint32_t kIndexTwelfth = 11U;

// Visibility encodings (parser.hpp keeps its copies private; the low-byte layout is the parser contract).
constexpr std::uint32_t kVisibilityPub = 1U;
constexpr std::uint32_t kVisibilityPubCrate = 2U;
constexpr std::uint32_t kVisibilityPubSuper = 3U;

// Effect bits of the TTH-007-OQ-001 enumeration (names.hpp names only the unsafe and authority bits).
constexpr std::uint32_t kEffectIoBit = 0x001U;
constexpr std::uint32_t kEffectAllocBit = 0x002U;
constexpr std::uint32_t kEffectPanicBit = 0x004U;
constexpr std::uint32_t kEffectIoAllocMask = kEffectIoBit | kEffectAllocBit;
constexpr std::uint32_t kEffectPanicIoAllocMask = kEffectPanicBit | kEffectIoAllocMask;

// Parser-local encodings: string/char literal suffixes ride the high byte of Expr::literal_kind
// (parser_expr.cpp) and the assert/assume statements carry context flags on their expr_stmt wrapper.
constexpr std::uint32_t kStringSuffixStr = 1U;
constexpr std::uint32_t kCharSuffixEncoding = 1U;
constexpr std::uint32_t kContextAssertFlag = 0x1U;
constexpr std::uint32_t kContextAssumeFlag = 0x2U;

// Literal suffix encodings derived from the token enumeration.
constexpr std::uint32_t kSuffixU32 = static_cast<std::uint32_t>(LiteralSuffix::u32);
constexpr std::uint32_t kSuffixF32 = static_cast<std::uint32_t>(LiteralSuffix::f32);

// Sample values asserted on literal and pattern nodes.
constexpr std::uint64_t kSampleTwo = 2U;
constexpr std::uint64_t kSampleThree = 3U;
constexpr std::uint64_t kSampleSix = 6U;
constexpr std::uint64_t kSampleSeven = 7U;
constexpr std::uint64_t kDigitGroupSample = 1000000U;
constexpr std::uint64_t kHexByteSample = 255U;
constexpr std::uint64_t kBinaryNibbleSample = 10U;
constexpr std::uint64_t kOctalByteSample = 63U;
constexpr std::uint64_t kSevenThousandSample = 7000U;
constexpr double kFloatSample = 2.5;

// Nesting depths for the depth-bound case; the deep forms exceed the grammar depth budget of limits.hpp.
constexpr std::size_t kDepthSafeBlocks = 400U;
constexpr std::size_t kDepthDeepBlocks = 600U;
constexpr std::size_t kDepthDeepParens = 600U;
static_assert(kDepthDeepBlocks > core::k_max_parse_depth, "deep block case must exceed the bound");
static_assert(kDepthDeepParens > core::k_max_parse_depth, "deep paren case must exceed the bound");
static_assert(kDepthSafeBlocks < core::k_max_parse_depth, "safe block case must stay under the bound");

// Source-position anchors for the position-fidelity assertions.
constexpr std::uint32_t kPar002Column = 8U;
constexpr std::uint32_t kPar003Column = 15U;
constexpr std::uint32_t kFidelityOffset = 68U;
constexpr std::uint32_t kFidelityColumn = 69U;
constexpr std::uint32_t kFirstLine = 1U;

// Counts asserted across the multi-element cases.
constexpr std::uint32_t kTwoChildren = 2U;
constexpr std::uint32_t kThreeChildren = 3U;
constexpr std::uint32_t kFourChildren = 4U;
constexpr std::uint32_t kFiveStatements = 5U;
constexpr std::uint32_t kPatternArmCount = 13U;
constexpr std::uint32_t kRecoveryItemTotal = 4U;
constexpr std::uint32_t kRecoveryErrorFloor = 3U;

// --- Session fixture shared by every parser case. ---
struct Session {
    std::vector<std::byte> storage{};
    core::BumpArena arena{};
    core::CountingSink sink{};
    std::optional<parser::Parser> parser{};
};

// Shared helper functions are declared in parser_cases.cpp and defined with their
// CEP blocks in parser_test.cpp. The case functions below are defined in parser_cases.cpp
// and registered in the kCheckCases table of parser_test.cpp.

auto check_par001_missing_type_annotation() -> void;
auto check_par002_missing_return_type() -> void;
auto check_par003_missing_effects() -> void;
auto check_par004_missing_return_accepted() -> void;
auto check_par005_precedence_shapes() -> void;
auto check_par005_associativity_shapes() -> void;
auto check_par006_missing_semicolon() -> void;
auto check_par007_missing_block_brace() -> void;
auto check_par008_incomplete_match() -> void;
auto check_par009_invalid_generic_argument() -> void;
auto check_par010_invalid_attribute_forms() -> void;
auto check_pattern_forms_all() -> void;
auto check_pattern_ref_and_open_range_rejected() -> void;
auto check_recovery_collects_distinct_errors() -> void;
auto check_depth_exceeded_reports_and_finishes() -> void;
auto check_effects_clause_masks() -> void;
auto check_attribute_forms_accepted() -> void;
auto check_let_statement_forms() -> void;
auto check_if_while_for_forms() -> void;
auto check_reserved_words_and_constructs() -> void;
auto check_assignment_labels_break_continue() -> void;
auto check_defer_and_return_forms() -> void;
auto check_unsafe_block_forms() -> void;
auto check_const_static_and_context_forms() -> void;
auto check_literal_kinds_and_suffixes() -> void;
auto check_literal_fidelity_and_positions() -> void;
auto check_visibility_mod_use_alias_forms() -> void;
auto check_struct_enum_union_forms() -> void;
auto check_trait_impl_forms() -> void;

} // namespace tether::parser_test
