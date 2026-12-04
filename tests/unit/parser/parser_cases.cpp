// CEP:FILE: tests/unit/parser/parser_cases.cpp
// CEP:WHAT: Parser conformance cases: PAR rows, patterns, recovery, depth, effects, literals.
// CEP:WHY: TTH-002 section 15 makes the PAR rows mandatory conformance and every downstream stage consumes the AST shapes asserted here.
// CEP:CLASS: CC
// CEP:STATUS: complete
// CEP:FAILURE: a failed assertion aborts the binary through the standard assert path; no silent substitutions exist.
// CEP:ASSUMES: single-threaded execution; each case owns a fresh Session with its own arena and sink; the parser owns its interner and reserves it from the session arena; one parse per session.
// CEP:COST: microseconds per case except the depth cases, which build bounded nested sources; no heap growth beyond the session storage vector.
// CEP:EVIDENCE: the case table of parser_test.cpp runs them; main() prints one pass line per case.

#include "parser_cases.hpp"

#include <cassert>
#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace tether::parser_test {

// Shared fixture helpers: defined with their full CEP blocks in parser_test.cpp; these
// declarations expose them to the cases below inside this translation unit.

auto open_session(Session& session) -> void;
auto parse_source(Session& session, std::string_view source) -> ast::Module*;
auto seen_diagnostic(const Session& session, DiagId id) -> bool;
auto rejects(std::string_view source, DiagId id) -> void;
auto rejects_exactly(std::string_view source, DiagId id) -> void;
auto fn_at(const ast::Module* module, std::uint32_t index) -> const ast::FnDecl*;
auto stmt_at(const ast::FnDecl* fn, std::uint32_t index) -> const ast::Node*;
auto init_of(const ast::Node* statement) -> const ast::Expr*;
auto inner_expr(const ast::Node* statement) -> const ast::Expr*;

// --- PAR conformance rows (design.md section 16). ---
// CEP:WHAT: proves PAR-001: a let binding and a parameter without a type annotation are rejected by name (no inference, TTH-003 section 4).
// CEP:WHY: TTH-002 section 15 makes PAR-001 mandatory for every downstream stage.
// CEP:STATUS: complete
// CEP:FAILURE: an unannotated let or parameter would parse cleanly and abort via assert.
// CEP:ASSUMES: one parse per session; the parser owns its interner.
// CEP:COST: two small-fixture parses.
// CEP:EVIDENCE: the assertions below; listed in kCheckCases and run by main().
auto check_par001_missing_type_annotation() -> void {
    Session session{};
    open_session(session);
    const ast::Module* module = parse_source(session, "fn f() -> u32 effects { panic } { let x = 1_u32; }");
    assert(module != nullptr);
    assert(seen_diagnostic(session, DiagId::parse_missing_type_annotation));
    const ast::VarDecl* let = static_cast<const ast::VarDecl*>(stmt_at(fn_at(module, 0U), 0U));
    assert(let->declared_type->kind == NodeKind::type_error);
    rejects("fn g(x) -> u32 effects { panic } { }", DiagId::parse_missing_type_annotation);
}

// CEP:WHAT: proves PAR-002: a function without `-> T` is rejected with parse_missing_return_type at the exact token (implicit unit returns are prohibited, TTH-002 section 8).
// CEP:WHY: TTH-002 section 8 prohibits implicit unit returns, so the arrow is mandatory.
// CEP:STATUS: complete
// CEP:FAILURE: a missing arrow parsing cleanly, or a shifted position, aborts via assert.
// CEP:ASSUMES: one parse per session; the parser owns its interner.
// CEP:COST: one small-fixture parse.
// CEP:EVIDENCE: the assertions below; listed in kCheckCases and run by main().
auto check_par002_missing_return_type() -> void {
    Session session{};
    open_session(session);
    const ast::Module* module = parse_source(session, "fn f() effects { panic } { }");
    assert(module != nullptr);
    assert(session.sink.error_count() == 1U);
    assert(session.sink.diagnostics()[0U].id == DiagId::parse_missing_return_type);
    assert(session.sink.diagnostics()[0U].range.begin.line == kFirstLine);
    assert(session.sink.diagnostics()[0U].range.begin.column == kPar002Column);
    assert(module->has_errors);
}

// CEP:WHAT: proves PAR-003: a function without an effects clause is rejected with parse_missing_effects at the exact token (mandatory per TTH-002 section 13.4).
// CEP:WHY: TTH-002 section 13.4 mandates effects clauses; the parser enforces them by name.
// CEP:STATUS: complete
// CEP:FAILURE: a missing effects clause parsing cleanly aborts via assert.
// CEP:ASSUMES: one parse per session; the parser owns its interner.
// CEP:COST: one small-fixture parse.
// CEP:EVIDENCE: the assertions below; listed in kCheckCases and run by main().
auto check_par003_missing_effects() -> void {
    Session session{};
    open_session(session);
    const ast::Module* module = parse_source(session, "fn f() -> u32 { }");
    assert(module != nullptr);
    assert(session.sink.error_count() == 1U);
    assert(session.sink.diagnostics()[0U].id == DiagId::parse_missing_effects);
    assert(session.sink.diagnostics()[0U].range.begin.line == kFirstLine);
    assert(session.sink.diagnostics()[0U].range.begin.column == kPar003Column);
    assert(module->has_errors);
}

// CEP:WHAT: proves PAR-004: a function whose body lacks a return statement is accepted by the parser (missing returns are a semantic rule, TTH-016).
// CEP:WHY: missing returns are a semantic rule (TTH-016), not a parse error.
// CEP:STATUS: complete
// CEP:FAILURE: a rejection here would abort through the assert contract.
// CEP:ASSUMES: one parse per session; the parser owns its interner.
// CEP:COST: one small-fixture parse.
// CEP:EVIDENCE: the assertions below; listed in kCheckCases and run by main().
auto check_par004_missing_return_accepted() -> void {
    Session session{};
    open_session(session);
    const ast::Module* module = parse_source(session, "fn f() -> u32 effects { panic } { let x: u32 = 1_u32; }");
    assert(module != nullptr && session.sink.error_count() == 0U);
    assert(!module->has_errors);
    assert(fn_at(module, 0U)->body->statement_count == 1U);
}

// CEP:ID: TEST-100
// CEP:WHAT: proves PAR-005: multiplication binds tighter than addition and comparisons bind tighter than logical operators.
// CEP:WHY: downstream stages consume binary nodes, so precedence shape must be exact.
// CEP:STATUS: complete
// CEP:FAILURE: a mis-nested mul/add or comparison group aborts via assert.
// CEP:ASSUMES: one parse per session; binary nodes expose their operator byte.
// CEP:COST: two small-fixture parses.
// CEP:EVIDENCE: the assertions below; listed in kCheckCases and run by main().
auto check_par005_precedence_shapes() -> void {
    Session session{};
    open_session(session);
    const ast::Module* module = parse_source(session, "fn f() -> u32 effects { panic } { let x: u32 = 1_u32 + 2_u32 * 3_u32; }");
    assert(module != nullptr && session.sink.error_count() == 0U);
    const ast::Expr* add = init_of(stmt_at(fn_at(module, 0U), 0U));
    assert(add->kind == NodeKind::expr_binary && add->binary_op == static_cast<std::uint8_t>(BinaryOp::add));
    assert(add->lhs->kind == NodeKind::expr_literal && add->lhs->integer_value == 1U);
    assert(add->rhs->kind == NodeKind::expr_binary && add->rhs->binary_op == static_cast<std::uint8_t>(BinaryOp::mul));
    assert(add->rhs->lhs->integer_value == kSampleTwo && add->rhs->rhs->integer_value == kSampleThree);
    Session logical{};
    open_session(logical);
    const ast::Module* other = parse_source(logical, "fn g() -> bool effects { } { let y: bool = 1_u32 < 2_u32 && 3_u32 == 3_u32; }");
    const ast::Expr* and_node = init_of(stmt_at(fn_at(other, 0U), 0U));
    assert(and_node->kind == NodeKind::expr_binary && and_node->binary_op == static_cast<std::uint8_t>(BinaryOp::and_and));
    assert(and_node->lhs->binary_op == static_cast<std::uint8_t>(BinaryOp::lt));
    assert(and_node->rhs->binary_op == static_cast<std::uint8_t>(BinaryOp::eq));
}

// CEP:ID: TEST-101
// CEP:WHAT: proves PAR-005: assignment is right-associative, prefix operators nest right, and comparison chaining is a named rejection.
// CEP:WHY: assignment right-associativity and the comparison-chain rejection are pinned.
// CEP:STATUS: complete
// CEP:FAILURE: a left-nested assign or an accepted chain aborts via assert.
// CEP:ASSUMES: one parse per session; binary nodes expose their operator byte.
// CEP:COST: three small-fixture parses.
// CEP:EVIDENCE: the assertions below; listed in kCheckCases and run by main().
auto check_par005_associativity_shapes() -> void {
    Session session{};
    open_session(session);
    const ast::Module* module = parse_source(session,
        "fn f() -> u32 effects { panic } { let a: u32 = 0_u32; let b: u32 = 0_u32; a = b = 3_u32; }");
    assert(module != nullptr && session.sink.error_count() == 0U);
    const ast::Expr* outer = inner_expr(stmt_at(fn_at(module, 0U), kIndexThird));
    assert(outer->kind == NodeKind::expr_assign && outer->lhs->kind == NodeKind::expr_path);
    assert(outer->rhs->kind == NodeKind::expr_assign && outer->rhs->rhs->integer_value == kSampleThree);
    Session unary{};
    open_session(unary);
    const ast::Module* unary_module = parse_source(unary, "fn h() -> bool effects { } { let d: bool = !!true; }");
    assert(unary_module != nullptr && unary.sink.error_count() == 0U);
    const ast::Expr* not_node = init_of(stmt_at(fn_at(unary_module, 0U), 0U));
    assert(not_node->kind == NodeKind::expr_unary && not_node->unary_op == static_cast<std::uint8_t>(UnaryOp::not_));
    assert(not_node->lhs->kind == NodeKind::expr_unary && not_node->lhs->lhs->kind == NodeKind::expr_literal);
    rejects_exactly("fn i() -> bool effects { } { return 1_u32 < 2_u32 < 3_u32; }", DiagId::parse_invalid_operator_grouping);
}

// CEP:WHAT: proves PAR-006: an expression statement without a semicolon is rejected with parse_missing_semicolon alone.
// CEP:WHY: TTH-002 section 15 makes PAR-006 mandatory; statement termination feeds later stages.
// CEP:STATUS: complete
// CEP:FAILURE: a missing semicolon parsing cleanly or a spurious extra error aborts via assert.
// CEP:ASSUMES: one parse per session; the parser owns its interner.
// CEP:COST: one small-fixture parse.
// CEP:EVIDENCE: the assertions below; listed in kCheckCases and run by main().
auto check_par006_missing_semicolon() -> void {
    rejects_exactly("fn f() -> u32 effects { panic } { let x: u32 = 1_u32 }", DiagId::parse_missing_semicolon);
}

// CEP:WHAT: proves PAR-007: control-flow bodies without braces and unterminated declaration braces are rejected.
// CEP:WHY: recovery must name the unclosed brace and still keep parsing.
// CEP:STATUS: complete
// CEP:FAILURE: an unreported or misnamed brace error aborts via assert.
// CEP:ASSUMES: one parse per session; the parser owns its interner.
// CEP:COST: two small-fixture parses.
// CEP:EVIDENCE: the assertions below; listed in kCheckCases and run by main().
auto check_par007_missing_block_brace() -> void {
    rejects("fn f(x: bool) -> u32 effects { panic } { if (x) return 1_u32; return 0_u32; }",
            DiagId::parse_missing_block_brace);
    rejects("struct S { a: u32", DiagId::parse_missing_block_brace);
}

// CEP:WHAT: proves PAR-008: an unterminated match and an arm without a block body are rejected by name.
// CEP:WHY: match arms require block bodies; both truncations are named rejections.
// CEP:STATUS: complete
// CEP:FAILURE: an unterminated match parsing cleanly aborts via assert.
// CEP:ASSUMES: one parse per session; the parser owns its interner.
// CEP:COST: two small-fixture parses.
// CEP:EVIDENCE: the assertions below; listed in kCheckCases and run by main().
auto check_par008_incomplete_match() -> void {
    rejects("fn f() -> u32 effects { panic } { match 1_u32 { 1_u32", DiagId::parse_incomplete_match);
    rejects("fn g() -> u32 effects { panic } { match 1_u32 { 1_u32 => return 1_u32; } }",
            DiagId::parse_missing_block_brace);
}

// CEP:WHAT: proves PAR-009: a malformed generic parameter list is rejected with parse_invalid_generic_argument alone.
// CEP:WHY: TTH-002 section 15 makes PAR-009 mandatory; generic shapes feed name binding.
// CEP:STATUS: complete
// CEP:FAILURE: a malformed list parsing cleanly or a spurious extra error aborts via assert.
// CEP:ASSUMES: one parse per session; the parser owns its interner.
// CEP:COST: one small-fixture parse.
// CEP:EVIDENCE: the assertions below; listed in kCheckCases and run by main().
auto check_par009_invalid_generic_argument() -> void {
    rejects_exactly("fn g<,>(v: u8) -> () effects { } { }", DiagId::parse_invalid_generic_argument);
}

// CEP:WHAT: proves PAR-010: an unclosed attribute, the @ dialect, and an unknown attribute name are all rejected.
// CEP:WHY: only the #[name] dialect is valid; the @ form and unknown names must fail.
// CEP:STATUS: complete
// CEP:FAILURE: an accepted malformed attribute aborts via assert.
// CEP:ASSUMES: one parse per session; the parser owns its interner.
// CEP:COST: three small-fixture parses.
// CEP:EVIDENCE: the assertions below; listed in kCheckCases and run by main().
auto check_par010_invalid_attribute_forms() -> void {
    rejects_exactly("#[unclosed fn f() -> () effects { } { }", DiagId::parse_invalid_attribute);
    rejects("@old_style fn f() -> () effects { } { }", DiagId::parse_invalid_attribute);
    rejects_exactly("#[nope] fn f() -> () effects { } { }", DiagId::parse_invalid_attribute);
}

// CEP:ID: TEST-102
// CEP:WHAT: proves every accepted pattern form parses with its node kind: literal, negative literal, boolean, wildcard, guarded binding, mut binding, tuple, struct, path with payload, inclusive range, or, at-binding, and reference.
// CEP:WHY: downstream stages dispatch on pattern kinds; all thirteen forms must encode.
// CEP:STATUS: complete
// CEP:FAILURE: a wrong kind, flag, or payload field aborts via assert.
// CEP:ASSUMES: arms are indexed in source order; one parse per session.
// CEP:COST: O(source) parse of a thirteen-arm fixture.
// CEP:EVIDENCE: the assertions below; listed in kCheckCases and run by main().
auto check_pattern_forms_all() -> void {
    Session session{};
    open_session(session);
    const ast::Module* module = parse_source(session,
        "fn f(v: u32) -> u32 effects { panic } {"
        " match v {"
        " 1_u32 => { return 1_u32; } -7_i32 => { return 2_u32; } true => { return 3_u32; }"
        " _ => { return 4_u32; } w if v < 5_u32 => { return 5_u32; } mut m => { return 6_u32; }"
        " (a, b) => { return 7_u32; } P { q, r: s } => { return 8_u32; } Some(x) => { return 9_u32; }"
        " 2_u32..=9_u32 => { return 10_u32; } 11_u32 | 12_u32 => { return 13_u32; }"
        " n @ 4_u32 => { return n; } &y => { return 14_u32; }"
        " }"
        " return 0_u32;"
        " }");
    assert(module != nullptr && session.sink.error_count() == 0U);
    const ast::FnDecl* owner = fn_at(module, 0U);
    assert(owner != nullptr && owner->body->statement_count == kTwoChildren);
    const ast::Expr* match = static_cast<const ast::Expr*>(owner->body->statements[0U]);
    assert(match->kind == NodeKind::expr_match && match->arm_count == kPatternArmCount);
    const NodeKind expected[kPatternArmCount] = {
        NodeKind::pattern_literal, NodeKind::pattern_literal, NodeKind::pattern_literal,
        NodeKind::pattern_wildcard, NodeKind::pattern_binding, NodeKind::pattern_binding,
        NodeKind::pattern_tuple, NodeKind::pattern_struct, NodeKind::pattern_path,
        NodeKind::pattern_range, NodeKind::pattern_or, NodeKind::pattern_at,
        NodeKind::pattern_reference,
    };
    for (std::uint32_t index = 0U; index < kPatternArmCount; ++index) {
        assert(match->arms[index]->pattern->kind == expected[index]);
    }
    const ast::Pattern* negative = match->arms[1U]->pattern;
    assert(negative->is_negative && negative->integer_value == kSampleSeven);
    assert(match->arms[kIndexFifth]->guard != nullptr && match->arms[kIndexFifth]->guard->kind == NodeKind::expr_binary);
    const ast::Pattern* structure = match->arms[kIndexEighth]->pattern;
    assert(structure->field_count == kTwoChildren && structure->field_names != nullptr);
    assert(match->arms[kIndexNinth]->pattern->field_count == 1U);
    const ast::Pattern* range = match->arms[kIndexTenth]->pattern;
    assert(range->is_mut && range->left->integer_value == kSampleTwo);
    const ast::Pattern* at_pattern = match->arms[kIndexTwelfth]->pattern;
    assert(at_pattern->name_id != 0U && at_pattern->left->kind == NodeKind::pattern_literal);
    const ast::Pattern* reference = match->arms[kPatternArmCount - 1U]->pattern;
    assert(reference->kind == NodeKind::pattern_reference && !reference->is_mut);
    assert(match->arms[0U]->body->kind == NodeKind::expr_block && match->arms[0U]->body->body != nullptr);
}

// CEP:WHAT: proves the ref-spelled reference pattern and the open-ended range are rejected with parse_invalid_pattern.
// CEP:WHY: the ref spelling and open-ended range stay outside the grammar by name.
// CEP:STATUS: complete
// CEP:FAILURE: an accepted ref pattern or open range aborts via assert.
// CEP:ASSUMES: one parse per session; the parser owns its interner.
// CEP:COST: two small-fixture parses.
// CEP:EVIDENCE: the assertions below; listed in kCheckCases and run by main().
auto check_pattern_ref_and_open_range_rejected() -> void {
    rejects("fn f(v: u32) -> u32 effects { panic } { match v { ref w => { return 1_u32; } _ => { return 0_u32; } } }",
            DiagId::parse_invalid_pattern);
    rejects("fn g(v: u32) -> u32 effects { panic } { match v { 1_u32.. => { return 1_u32; } _ => { return 0_u32; } } }",
            DiagId::parse_invalid_pattern);
}

// CEP:ID: TEST-103
// CEP:WHAT: proves a file with four distinct malformations yields at least three diagnostics at strictly increasing positions and every item is still recovered.
// CEP:WHY: recovery quality means distinct, ordered diagnostics and surviving items.
// CEP:STATUS: complete
// CEP:FAILURE: a collapsed diagnostic or dropped item aborts via assert.
// CEP:ASSUMES: the sink records every diagnostic with its source range.
// CEP:COST: one four-function fixture parse plus an O(errors) scan.
// CEP:EVIDENCE: the assertions below; listed in kCheckCases and run by main().
auto check_recovery_collects_distinct_errors() -> void {
    Session session{};
    open_session(session);
    const ast::Module* module = parse_source(session,
        "fn a() -> u32 effects { panic } { let x = 1_u32; }"
        "fn b() -> u32 { }"
        "fn c(x) -> u32 effects { panic } { }"
        "fn d() -> u32 effects { panic } { let y: u32 = 2_u32 }");
    assert(module != nullptr && module->has_errors);
    assert(module->item_count == kRecoveryItemTotal);
    assert(session.sink.error_count() >= kRecoveryErrorFloor);
    const std::vector<core::Diagnostic>& records = session.sink.diagnostics();
    for (std::size_t index = 0U; index + 1U < records.size(); ++index) {
        assert(records[index].range.begin.offset < records[index + 1U].range.begin.offset);
    }
    assert(seen_diagnostic(session, DiagId::parse_missing_type_annotation));
    assert(seen_diagnostic(session, DiagId::parse_missing_effects));
    assert(seen_diagnostic(session, DiagId::parse_missing_semicolon));
}

// CEP:ID: TEST-104
// CEP:WHAT: proves nesting well under the depth bound parses cleanly and nesting past the bound reports parse_depth_exceeded while the parse still finishes with a module.
// CEP:WHY: depth bounds must fail soft: a named diagnostic and a finished module.
// CEP:STATUS: complete
// CEP:FAILURE: a crash or missing parse_depth_exceeded aborts via assert.
// CEP:ASSUMES: limits.hpp budgets bound the deep fixtures and admit the safe one.
// CEP:COST: three bounded nested fixtures of 400-600 levels.
// CEP:EVIDENCE: the assertions below; listed in kCheckCases and run by main().
auto check_depth_exceeded_reports_and_finishes() -> void {
    Session safe{};
    open_session(safe);
    const std::string shallow = "fn f() -> () effects { } { " + std::string(kDepthSafeBlocks, '{')
        + std::string(kDepthSafeBlocks, '}') + " }";
    const ast::Module* safe_module = parse_source(safe, shallow);
    assert(safe_module != nullptr && safe.sink.error_count() == 0U);
    Session blocks{};
    open_session(blocks);
    const std::string deep = "fn f() -> () effects { } { " + std::string(kDepthDeepBlocks, '{')
        + std::string(kDepthDeepBlocks, '}') + " }";
    const ast::Module* deep_module = parse_source(blocks, deep);
    assert(deep_module != nullptr);
    assert(seen_diagnostic(blocks, DiagId::parse_depth_exceeded));
    Session parens{};
    open_session(parens);
    const std::string nested = "fn g() -> u32 effects { } { let x: u32 = "
        + std::string(kDepthDeepParens, '(') + "1_u32" + std::string(kDepthDeepParens, ')') + "; }";
    const ast::Module* paren_module = parse_source(parens, nested);
    assert(paren_module != nullptr);
    assert(seen_diagnostic(parens, DiagId::parse_depth_exceeded));
}

// CEP:ID: TEST-105
// CEP:WHAT: proves the trailing effects clause encodes named effects into the mask, reports unknown names, and accepts the empty set.
// CEP:WHY: the effects mask feeds downstream authority checks; encodings must be exact.
// CEP:STATUS: complete
// CEP:FAILURE: a wrong mask or an accepted unknown effect aborts via assert.
// CEP:ASSUMES: effect names map to the TTH-007-OQ-001 bit positions.
// CEP:COST: three small-fixture parses.
// CEP:EVIDENCE: the assertions below; listed in kCheckCases and run by main().
auto check_effects_clause_masks() -> void {
    Session session{};
    open_session(session);
    const ast::Module* module = parse_source(session, "fn f() -> u32 effects { panic, io, alloc } { return 1_u32; }");
    assert(module != nullptr && session.sink.error_count() == 0U);
    assert(fn_at(module, 0U)->effects_mask == kEffectPanicIoAllocMask);
    Session unknown{};
    open_session(unknown);
    const ast::Module* unknown_module = parse_source(unknown, "fn g() -> u32 effects { weird } { return 1_u32; }");
    assert(unknown_module != nullptr && unknown.sink.error_count() == 1U);
    assert(seen_diagnostic(unknown, DiagId::parse_expected_token));
    assert(fn_at(unknown_module, 0U)->effects_mask == 0U);
    Session empty{};
    open_session(empty);
    const ast::Module* empty_module = parse_source(empty, "fn h() -> () effects { } { }");
    assert(empty_module != nullptr && empty.sink.error_count() == 0U);
    assert(fn_at(empty_module, 0U)->effects_mask == 0U);
}

// CEP:ID: TEST-106
// CEP:WHAT: proves the #[effects(...)] attribute satisfies the mandatory-effects rule and #[repr(C)]/#[non_exhaustive] attach with canonical ids and preserved argument text.
// CEP:WHY: attributes carry canonical builtin ids whose text must survive parsing.
// CEP:STATUS: complete
// CEP:FAILURE: a wrong mask, id, or lost argument text aborts via assert.
// CEP:ASSUMES: builtin attribute ids are registered before parsing.
// CEP:COST: two small-fixture parses.
// CEP:EVIDENCE: the assertions below; listed in kCheckCases and run by main().
auto check_attribute_forms_accepted() -> void {
    Session session{};
    open_session(session);
    const ast::Module* module = parse_source(session, "#[effects(io, alloc)] fn f() -> u32 { return 1_u32; }");
    assert(module != nullptr && session.sink.error_count() == 0U);
    assert(fn_at(module, 0U)->effects_mask == kEffectIoAllocMask);
    Session repr{};
    open_session(repr);
    const ast::Module* repr_module = parse_source(repr, "#[repr(C)] #[non_exhaustive] struct D { a: u8 }");
    assert(repr_module != nullptr && repr.sink.error_count() == 0U);
    const ast::StructDecl* decl = static_cast<const ast::StructDecl*>(repr_module->items[0U]);
    assert(decl->kind == NodeKind::struct_decl && decl->attributes.count == kTwoChildren);
    assert(decl->attributes.items[0U]->name_id == builtin::kAttrRepr);
    assert(decl->attributes.items[0U]->has_args);
    assert(repr.parser->interner().view(decl->attributes.items[0U]->args_text_id) == "C");
    assert(decl->attributes.items[1U]->name_id == builtin::kAttrNonExhaustive);
}

// --- Statements and control flow. ---

// CEP:ID: TEST-107
// CEP:WHAT: proves the let forms: mutable bindings, annotated underscore, tuple and struct patterns, and omitted initializers.
// CEP:WHY: let is the binding surface every statement-level consumer starts from.
// CEP:STATUS: complete
// CEP:FAILURE: a wrong pattern kind, flag, or initializer aborts via assert.
// CEP:ASSUMES: statements are indexed in source order; one parse per session.
// CEP:COST: one small-fixture parse of five statements.
// CEP:EVIDENCE: the assertions below; listed in kCheckCases and run by main().
auto check_let_statement_forms() -> void {
    Session session{};
    open_session(session);
    const ast::Module* module = parse_source(session,
        "fn f(p: P) -> () effects { } {"
        " let mut a: u32 = 1_u32; let _ : u32 = 2_u32; let (b, c): (u32, u32) = (1_u32, 2_u32);"
        " let P { x, y: q }: P = p; let d: u32;"
        " }");
    assert(module != nullptr && session.sink.error_count() == 0U);
    const ast::FnDecl* fn = fn_at(module, 0U);
    assert(fn->body->statement_count == kFiveStatements);
    const ast::VarDecl* first = static_cast<const ast::VarDecl*>(fn->body->statements[0U]);
    assert(first->is_mut && first->initializer->integer_value == 1U);
    assert(static_cast<const ast::VarDecl*>(fn->body->statements[1U])->is_let_underscore);
    const ast::VarDecl* tuple = static_cast<const ast::VarDecl*>(fn->body->statements[kIndexThird]);
    assert(tuple->pattern->kind == NodeKind::pattern_tuple);
    assert(tuple->initializer->kind == NodeKind::expr_tuple && tuple->initializer->arg_count == kTwoChildren);
    const ast::VarDecl* structure = static_cast<const ast::VarDecl*>(fn->body->statements[kIndexFourth]);
    assert(structure->pattern->kind == NodeKind::pattern_struct);
    assert(structure->initializer->kind == NodeKind::expr_path);
    assert(static_cast<const ast::VarDecl*>(fn->body->statements[kFourChildren])->initializer == nullptr);
}

// CEP:ID: TEST-108
// CEP:WHAT: proves if/while/for forms: parenthesized conditions, else-if chains, unparenthesized rejection, and exclusive range iteration.
// CEP:WHY: control-flow shapes feed later stages; parens and ranges are pinned.
// CEP:STATUS: complete
// CEP:FAILURE: a wrong node kind, range flag, or accepted bare condition aborts.
// CEP:ASSUMES: statements are indexed in source order; one parse per session.
// CEP:COST: two small-fixture parses.
// CEP:EVIDENCE: the assertions below; listed in kCheckCases and run by main().
auto check_if_while_for_forms() -> void {
    Session session{};
    open_session(session);
    const ast::Module* module = parse_source(session,
        "fn f(x: bool) -> u32 effects { panic } {"
        " if (x) { return 1_u32; } else if (!x) { return 2_u32; } else { return 3_u32; }"
        " while (x) { continue; } for i in 0_u32..9_u32 { drop(i); } return 4_u32;"
        " }");
    assert(module != nullptr && session.sink.error_count() == 0U);
    const ast::FnDecl* fn = fn_at(module, 0U);
    const ast::Expr* chain = static_cast<const ast::Expr*>(fn->body->statements[0U]);
    assert(chain->kind == NodeKind::expr_if && chain->rhs->kind == NodeKind::expr_if);
    assert(static_cast<const ast::Expr*>(fn->body->statements[1U])->kind == NodeKind::expr_while);
    const ast::Expr* loop = static_cast<const ast::Expr*>(fn->body->statements[kIndexThird]);
    assert(loop->kind == NodeKind::expr_for && loop->bind_pattern->kind == NodeKind::pattern_binding);
    assert(loop->lhs->kind == NodeKind::expr_range && loop->lhs->flags == 0U);
    rejects("fn g(x: bool) -> u32 effects { panic } { if x { return 1_u32; } }", DiagId::parse_expected_token);
}

// CEP:ID: TEST-109
// CEP:WHAT: proves reserved constructs are rejected by name: var statements, compound assignment, the ?? operator, wildcard imports, and the macro/typeof reserved words.
// CEP:WHY: removed constructs must stay rejected so the language subset cannot grow back.
// CEP:STATUS: complete
// CEP:FAILURE: an accepted var, ??, or wildcard import aborts via assert.
// CEP:ASSUMES: the lexer flags reserved words before the parser rejects them.
// CEP:COST: seven small-fixture parses.
// CEP:EVIDENCE: the assertions below; listed in kCheckCases and run by main().
auto check_reserved_words_and_constructs() -> void {
    Session var_session{};
    open_session(var_session);
    static_cast<void>(parse_source(var_session, "fn f() -> () effects { } { var x: u32 = 1_u32; }"));
    assert(seen_diagnostic(var_session, DiagId::lex_reserved_construct));
    assert(seen_diagnostic(var_session, DiagId::parse_reserved_construct));
    rejects("fn g(x: u32) -> () effects { } { x += 1_u32; }", DiagId::parse_reserved_construct);
    rejects("fn h(x: u32) -> u32 effects { } { return x ?? 1_u32; }", DiagId::parse_reserved_construct);
    rejects("use a::*;", DiagId::parse_reserved_construct);
    rejects("fn i(x: u32) -> () effects { } { typeof(x); }", DiagId::lex_reserved_construct);
    rejects("fn j() -> () effects { } { macro m() { } }", DiagId::lex_reserved_construct);
}

// CEP:ID: TEST-110
// CEP:WHAT: proves plain assignment statements, labeled loops, labeled break with a value, and labeled continue parse with their label flags.
// CEP:WHY: labels and valued breaks ride node flags that later stages read.
// CEP:STATUS: complete
// CEP:FAILURE: a lost label flag or wrong break value aborts via assert.
// CEP:ASSUMES: loop bodies wrap their statements in block nodes.
// CEP:COST: one small-fixture parse of five statements.
// CEP:EVIDENCE: the assertions below; listed in kCheckCases and run by main().
auto check_assignment_labels_break_continue() -> void {
    Session session{};
    open_session(session);
    const ast::Module* module = parse_source(session,
        "fn f(v: u32) -> u32 effects { panic } {"
        " let x: u32 = 0_u32; x = v;"
        " 'outer: loop { break 'outer 6_u32; } 'inner: loop { continue 'inner; } return 0_u32;"
        " }");
    assert(module != nullptr && session.sink.error_count() == 0U);
    const ast::FnDecl* fn = fn_at(module, 0U);
    assert(fn->body->statement_count == kFiveStatements);
    const ast::Expr* assign = inner_expr(fn->body->statements[1U]);
    assert(assign->kind == NodeKind::expr_assign && assign->lhs->kind == NodeKind::expr_path);
    const ast::Expr* outer = static_cast<const ast::Expr*>(fn->body->statements[kIndexThird]);
    assert(outer->kind == NodeKind::expr_loop && outer->has_label);
    const ast::Expr* brk = inner_expr(static_cast<const ast::Block*>(outer->body)->statements[0U]);
    assert(brk->kind == NodeKind::expr_break && brk->has_label && brk->rhs->integer_value == kSampleSix);
    const ast::Expr* inner = static_cast<const ast::Expr*>(fn->body->statements[kIndexFourth]);
    const ast::Expr* cont = inner_expr(static_cast<const ast::Block*>(inner->body)->statements[0U]);
    assert(cont->kind == NodeKind::expr_continue && cont->has_label);
}

// CEP:ID: TEST-111
// CEP:WHAT: proves defer statements with and without capture lists, bare returns, and valued returns.
// CEP:WHY: defer capture modes and return arity are scope-exit design contracts.
// CEP:STATUS: complete
// CEP:FAILURE: a wrong capture mode or missing return value aborts via assert.
// CEP:ASSUMES: statements are indexed in source order; one parse per session.
// CEP:COST: one small-fixture parse.
// CEP:EVIDENCE: the assertions below; listed in kCheckCases and run by main().
auto check_defer_and_return_forms() -> void {
    Session session{};
    open_session(session);
    const ast::Module* module = parse_source(session,
        "fn f(a: u32) -> u32 effects { panic } {"
        " defer drop(a); defer [move a, ref b, mut c] drop(a);"
        " return 6_u32; return;"
        " }");
    assert(module != nullptr && session.sink.error_count() == 0U);
    const ast::FnDecl* fn = fn_at(module, 0U);
    const ast::DeferStmt* plain = static_cast<const ast::DeferStmt*>(fn->body->statements[0U]);
    assert(plain->kind == NodeKind::defer_stmt && plain->capture_count == 0U);
    assert(plain->action->kind == NodeKind::expr_drop);
    const ast::DeferStmt* captured = static_cast<const ast::DeferStmt*>(fn->body->statements[1U]);
    assert(captured->capture_count == kThreeChildren);
    assert(captured->capture_modes[0U] == CaptureMode::move_);
    assert(captured->capture_modes[1U] == CaptureMode::ref_);
    assert(captured->capture_modes[kIndexThird] == CaptureMode::ref_mut);
    const ast::Expr* valued = inner_expr(fn->body->statements[kIndexThird]);
    assert(valued->kind == NodeKind::expr_return && valued->rhs != nullptr);
    const ast::Expr* bare = inner_expr(fn->body->statements[kIndexFourth]);
    assert(bare->kind == NodeKind::expr_return && bare->rhs == nullptr);
}

// CEP:WHAT: proves bare unsafe blocks parse with the bare authority encoding while the authority-spelled form is currently rejected.
// CEP:WHY: the bare-authority encoding is the only accepted unsafe spelling.
// CEP:STATUS: complete
// CEP:FAILURE: a wrong authority encoding or accepted unsafe(memory) aborts.
// CEP:ASSUMES: authority spellings encode in Expr::literal_kind.
// CEP:COST: two small-fixture parses.
// CEP:EVIDENCE: the assertions below; listed in kCheckCases and run by main().
auto check_unsafe_block_forms() -> void {
    Session session{};
    open_session(session);
    const ast::Module* module = parse_source(session,
        "fn f() -> () effects { } { unsafe { let x: u32 = 1_u32; } let y: u32 = 2_u32; }");
    assert(module != nullptr && session.sink.error_count() == 0U);
    const ast::Expr* block = static_cast<const ast::Expr*>(fn_at(module, 0U)->body->statements[0U]);
    assert(block->kind == NodeKind::expr_unsafe && block->body != nullptr);
    assert(block->literal_kind == builtin::kUnsafeAuthorityBare);
    rejects("fn g() -> () effects { } { unsafe(memory) { } }", DiagId::parse_expected_token);
}

// CEP:ID: TEST-112
// CEP:WHAT: proves top-level const and static forms, block-level const, and the assert/assume contextual statements with their wrapper flags.
// CEP:WHY: const and static placement plus assert/assume wrappers feed the semantic stage.
// CEP:STATUS: complete
// CEP:FAILURE: a wrong kind, mut flag, or context flag aborts via assert.
// CEP:ASSUMES: module and body items are indexed in source order.
// CEP:COST: one small-fixture parse.
// CEP:EVIDENCE: the assertions below; listed in kCheckCases and run by main().
auto check_const_static_and_context_forms() -> void {
    Session session{};
    open_session(session);
    const ast::Module* module = parse_source(session,
        "const K: u32 = 5_u32; static mut G: u32 = 0_u32;"
        "fn f() -> () effects { } {"
        " const C: u32 = 1_u32; assert true; assume false;"
        " }");
    assert(module != nullptr && session.sink.error_count() == 0U);
    assert(module->item_count == kThreeChildren);
    assert(module->items[0U]->kind == NodeKind::const_decl);
    const ast::VarDecl* global = static_cast<const ast::VarDecl*>(module->items[1U]);
    assert(global->kind == NodeKind::static_decl && global->is_mut);
    const ast::FnDecl* fn = fn_at(module, kIndexThird);
    const ast::VarDecl* local = static_cast<const ast::VarDecl*>(fn->body->statements[0U]);
    assert(local->kind == NodeKind::const_decl && local->initializer->integer_value == 1U);
    const ast::Expr* checked = static_cast<const ast::Expr*>(fn->body->statements[1U]);
    assert(checked->kind == NodeKind::expr_stmt && checked->flags == kContextAssertFlag);
    const ast::Expr* assumed = static_cast<const ast::Expr*>(fn->body->statements[kIndexThird]);
    assert(assumed->kind == NodeKind::expr_stmt && assumed->flags == kContextAssumeFlag);
}

// CEP:ID: TEST-113
// CEP:WHAT: proves every literal base encodes with its suffix in Expr::literal_kind: integer, float, bool, char, string, unit, and null.
// CEP:WHY: literal_kind packs base and suffix; every constant fold starts from it.
// CEP:STATUS: complete
// CEP:FAILURE: a wrong packed kind or float value aborts via assert.
// CEP:ASSUMES: suffix encodings mirror the token enumeration.
// CEP:COST: one small-fixture parse.
// CEP:EVIDENCE: the assertions below; listed in kCheckCases and run by main().
auto check_literal_kinds_and_suffixes() -> void {
    Session session{};
    open_session(session);
    const ast::Module* module = parse_source(session,
        "fn f() -> () effects { } {"
        " let a: u32 = 7_u32; let b: f32 = 2.5_f32; let c: bool = true;"
        " let d: char = 'z'_char; let e: &str = \"hi\"_str;"
        " let g: () = (); let h: Option<u8> = null;"
        " }");
    assert(module != nullptr && session.sink.error_count() == 0U);
    const ast::FnDecl* fn = fn_at(module, 0U);
    const ast::Expr* integer = init_of(fn->body->statements[0U]);
    assert(integer->literal_kind == (builtin::kLiteralBaseInteger | (kSuffixU32 << builtin::kLiteralKindShift)));
    const ast::Expr* floating = init_of(fn->body->statements[1U]);
    assert(floating->literal_kind == (builtin::kLiteralBaseFloat | (kSuffixF32 << builtin::kLiteralKindShift)));
    assert(floating->float_value == kFloatSample);
    assert(init_of(fn->body->statements[kIndexThird])->literal_kind == builtin::kLiteralBaseTrue);
    const ast::Expr* character = init_of(fn->body->statements[kIndexFourth]);
    assert(character->literal_kind == (builtin::kLiteralBaseChar | (kCharSuffixEncoding << builtin::kLiteralKindShift)));
    const ast::Expr* text = init_of(fn->body->statements[kFourChildren]);
    assert(text->literal_kind == (builtin::kLiteralBaseString | (kStringSuffixStr << builtin::kLiteralKindShift)));
    assert(init_of(fn->body->statements[kIndexSixth])->literal_kind == (builtin::kLiteralBaseUnit << builtin::kLiteralKindShift));
    assert(init_of(fn->body->statements[kIndexSeventh])->literal_kind == builtin::kLiteralBaseNull);
}

// CEP:ID: TEST-114
// CEP:WHAT: proves digit separators, the three base prefixes, the closed escape set, nested block comments, the exact source position of the following literal, and the unsuffixed-string rejection.
// CEP:WHY: literal text fidelity and exact source positions must survive into the AST.
// CEP:STATUS: complete
// CEP:FAILURE: a wrong value, offset, or accepted unsuffixed string aborts.
// CEP:ASSUMES: block comments nest; escape decoding matches the lexer rules.
// CEP:COST: three small-fixture parses.
// CEP:EVIDENCE: the assertions below; listed in kCheckCases and run by main().
auto check_literal_fidelity_and_positions() -> void {
    Session session{};
    open_session(session);
    const ast::Module* module = parse_source(session,
        "fn f() -> u32 effects { } {"
        " let a: u32 = 1_000_000_u32; let b: u32 = 0xFF_u32;"
        " let c: u32 = 0b1010_u32; let d: u32 = 0o77_u32;"
        " let s: &str = \"a\\tb\\\\c\\\"d\\ne\\0e\"_str;"
        " }");
    assert(module != nullptr && session.sink.error_count() == 0U);
    const ast::FnDecl* fn = fn_at(module, 0U);
    assert(init_of(fn->body->statements[0U])->integer_value == kDigitGroupSample);
    assert(init_of(fn->body->statements[1U])->integer_value == kHexByteSample);
    assert(init_of(fn->body->statements[kIndexThird])->integer_value == kBinaryNibbleSample);
    assert(init_of(fn->body->statements[kIndexFourth])->integer_value == kOctalByteSample);
    const ast::Expr* text = init_of(fn->body->statements[kFourChildren]);
    assert(text->literal_kind == (builtin::kLiteralBaseString | (kStringSuffixStr << builtin::kLiteralKindShift)));
    Session comment{};
    open_session(comment);
    const ast::Module* clean = parse_source(comment,
        "fn f() -> u32 effects { panic } { /* c1 /* c2 */ c3 */ let x: u32 = 7_000_u32; }");
    assert(clean != nullptr && comment.sink.error_count() == 0U);
    const ast::Expr* literal = init_of(stmt_at(fn_at(clean, 0U), 0U));
    assert(literal->integer_value == kSevenThousandSample);
    assert(literal->range.begin.line == kFirstLine);
    assert(literal->range.begin.column == kFidelityColumn);
    assert(literal->range.begin.offset == kFidelityOffset);
    rejects_exactly("fn g() -> () effects { } { let s: &str = \"x\"; }", DiagId::parse_invalid_literal_suffix);
}

// --- Declarations. ---

// CEP:ID: TEST-115
// CEP:WHAT: proves visibility forms encode in the low byte, mod and use declarations nest items, and type aliases carry their target.
// CEP:WHY: visibility bytes and module nesting are the module-system contract.
// CEP:STATUS: complete
// CEP:FAILURE: a wrong visibility byte or lost nesting aborts via assert.
// CEP:ASSUMES: visibility encodes in the low byte per the parser contract.
// CEP:COST: one small-fixture parse of seven items.
// CEP:EVIDENCE: the assertions below; listed in kCheckCases and run by main().
auto check_visibility_mod_use_alias_forms() -> void {
    Session session{};
    open_session(session);
    const ast::Module* module = parse_source(session,
        "pub fn a() -> () effects { } { } pub(crate) fn b() -> () effects { } { }"
        "pub(super) fn c() -> () effects { } { } pub mod m { pub use crate::x::y; }"
        "type Alias = Vec<u8>; use ::core::mem;");
    assert(module != nullptr && session.sink.error_count() == 0U);
    assert(fn_at(module, 0U)->visibility == kVisibilityPub);
    assert(fn_at(module, 1U)->visibility == kVisibilityPubCrate);
    assert(fn_at(module, kIndexThird)->visibility == kVisibilityPubSuper);
    const ast::ModDecl* mod = static_cast<const ast::ModDecl*>(module->items[kIndexFourth]);
    assert(mod->kind == NodeKind::mod_decl && mod->item_count == 1U);
    assert(mod->items[0U]->kind == NodeKind::use_decl);
    const ast::TypeAliasDecl* alias = static_cast<const ast::TypeAliasDecl*>(module->items[kFourChildren]);
    assert(alias->kind == NodeKind::type_alias && alias->target->arg_count == 1U);
    assert(module->items[kIndexSixth]->kind == NodeKind::use_decl);
}

// CEP:ID: TEST-116
// CEP:WHAT: proves struct, enum, and union declarations carry fields, payloads, discriminants, and generic parameters.
// CEP:WHY: aggregate shapes carry payloads that typecheck and lowering consume.
// CEP:STATUS: complete
// CEP:FAILURE: a wrong count, discriminant, or flag aborts via assert.
// CEP:ASSUMES: items are indexed in source order; one parse per session.
// CEP:COST: one small-fixture parse.
// CEP:EVIDENCE: the assertions below; listed in kCheckCases and run by main().
auto check_struct_enum_union_forms() -> void {
    Session session{};
    open_session(session);
    const ast::Module* module = parse_source(session,
        "struct S<T> { a: u32, b: T } struct U;"
        "enum E { A, B(u32, bool), C = 3_u32 } union W { a: u32, b: u64 }");
    assert(module != nullptr && session.sink.error_count() == 0U);
    const ast::StructDecl* structure = static_cast<const ast::StructDecl*>(module->items[0U]);
    assert(structure->field_count == kTwoChildren && structure->generic_count == 1U);
    const ast::StructDecl* unit = static_cast<const ast::StructDecl*>(module->items[1U]);
    assert(unit->field_count == 0U && !unit->is_tuple_struct);
    const ast::EnumDecl* enumeration = static_cast<const ast::EnumDecl*>(module->items[kIndexThird]);
    assert(enumeration->variant_count == kThreeChildren);
    assert(enumeration->variants[1U]->payload_count == kTwoChildren);
    assert(enumeration->variants[kIndexThird]->discriminant_explicit);
    assert(enumeration->variants[kIndexThird]->discriminant == kSampleThree);
    const ast::UnionDecl* union_decl = static_cast<const ast::UnionDecl*>(module->items[kIndexFourth]);
    assert(union_decl->field_count == kTwoChildren);
}

// CEP:ID: TEST-117
// CEP:WHAT: proves trait declarations with supertraits and prototype methods plus inherent and trait impls with generics and where clauses.
// CEP:WHY: trait prototypes and impl bodies drive dispatch tables downstream.
// CEP:STATUS: complete
// CEP:FAILURE: a wrong method count, self flag, or where clause aborts.
// CEP:ASSUMES: prototype methods carry null bodies by contract.
// CEP:COST: one small-fixture parse.
// CEP:EVIDENCE: the assertions below; listed in kCheckCases and run by main().
auto check_trait_impl_forms() -> void {
    Session session{};
    open_session(session);
    const ast::Module* module = parse_source(session,
        "trait T: Send { fn a(&self) -> u32 effects { panic } { return 1_u32; } fn b() -> u32 effects { }; }"
        "impl T for S { fn a(&self) -> u32 effects { panic } { return 1_u32; } }"
        "impl<T> Vec<T> where T: Clone { fn z() -> () effects { } { } }");
    assert(module != nullptr && session.sink.error_count() == 0U);
    const ast::TraitDecl* trait = static_cast<const ast::TraitDecl*>(module->items[0U]);
    assert(trait->supertrait_count == 1U && trait->method_count == kTwoChildren);
    assert(trait->methods[1U]->body == nullptr);
    assert(trait->methods[0U]->params[0U]->is_self);
    const ast::ImplDecl* trait_impl = static_cast<const ast::ImplDecl*>(module->items[1U]);
    assert(trait_impl->has_trait && trait_impl->method_count == 1U);
    const ast::ImplDecl* inherent = static_cast<const ast::ImplDecl*>(module->items[kIndexThird]);
    assert(inherent->generic_count == 1U && inherent->where_count == 1U);
}

} // namespace tether::parser_test
