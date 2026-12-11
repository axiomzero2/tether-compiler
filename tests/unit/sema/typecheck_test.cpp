// CEP:FILE: tests/unit/sema/typecheck_test.cpp
// CEP:WHAT: Assert-based unit tests for the core typing and name-resolution rules of the cold sema type checker: explicit annotations, nominal versus structural unification, generic arguments and bounds, literals, struct literals, patterns, match exhaustiveness, control flow, module items, and method resolution.
// CEP:WHY: Every acceptance and rejection rule of TTH-003/TTH-007/TTH-015/TTH-016 that core typing owns must be pinned by a named case; the suite is the evidence contract for the stage. The reserved-vocabulary and unsafe-authority cases live in typecheck_reserved_test.cpp, and both programs build their modules through the shared harness of typecheck_harness.hpp.
// CEP:CLASS: CC
// CEP:STATUS: complete
// CEP:FAILURE: a failed assertion aborts the binary through the standard assert path (-UNDEBUG); no silent substitutions exist.
// CEP:ASSUMES: cases build in-memory AST modules directly through the shared harness (the parser front end is a separate stage with its own suite) and run the real TypeChecker::check pipeline per module; user name ids start at kFirstUserNameId per names.hpp.
// CEP:COST: microseconds per case; each case owns a fresh fixture arena and sink.
// CEP:EVIDENCE: main() prints one pass line per case and exits zero only when every assertion holds.

#include <cstdint>
#include <cstdio>
#include <vector>

#include "../test_case.hpp"

#include "typecheck_harness.hpp"

namespace {

namespace ast = tether::ast;
namespace core = tether::core;
namespace sema = tether::sema;
namespace builtin = tether::sema::builtin;

using namespace tether::sema_test;

// Pinned literal operands; constants sharing a line pin the same literal value in their cases.
constexpr std::uint32_t kAddSecondArgument = 2U, kPointAPyValue = 2U;
constexpr std::uint32_t kUnsignedOperand = 2U, kGreenArmValue = 2U;
constexpr std::uint32_t kWildcardArmValue = 2U, kPatternPyValue = 2U;
constexpr std::uint32_t kUnreachableArmValue = 2U, kShadowSecondValue = 2U;
constexpr std::uint32_t kArraySecondElement = 2U;
constexpr std::uint32_t kMetersPayload = 3U, kBlueArmValue = 3U;
constexpr std::uint32_t kArrayDeclaredLength = 3U, kArrayThirdElement = 3U;
constexpr std::uint32_t kSourceReturnValue = 7U, kSpeakReturnValue = 7U, kPickArgument = 7U;
constexpr std::uint32_t kCounterInitValue = 8U, kPairFieldValue = 9U;
constexpr std::uint32_t kLimitValue = 16U;

// --- Cases.

// CEP:ID: TEST-200
// CEP:WHAT: Fully annotated declarations, calls, and assignments are accepted end to end.
// CEP:WHY: Pins the acceptance baseline of TTH-003 explicit typing: a two-parameter u32 function, a typed let, and its call site must all check with zero diagnostics.
// CEP:STATUS: complete
// CEP:FAILURE: expect_accept aborts if check() rejects the module or any diagnostic reaches the sink.
// CEP:ASSUMES: user_id hands out distinct ids for add, main, a, b, and x above kFirstUserNameId.
// CEP:COST: one fixture arena and a handful of AST nodes.
// CEP:EVIDENCE: the pass line "explicit_decls_accept" printed by this program's main.
void case_explicit_decls_accept() {
    Fixture fx;
    const std::uint32_t add = user_id("add");
    const std::uint32_t main = user_id("main");
    const std::uint32_t a = user_id("a");
    const std::uint32_t b = user_id("b");
    const std::uint32_t x = user_id("x");
    ast::Node* add_fn = d_fn(fx.arena, add, {d_param(fx.arena, a, u32_type(fx.arena)), d_param(fx.arena, b, u32_type(fx.arena))},
                             u32_type(fx.arena), s_block(fx.arena, {e_return(fx.arena, e_binary(fx.arena, ast::BinaryOp::add, e_ident(fx.arena, a), e_ident(fx.arena, b)))}));
    ast::Node* main_fn = d_fn(fx.arena, main, {}, t_unit(fx.arena),
                              s_block(fx.arena, {s_let(fx.arena, x, u32_type(fx.arena), e_call_named(fx.arena, add, {e_u32(fx.arena, 1U), e_u32(fx.arena, kAddSecondArgument)}))}));
    expect_accept(fx, *make_module(fx.arena, {add_fn, main_fn}));
}

// CEP:WHAT: A let without a type annotation is rejected even when the initializer is a fully typed literal.
// CEP:WHY: TTH-003 forbids inference at bindings, so the rejection must name type_no_inference instead of degrading into a different diagnostic.
// CEP:STATUS: complete
// CEP:FAILURE: expect_reject aborts unless the module is rejected with exactly type_no_inference.
// CEP:ASSUMES: a null declared_type on the VarDecl is the AST shape of an annotation-free let.
// CEP:COST: one fixture and one module check.
// CEP:EVIDENCE: the pass line "missing_type_reject" printed by this program's main.
void case_missing_type_reject() {
    Fixture fx;
    const std::uint32_t main = user_id("main");
    const std::uint32_t x = user_id("x");
    ast::Node* main_fn = d_fn(fx.arena, main, {}, t_unit(fx.arena),
                              s_block(fx.arena, {s_let(fx.arena, x, nullptr, e_u32(fx.arena, 1U))}));
    expect_reject(fx, *make_module(fx.arena, {main_fn}), core::DiagId::type_no_inference);
}

// CEP:WHAT: Returning a value from a function declared without a return type is rejected.
// CEP:WHY: A missing return annotation means unit under TTH-003, so the u32 return value must fail as type_mismatch.
// CEP:STATUS: complete
// CEP:FAILURE: expect_reject aborts unless check() rejects with type_mismatch.
// CEP:ASSUMES: a null return_type on the FnDecl is the AST shape of an unannotated function.
// CEP:COST: one fixture and one module check.
// CEP:EVIDENCE: the pass line "missing_return_type_reject" printed by this program's main.
void case_missing_return_type_reject() {
    Fixture fx;
    const std::uint32_t main = user_id("main");
    ast::Node* main_fn = d_fn(fx.arena, main, {}, nullptr,
                              s_block(fx.arena, {e_return(fx.arena, e_u32(fx.arena, 1U))}));
    expect_reject(fx, *make_module(fx.arena, {main_fn}), core::DiagId::type_mismatch);
}

// CEP:WHAT: Assigning an i32 literal to a u32 binding is rejected as an implicit conversion.
// CEP:WHY: TTH-007 allows no signedness crossing without an explicit conversion method, so the binding must name type_implicit_conversion.
// CEP:STATUS: complete
// CEP:FAILURE: expect_reject aborts unless the exact diagnostic id is observed.
// CEP:ASSUMES: e_literal with the builtin::kTypeI32 suffix models a source-level i32 literal.
// CEP:COST: one fixture and one module check.
// CEP:EVIDENCE: the pass line "signed_unsigned_assign_reject" printed by this program's main.
void case_signed_unsigned_assign_reject() {
    Fixture fx;
    const std::uint32_t main = user_id("main");
    const std::uint32_t x = user_id("x");
    ast::Node* main_fn = d_fn(fx.arena, main, {}, t_unit(fx.arena),
                              s_block(fx.arena, {s_let(fx.arena, x, u32_type(fx.arena), e_literal(fx.arena, 1U, builtin::kTypeI32))}));
    expect_reject(fx, *make_module(fx.arena, {main_fn}), core::DiagId::type_implicit_conversion);
}

// CEP:WHAT: A type alias resolves transparently to its target for binding and initialization.
// CEP:WHY: TTH-003 aliases are spelling-level, so a Width alias of u32 must accept a u32 initializer.
// CEP:STATUS: complete
// CEP:FAILURE: expect_accept aborts if the alias path fails to resolve or any diagnostic is emitted.
// CEP:ASSUMES: the alias is declared before the function that uses it in module item order.
// CEP:COST: one fixture, one alias node, one function.
// CEP:EVIDENCE: the pass line "alias_transparent_accept" printed by this program's main.
void case_alias_transparent_accept() {
    Fixture fx;
    const std::uint32_t main = user_id("main");
    const std::uint32_t width = user_id("Width");
    const std::uint32_t x = user_id("x");
    ast::Node* alias = d_alias(fx.arena, width, u32_type(fx.arena));
    ast::Node* main_fn = d_fn(fx.arena, main, {}, t_unit(fx.arena),
                              s_block(fx.arena, {s_let(fx.arena, x, t_path(fx.arena, width), e_u32(fx.arena, 1U))}));
    expect_accept(fx, *make_module(fx.arena, {alias, main_fn}));
}

// CEP:ID: TEST-201
// CEP:WHAT: Two single-field tuple structs with identical payload types stay distinct nominals.
// CEP:WHY: TTH-003 nominal typing: Meters and Feet must not unify even though both wrap f32 and derive Copy.
// CEP:STATUS: complete
// CEP:FAILURE: expect_reject aborts unless binding a Meters value as Feet fails with type_mismatch.
// CEP:ASSUMES: both structs are copy tuple structs so the attribute is constant across the pair.
// CEP:COST: two struct declarations and one rejection fixture.
// CEP:EVIDENCE: the pass line "newtype_distinct_reject" printed by this program's main.
void case_newtype_distinct_reject() {
    Fixture fx;
    const std::uint32_t main = user_id("main");
    const std::uint32_t meters = user_id("Meters");
    const std::uint32_t feet = user_id("Feet");
    const std::uint32_t value = user_id("v");
    const std::uint32_t m = user_id("m");
    const std::uint32_t f = user_id("f");
    ast::Node* meters_struct = d_struct(fx.arena, meters, {{value, f32_type(fx.arena)}}, true, true);
    ast::Node* feet_struct = d_struct(fx.arena, feet, {{value, f32_type(fx.arena)}}, true, true);
    ast::Node* main_fn = d_fn(fx.arena, main, {}, t_unit(fx.arena),
                              s_block(fx.arena, {s_let(fx.arena, m, t_path(fx.arena, meters),
                                                       e_struct_literal(fx.arena, meters, {{value, e_f32(fx.arena, kMetersPayload)}})),
                                                 s_let(fx.arena, f, t_path(fx.arena, feet), e_ident(fx.arena, m))}));
    expect_reject(fx, *make_module(fx.arena, {meters_struct, feet_struct, main_fn}), core::DiagId::type_mismatch);
}

// CEP:WHAT: Tuples compare structurally, so a (u32, bool) binding accepts a tuple expression of the same element types.
// CEP:WHY: TTH-003 makes tuples the one structural composite; this pins the contrast with the nominal struct cases.
// CEP:STATUS: complete
// CEP:FAILURE: expect_accept aborts if element-wise unification fails or any diagnostic is emitted.
// CEP:ASSUMES: e_bool builds the bool literal with the builtin bool literal kind.
// CEP:COST: one fixture and a two-element tuple.
// CEP:EVIDENCE: the pass line "tuple_structural_accept" printed by this program's main.
void case_tuple_structural_accept() {
    Fixture fx;
    const std::uint32_t main = user_id("main");
    const std::uint32_t pair = user_id("pair");
    ast::Node* main_fn = d_fn(fx.arena, main, {}, t_unit(fx.arena),
                              s_block(fx.arena, {s_let(fx.arena, pair,
                                                       t_tuple(fx.arena, {u32_type(fx.arena), t_path(fx.arena, builtin::kTypeBool)}),
                                                       e_tuple(fx.arena, {e_u32(fx.arena, 1U), e_bool(fx.arena, true)}))}));
    expect_accept(fx, *make_module(fx.arena, {main_fn}));
}

// CEP:ID: TEST-202
// CEP:WHAT: Named structs with identical field lists stay distinct nominals.
// CEP:WHY: TTH-003: PointA and PointB with the same x/y u32 fields must not unify, because structural equality is reserved for tuples.
// CEP:STATUS: complete
// CEP:FAILURE: expect_reject aborts unless binding a PointA value as PointB fails with type_mismatch.
// CEP:ASSUMES: both structs derive Copy so the attribute plays no role in the rejection.
// CEP:COST: two struct declarations and one rejection fixture.
// CEP:EVIDENCE: the pass line "identical_field_structs_reject" printed by this program's main.
void case_identical_field_structs_reject() {
    Fixture fx;
    const std::uint32_t main = user_id("main");
    const std::uint32_t point_a = user_id("PointA");
    const std::uint32_t point_b = user_id("PointB");
    const std::uint32_t px = user_id("px");
    const std::uint32_t py = user_id("py");
    const std::uint32_t a = user_id("a");
    const std::uint32_t b = user_id("b");
    ast::Node* first = d_struct(fx.arena, point_a, {{px, u32_type(fx.arena)}, {py, u32_type(fx.arena)}}, true);
    ast::Node* second = d_struct(fx.arena, point_b, {{px, u32_type(fx.arena)}, {py, u32_type(fx.arena)}}, true);
    ast::Node* main_fn = d_fn(fx.arena, main, {}, t_unit(fx.arena),
                              s_block(fx.arena, {s_let(fx.arena, a, t_path(fx.arena, point_a),
                                                       e_struct_literal(fx.arena, point_a, {{px, e_u32(fx.arena, 1U)}, {py, e_u32(fx.arena, kPointAPyValue)}})),
                                                 s_let(fx.arena, b, t_path(fx.arena, point_b), e_ident(fx.arena, a))}));
    expect_reject(fx, *make_module(fx.arena, {first, second, main_fn}), core::DiagId::type_mismatch);
}

// CEP:ID: TEST-203
// CEP:WHAT: A generic struct type used without its explicit arguments is rejected.
// CEP:WHY: TTH-003 explicit instantiation: Box declared with parameter T must be spelled Box<...>, so the bare path must fail with type_generic_argument_required.
// CEP:STATUS: complete
// CEP:FAILURE: expect_reject aborts unless the exact diagnostic id is observed.
// CEP:ASSUMES: the generic parameter list is attached to the StructDecl directly because d_struct takes no generic parameters.
// CEP:COST: one struct with one generic parameter and one rejection fixture.
// CEP:EVIDENCE: the pass line "missing_generic_args_reject" printed by this program's main.
void case_missing_generic_args_reject() {
    Fixture fx;
    const std::uint32_t main = user_id("main");
    const std::uint32_t box = user_id("Box");
    const std::uint32_t t = user_id("T");
    const std::uint32_t inner = user_id("v");
    const std::uint32_t b = user_id("b");
    ast::Node* box_struct = d_struct(fx.arena, box, {{inner, t_path(fx.arena, t)}}, false, false);
    static_cast<ast::StructDecl*>(box_struct)->generics = pointer_array(fx.arena, std::vector<ast::GenericParam*>{d_generic(fx.arena, t)});
    static_cast<ast::StructDecl*>(box_struct)->generic_count = 1U;
    ast::Node* main_fn = d_fn(fx.arena, main, {}, t_unit(fx.arena),
                              s_block(fx.arena, {s_let(fx.arena, b, t_path(fx.arena, box), nullptr)}));
    expect_reject(fx, *make_module(fx.arena, {box_struct, main_fn}), core::DiagId::type_generic_argument_required);
}

// CEP:WHAT: A binding annotated with an undeclared type name is rejected.
// CEP:WHY: Name resolution must reject the Bogus path with type_unknown before any unification is attempted.
// CEP:STATUS: complete
// CEP:FAILURE: expect_reject aborts unless the exact diagnostic id is observed.
// CEP:ASSUMES: no module item declares the name Bogus.
// CEP:COST: one fixture and one module check.
// CEP:EVIDENCE: the pass line "unknown_type_reject" printed by this program's main.
void case_unknown_type_reject() {
    Fixture fx;
    const std::uint32_t main = user_id("main");
    const std::uint32_t bogus = user_id("Bogus");
    const std::uint32_t x = user_id("x");
    ast::Node* main_fn = d_fn(fx.arena, main, {}, t_unit(fx.arena),
                              s_block(fx.arena, {s_let(fx.arena, x, t_path(fx.arena, bogus), e_u32(fx.arena, 1U))}));
    expect_reject(fx, *make_module(fx.arena, {main_fn}), core::DiagId::type_unknown);
}

// CEP:ID: TEST-204
// CEP:WHAT: A generic call with explicit arguments checks the declared trait bound; with the impl present it is accepted and without it the bound fails.
// CEP:WHY: TTH-015 generic dispatch: loudest<T: Shout> must verify Cat: Shout through the impl table, so the missing impl must surface as a rejection.
// CEP:STATUS: complete
// CEP:FAILURE: the accepting fixture aborts on any diagnostic; the rejecting fixture aborts unless type_mismatch is observed.
// CEP:ASSUMES: trait, struct, impl, and function names intern to one stable id set across both fixtures.
// CEP:COST: two full fixtures, one per verdict.
// CEP:EVIDENCE: the pass line "unchecked_generic_bound_reject" printed by this program's main.
void case_unchecked_generic_bound_reject() {
    const std::uint32_t main = user_id("main");
    const std::uint32_t shout = user_id("Shout");
    const std::uint32_t cat = user_id("Cat");
    const std::uint32_t loudest = user_id("loudest");
    const std::uint32_t t = user_id("T");
    const std::uint32_t v = user_id("v");
    const std::uint32_t c = user_id("c");

    Fixture accepting;
    ast::Node* trait = d_trait(accepting.arena, shout);
    ast::Node* cat_struct = d_struct(accepting.arena, cat, {});
    ast::Node* impl = d_impl(accepting.arena, shout, t_path(accepting.arena, cat), {});
    ast::Node* loudest_fn = d_fn(accepting.arena, loudest, {d_param(accepting.arena, v, t_path(accepting.arena, t))},
                                 t_path(accepting.arena, t),
                                 s_block(accepting.arena, {e_return(accepting.arena, e_ident(accepting.arena, v))}),
                                 0U, false, {d_generic(accepting.arena, t, {t_path(accepting.arena, shout)})});
    std::vector<ast::Node*> statements{
        s_let(accepting.arena, c, t_path(accepting.arena, cat), e_struct_literal(accepting.arena, cat, {})),
        s_let(accepting.arena, user_id("r"), t_path(accepting.arena, cat),
              e_generic_call(accepting.arena, loudest, {e_ident(accepting.arena, c)}, {t_path(accepting.arena, cat)})),
    };
    ast::Node* caller = d_fn(accepting.arena, main, {}, t_unit(accepting.arena), s_block(accepting.arena, statements));
    expect_accept(accepting, *make_module(accepting.arena, {trait, cat_struct, impl, loudest_fn, caller}));

    Fixture rejecting;
    ast::Node* trait2 = d_trait(rejecting.arena, shout);
    ast::Node* cat_struct2 = d_struct(rejecting.arena, cat, {});
    ast::Node* loudest_fn2 = d_fn(rejecting.arena, loudest, {d_param(rejecting.arena, v, t_path(rejecting.arena, t))},
                                  t_path(rejecting.arena, t),
                                  s_block(rejecting.arena, {e_return(rejecting.arena, e_ident(rejecting.arena, v))}),
                                  0U, false, {d_generic(rejecting.arena, t, {t_path(rejecting.arena, shout)})});
    ast::Node* caller2 = d_fn(rejecting.arena, main, {}, t_unit(rejecting.arena),
                              s_block(rejecting.arena, {s_let(rejecting.arena, c, t_path(rejecting.arena, cat),
                                                              e_struct_literal(rejecting.arena, cat, {})),
                                                        s_let(rejecting.arena, user_id("r"), t_path(rejecting.arena, cat),
                                                              e_generic_call(rejecting.arena, loudest, {e_ident(rejecting.arena, c)},
                                                                             {t_path(rejecting.arena, cat)}))}));
    expect_reject(rejecting, *make_module(rejecting.arena, {trait2, cat_struct2, loudest_fn2, caller2}),
                  core::DiagId::type_mismatch);
}

// CEP:WHAT: Two impls of the same trait for the same target type are rejected.
// CEP:WHY: TTH-015 coherence: the duplicate registration must be rejected with name_duplicate.
// CEP:STATUS: complete
// CEP:FAILURE: expect_reject aborts unless the exact diagnostic id is observed.
// CEP:ASSUMES: both impl blocks are empty, so only the registration clash can fail.
// CEP:COST: one trait, one struct, two impls, one fixture.
// CEP:EVIDENCE: the pass line "duplicate_impl_reject" printed by this program's main.
void case_duplicate_impl_reject() {
    Fixture fx;
    const std::uint32_t shout = user_id("Shout");
    const std::uint32_t cat = user_id("Cat");
    ast::Node* trait = d_trait(fx.arena, shout);
    ast::Node* cat_struct = d_struct(fx.arena, cat, {});
    ast::Node* first = d_impl(fx.arena, shout, t_path(fx.arena, cat), {});
    ast::Node* second = d_impl(fx.arena, shout, t_path(fx.arena, cat), {});
    expect_reject(fx, *make_module(fx.arena, {trait, cat_struct, first, second}), core::DiagId::name_duplicate);
}

// CEP:ID: TEST-205
// CEP:WHAT: Adding an i32 and a u32 operand is rejected at the operator.
// CEP:WHY: TTH-007 requires both operands of a binary arithmetic operator to share one primitive type, so mixed signedness must fail with type_mismatch.
// CEP:STATUS: complete
// CEP:FAILURE: expect_reject aborts unless the exact diagnostic id is observed.
// CEP:ASSUMES: the i32 binding is built with an i32-suffixed literal so both operand types are explicit.
// CEP:COST: three bindings and one rejection fixture.
// CEP:EVIDENCE: the pass line "mixed_signedness_reject" printed by this program's main.
void case_mixed_signedness_reject() {
    Fixture fx;
    const std::uint32_t main = user_id("main");
    const std::uint32_t x = user_id("x");
    const std::uint32_t y = user_id("y");
    const std::uint32_t z = user_id("z");
    ast::Node* main_fn = d_fn(fx.arena, main, {}, t_unit(fx.arena),
                              s_block(fx.arena, {s_let(fx.arena, x, i32_type(fx.arena), e_literal(fx.arena, 1U, builtin::kTypeI32)),
                                                 s_let(fx.arena, y, u32_type(fx.arena), e_u32(fx.arena, kUnsignedOperand)),
                                                 s_let(fx.arena, z, i32_type(fx.arena),
                                                       e_binary(fx.arena, ast::BinaryOp::add, e_ident(fx.arena, x), e_ident(fx.arena, y)))}));
    expect_reject(fx, *make_module(fx.arena, {main_fn}), core::DiagId::type_mismatch);
}

// CEP:WHAT: Binding an f32 value to an i32 binding is rejected as an implicit conversion.
// CEP:WHY: TTH-007 numeric families never convert implicitly, so the assignment must name type_implicit_conversion.
// CEP:STATUS: complete
// CEP:FAILURE: expect_reject aborts unless the exact diagnostic id is observed.
// CEP:ASSUMES: the f32 initializer is an f32-suffixed literal.
// CEP:COST: two bindings and one rejection fixture.
// CEP:EVIDENCE: the pass line "implicit_conversion_reject" printed by this program's main.
void case_implicit_conversion_reject() {
    Fixture fx;
    const std::uint32_t main = user_id("main");
    const std::uint32_t f = user_id("f");
    const std::uint32_t i = user_id("i");
    ast::Node* main_fn = d_fn(fx.arena, main, {}, t_unit(fx.arena),
                              s_block(fx.arena, {s_let(fx.arena, f, f32_type(fx.arena), e_f32(fx.arena, 1U)),
                                                 s_let(fx.arena, i, i32_type(fx.arena), e_ident(fx.arena, f))}));
    expect_reject(fx, *make_module(fx.arena, {main_fn}), core::DiagId::type_implicit_conversion);
}

// CEP:ID: TEST-206
// CEP:WHAT: A struct literal that leaves out a declared field is rejected.
// CEP:WHY: TTH-003 struct construction is total, so the missing y field must fail with type_mismatch.
// CEP:STATUS: complete
// CEP:FAILURE: expect_reject aborts unless the exact diagnostic id is observed.
// CEP:ASSUMES: Point declares exactly the two u32 fields x and y.
// CEP:COST: one struct and one rejection fixture.
// CEP:EVIDENCE: the pass line "struct_literal_missing_field_reject" printed by this program's main.
void case_struct_literal_missing_field_reject() {
    Fixture fx;
    const std::uint32_t main = user_id("main");
    const std::uint32_t point = user_id("Point");
    const std::uint32_t px = user_id("x");
    const std::uint32_t py = user_id("y");
    const std::uint32_t p = user_id("p");
    ast::Node* point_struct = d_struct(fx.arena, point, {{px, u32_type(fx.arena)}, {py, u32_type(fx.arena)}});
    ast::Node* main_fn = d_fn(fx.arena, main, {}, t_unit(fx.arena),
                              s_block(fx.arena, {s_let(fx.arena, p, t_path(fx.arena, point),
                                                       e_struct_literal(fx.arena, point, {{px, e_u32(fx.arena, 1U)}}))}));
    expect_reject(fx, *make_module(fx.arena, {point_struct, main_fn}), core::DiagId::type_mismatch);
}

// CEP:ID: TEST-207
// CEP:WHAT: A struct literal that names a field the struct never declared is rejected.
// CEP:WHY: Field names resolve through the declaration, so the unknown z must fail with name_undefined rather than a type error.
// CEP:STATUS: complete
// CEP:FAILURE: expect_reject aborts unless the exact diagnostic id is observed.
// CEP:ASSUMES: Point declares only the x field.
// CEP:COST: one struct and one rejection fixture.
// CEP:EVIDENCE: the pass line "struct_literal_unknown_field_reject" printed by this program's main.
void case_struct_literal_unknown_field_reject() {
    Fixture fx;
    const std::uint32_t main = user_id("main");
    const std::uint32_t point = user_id("Point");
    const std::uint32_t px = user_id("x");
    const std::uint32_t pz = user_id("z");
    const std::uint32_t p = user_id("p");
    ast::Node* point_struct = d_struct(fx.arena, point, {{px, u32_type(fx.arena)}});
    ast::Node* main_fn = d_fn(fx.arena, main, {}, t_unit(fx.arena),
                              s_block(fx.arena, {s_let(fx.arena, p, t_path(fx.arena, point),
                                                       e_struct_literal(fx.arena, point, {{pz, e_u32(fx.arena, 1U)}}))}));
    expect_reject(fx, *make_module(fx.arena, {point_struct, main_fn}), core::DiagId::name_undefined);
}

// CEP:ID: TEST-208
// CEP:WHAT: A match that covers every variant of the scrutinee enum is accepted.
// CEP:WHY: TTH-003 exhaustiveness: Red, Green, and Blue arms must satisfy the checker with no wildcard arm.
// CEP:STATUS: complete
// CEP:FAILURE: expect_accept aborts if any arm fails to type or any diagnostic is emitted.
// CEP:ASSUMES: the match is the function's tail expression, the shape used for value-producing matches.
// CEP:COST: one enum and one three-arm match.
// CEP:EVIDENCE: the pass line "match_exhaustive_accept" printed by this program's main.
void case_match_exhaustive_accept() {
    Fixture fx;
    const std::uint32_t paint = user_id("paint");
    const std::uint32_t color = user_id("Color");
    const std::uint32_t red = user_id("Red");
    const std::uint32_t green = user_id("Green");
    const std::uint32_t blue = user_id("Blue");
    const std::uint32_t c = user_id("c");
    ast::Node* color_enum = d_enum(fx.arena, color, {d_variant(fx.arena, red, {}), d_variant(fx.arena, green, {}), d_variant(fx.arena, blue, {})});
    ast::Expr* match_expr = e_match(fx.arena, e_ident(fx.arena, c),
                                    {{p_path(fx.arena, red), e_u32(fx.arena, 1U)},
                                     {p_path(fx.arena, green), e_u32(fx.arena, kGreenArmValue)},
                                     {p_path(fx.arena, blue), e_u32(fx.arena, kBlueArmValue)}});
    ast::Node* paint_fn = d_fn(fx.arena, paint, {d_param(fx.arena, c, t_path(fx.arena, color))},
                               u32_type(fx.arena), s_block(fx.arena, {}, match_expr));
    expect_accept(fx, *make_module(fx.arena, {color_enum, paint_fn}));
}

// CEP:ID: TEST-209
// CEP:WHAT: A match that misses a variant and carries no wildcard is rejected.
// CEP:WHY: TTH-003: skipping Green must produce match_not_exhaustive.
// CEP:STATUS: complete
// CEP:FAILURE: expect_reject aborts unless the exact diagnostic id is observed.
// CEP:ASSUMES: the enum declares exactly Red and Green.
// CEP:COST: one enum and one single-arm match.
// CEP:EVIDENCE: the pass line "match_non_exhaustive_reject" printed by this program's main.
void case_match_non_exhaustive_reject() {
    Fixture fx;
    const std::uint32_t paint = user_id("paint");
    const std::uint32_t color = user_id("Color");
    const std::uint32_t red = user_id("Red");
    const std::uint32_t green = user_id("Green");
    const std::uint32_t c = user_id("c");
    ast::Node* color_enum = d_enum(fx.arena, color, {d_variant(fx.arena, red, {}), d_variant(fx.arena, green, {})});
    ast::Expr* match_expr = e_match(fx.arena, e_ident(fx.arena, c), {{p_path(fx.arena, red), e_u32(fx.arena, 1U)}});
    ast::Node* paint_fn = d_fn(fx.arena, paint, {d_param(fx.arena, c, t_path(fx.arena, color))},
                               u32_type(fx.arena), s_block(fx.arena, {}, match_expr));
    expect_reject(fx, *make_module(fx.arena, {color_enum, paint_fn}), core::DiagId::match_not_exhaustive);
}

// CEP:ID: TEST-210
// CEP:WHAT: A wildcard arm completes coverage of a partial variant match.
// CEP:WHY: TTH-003: the underscore pattern must subsume the uncovered Green variant.
// CEP:STATUS: complete
// CEP:FAILURE: expect_accept aborts if the wildcard is not treated as total.
// CEP:ASSUMES: p_wildcard builds the underscore pattern node.
// CEP:COST: one enum and one two-arm match.
// CEP:EVIDENCE: the pass line "wildcard_match_accept" printed by this program's main.
void case_wildcard_match_accept() {
    Fixture fx;
    const std::uint32_t paint = user_id("paint");
    const std::uint32_t color = user_id("Color");
    const std::uint32_t red = user_id("Red");
    const std::uint32_t green = user_id("Green");
    const std::uint32_t c = user_id("c");
    ast::Node* color_enum = d_enum(fx.arena, color, {d_variant(fx.arena, red, {}), d_variant(fx.arena, green, {})});
    ast::Expr* match_expr = e_match(fx.arena, e_ident(fx.arena, c),
                                    {{p_path(fx.arena, red), e_u32(fx.arena, 1U)}, {p_wildcard(fx.arena), e_u32(fx.arena, kWildcardArmValue)}});
    ast::Node* paint_fn = d_fn(fx.arena, paint, {d_param(fx.arena, c, t_path(fx.arena, color))},
                               u32_type(fx.arena), s_block(fx.arena, {}, match_expr));
    expect_accept(fx, *make_module(fx.arena, {color_enum, paint_fn}));
}

// CEP:ID: TEST-211
// CEP:WHAT: Arms placed after an irrefutable wildcard arm are rejected as unreachable.
// CEP:WHY: TTH-003: a wildcard in first position makes the later Red arm dead, which must be named match_unreachable_arm.
// CEP:STATUS: complete
// CEP:FAILURE: expect_reject aborts unless the exact diagnostic id is observed.
// CEP:ASSUMES: the enum declares exactly one variant.
// CEP:COST: one enum and one two-arm match.
// CEP:EVIDENCE: the pass line "match_unreachable_arm_reject" printed by this program's main.
void case_match_unreachable_arm_reject() {
    Fixture fx;
    const std::uint32_t paint = user_id("paint");
    const std::uint32_t color = user_id("Color");
    const std::uint32_t red = user_id("Red");
    const std::uint32_t c = user_id("c");
    ast::Node* color_enum = d_enum(fx.arena, color, {d_variant(fx.arena, red, {})});
    ast::Expr* match_expr = e_match(fx.arena, e_ident(fx.arena, c),
                                    {{p_wildcard(fx.arena), e_u32(fx.arena, 1U)}, {p_path(fx.arena, red), e_u32(fx.arena, kUnreachableArmValue)}});
    ast::Node* paint_fn = d_fn(fx.arena, paint, {d_param(fx.arena, c, t_path(fx.arena, color))},
                               u32_type(fx.arena), s_block(fx.arena, {}, match_expr));
    expect_reject(fx, *make_module(fx.arena, {color_enum, paint_fn}), core::DiagId::match_unreachable_arm);
}

// CEP:ID: TEST-212
// CEP:WHAT: A let with a struct pattern binds every field with its declared type.
// CEP:WHY: TTH-003 pattern binding: Point { x, y } must introduce x and y as u32 so returning x typechecks.
// CEP:STATUS: complete
// CEP:FAILURE: expect_accept aborts if a binding is missing or typed differently from the field.
// CEP:ASSUMES: p_struct assembles the field-name and subpattern arrays the checker walks.
// CEP:COST: one struct, one pattern, one struct literal.
// CEP:EVIDENCE: the pass line "let_pattern_binds_fields" printed by this program's main.
void case_let_pattern_binds_fields() {
    Fixture fx;
    const std::uint32_t main = user_id("main");
    const std::uint32_t point = user_id("Point");
    const std::uint32_t px = user_id("x");
    const std::uint32_t py = user_id("y");
    ast::Node* point_struct = d_struct(fx.arena, point, {{px, u32_type(fx.arena)}, {py, u32_type(fx.arena)}});
    ast::Pattern* pattern = p_struct(fx.arena, {{px, p_binding(fx.arena, px)}, {py, p_binding(fx.arena, py)}});
    ast::Node* main_fn = d_fn(fx.arena, main, {}, u32_type(fx.arena),
                              s_block(fx.arena, {s_let_pattern(fx.arena, pattern, t_path(fx.arena, point),
                                                               e_struct_literal(fx.arena, point, {{px, e_u32(fx.arena, 1U)}, {py, e_u32(fx.arena, kPatternPyValue)}})),
                                                 e_return(fx.arena, e_ident(fx.arena, px))}));
    expect_accept(fx, *make_module(fx.arena, {point_struct, main_fn}));
}

// CEP:ID: TEST-213
// CEP:WHAT: Loop bodies need no condition while while conditions must be boolean.
// CEP:WHY: TTH-003 control flow: a u32 while condition must fail with type_mismatch and a bool condition with a break must pass.
// CEP:STATUS: complete
// CEP:FAILURE: the rejecting fixture aborts unless type_mismatch is observed; the accepting fixture aborts on any diagnostic.
// CEP:ASSUMES: e_node builds the raw while, loop, and break expression nodes the parser would produce.
// CEP:COST: two fixtures, one per verdict.
// CEP:EVIDENCE: the pass line "loop_condition_bool" printed by this program's main.
void case_loop_condition_bool() {
    const std::uint32_t main = user_id("main");
    const std::uint32_t spin = user_id("spin");
    const std::uint32_t count = user_id("count");

    Fixture rejecting;
    ast::Expr* while_loop = e_node(rejecting.arena, ast::NodeKind::expr_while);
    while_loop->lhs = e_u32(rejecting.arena, 1U);
    while_loop->body = s_block(rejecting.arena, {});
    ast::Node* reject_fn = d_fn(rejecting.arena, main, {}, t_unit(rejecting.arena), s_block(rejecting.arena, {while_loop}));
    expect_reject(rejecting, *make_module(rejecting.arena, {reject_fn}), core::DiagId::type_mismatch);

    Fixture accepting;
    ast::Expr* loop_expr = e_node(accepting.arena, ast::NodeKind::expr_loop);
    loop_expr->body = s_block(accepting.arena, {});
    ast::Expr* while_loop2 = e_node(accepting.arena, ast::NodeKind::expr_while);
    while_loop2->lhs = e_bool(accepting.arena, true);
    while_loop2->body = s_block(accepting.arena, {e_node(accepting.arena, ast::NodeKind::expr_break)});
    ast::Node* accept_fn = d_fn(accepting.arena, spin, {}, t_unit(accepting.arena),
                                s_block(accepting.arena, {s_let(accepting.arena, count, u32_type(accepting.arena), e_u32(accepting.arena, 0U)), loop_expr, while_loop2}));
    expect_accept(accepting, *make_module(accepting.arena, {accept_fn}));
}

// CEP:WHAT: An annotation-free let is rejected even when a typed function call makes the type obvious.
// CEP:WHY: TTH-003 forbids inference at bindings, so the u32-returning source function must not seed the let's type.
// CEP:STATUS: complete
// CEP:FAILURE: expect_reject aborts unless type_no_inference is observed.
// CEP:ASSUMES: source is declared before main in module item order.
// CEP:COST: two functions and one rejection fixture.
// CEP:EVIDENCE: the pass line "no_inference_enforced" printed by this program's main.
void case_no_inference_enforced() {
    Fixture fx;
    const std::uint32_t main = user_id("main");
    const std::uint32_t source = user_id("source");
    const std::uint32_t value = user_id("value");
    ast::Node* source_fn = d_fn(fx.arena, source, {}, u32_type(fx.arena), s_block(fx.arena, {e_return(fx.arena, e_u32(fx.arena, kSourceReturnValue))}));
    ast::Node* main_fn = d_fn(fx.arena, main, {}, t_unit(fx.arena),
                              s_block(fx.arena, {s_let(fx.arena, value, nullptr, e_call_named(fx.arena, source, {}))}));
    expect_reject(fx, *make_module(fx.arena, {source_fn, main_fn}), core::DiagId::type_no_inference);
}

// CEP:ID: TEST-214
// CEP:WHAT: A constant accepts an evaluable declared type, while an unknown type or a missing annotation is rejected.
// CEP:WHY: TTH-016 const contract: the typed LIMIT must check, and the Bogus-typed and unannotated forms must name type_unknown and type_no_inference.
// CEP:STATUS: complete
// CEP:FAILURE: the accepting fixture aborts on any diagnostic; each rejecting fixture aborts unless its exact id is observed.
// CEP:ASSUMES: d_const marks the VarDecl with is_const so the checker takes the constant path.
// CEP:COST: three fixtures, one per verdict.
// CEP:EVIDENCE: the pass line "const_decl_check" printed by this program's main.
void case_const_decl_check() {
    const std::uint32_t limit = user_id("LIMIT");
    const std::uint32_t bogus = user_id("Bogus");

    Fixture accepting;
    ast::Node* constant = d_const(accepting.arena, limit, u32_type(accepting.arena), e_u32(accepting.arena, kLimitValue));
    expect_accept(accepting, *make_module(accepting.arena, {constant}));

    Fixture unknown;
    ast::Node* bad_type = d_const(unknown.arena, bogus, t_path(unknown.arena, bogus), e_u32(unknown.arena, 1U));
    expect_reject(unknown, *make_module(unknown.arena, {bad_type}), core::DiagId::type_unknown);

    Fixture unannotated;
    ast::Node* no_type = d_const(unannotated.arena, limit, nullptr, e_u32(unannotated.arena, 1U));
    expect_reject(unannotated, *make_module(unannotated.arena, {no_type}), core::DiagId::type_no_inference);
}

// CEP:WHAT: A static declares global storage with an explicit type and resolves from a function body.
// CEP:WHY: TTH-016 statics must register as globals so returning COUNTER typechecks against the u64 return.
// CEP:STATUS: complete
// CEP:FAILURE: expect_accept aborts if the static fails to resolve or the u64 return mismatches.
// CEP:ASSUMES: d_static marks the VarDecl with is_static.
// CEP:COST: one static, one function, one fixture.
// CEP:EVIDENCE: the pass line "static_decl_accept" printed by this program's main.
void case_static_decl_accept() {
    Fixture fx;
    const std::uint32_t main = user_id("main");
    const std::uint32_t counter = user_id("COUNTER");
    ast::Node* global = d_static(fx.arena, counter, u64_type(fx.arena), e_u64(fx.arena, kCounterInitValue));
    ast::Node* main_fn = d_fn(fx.arena, main, {}, u64_type(fx.arena),
                              s_block(fx.arena, {e_return(fx.arena, e_ident(fx.arena, counter))}));
    expect_accept(fx, *make_module(fx.arena, {global, main_fn}));
}

// CEP:ID: TEST-215
// CEP:WHAT: A private module item is invisible outside its module while a pub item resolves.
// CEP:WHY: TTH-016 visibility: calling the private helper must fail with name_visibility and its pub twin must pass.
// CEP:STATUS: complete
// CEP:FAILURE: the rejecting fixture aborts unless name_visibility is observed; the accepting fixture aborts on any diagnostic.
// CEP:ASSUMES: the visibility field is set directly on the FnDecl because d_fn takes no visibility parameter.
// CEP:COST: two fixtures, one per verdict.
// CEP:EVIDENCE: the pass line "visibility_enforcement" printed by this program's main.
void case_visibility_enforcement() {
    const std::uint32_t main = user_id("main");
    const std::uint32_t helper = user_id("helper");
    const std::uint32_t inner = user_id("inner");

    Fixture rejecting;
    ast::Node* private_mod = d_mod(rejecting.arena, inner, {d_fn(rejecting.arena, helper, {}, t_unit(rejecting.arena), s_block(rejecting.arena, {}))});
    ast::Node* caller = d_fn(rejecting.arena, main, {}, t_unit(rejecting.arena),
                             s_block(rejecting.arena, {e_call_named(rejecting.arena, helper, {})}));
    expect_reject(rejecting, *make_module(rejecting.arena, {private_mod, caller}), core::DiagId::name_visibility);

    Fixture accepting;
    ast::Node* public_fn = d_fn(accepting.arena, helper, {}, t_unit(accepting.arena), s_block(accepting.arena, {}));
    static_cast<ast::FnDecl*>(public_fn)->visibility = sema::kVisibilityPub;
    ast::Node* public_mod = d_mod(accepting.arena, inner, {public_fn});
    ast::Node* caller2 = d_fn(accepting.arena, main, {}, t_unit(accepting.arena),
                              s_block(accepting.arena, {e_call_named(accepting.arena, helper, {})}));
    expect_accept(accepting, *make_module(accepting.arena, {public_mod, caller2}));
}

// CEP:WHAT: Rebinding an already visible name with a second let is rejected.
// CEP:WHY: TTH-016 forbids shadowing, so the second x must be named with the shadowing diagnostic.
// CEP:STATUS: complete
// CEP:FAILURE: expect_reject aborts unless the exact diagnostic id is observed.
// CEP:ASSUMES: both lets use the same interned id for x.
// CEP:COST: two lets and one rejection fixture.
// CEP:EVIDENCE: the pass line "shadowing_reject" printed by this program's main.
void case_shadowing_reject() {
    Fixture fx;
    const std::uint32_t main = user_id("main");
    const std::uint32_t x = user_id("x");
    ast::Node* main_fn = d_fn(fx.arena, main, {}, t_unit(fx.arena),
                              s_block(fx.arena, {s_let(fx.arena, x, u32_type(fx.arena), e_u32(fx.arena, 1U)),
                                                 s_let(fx.arena, x, u32_type(fx.arena), e_u32(fx.arena, kShadowSecondValue))}));
    expect_reject(fx, *make_module(fx.arena, {main_fn}), core::DiagId::shadowing);
}

// CEP:ID: TEST-216
// CEP:WHAT: Array indexing yields the element type and field access yields the declared field type.
// CEP:WHY: TTH-003 place typing: arr[0] must be u32 and p.b must be u32 so the return typechecks.
// CEP:STATUS: complete
// CEP:FAILURE: expect_accept aborts if either place type diverges from the declared field or element type.
// CEP:ASSUMES: the array literal length matches the declared length of three.
// CEP:COST: one struct, one array, one fixture.
// CEP:EVIDENCE: the pass line "array_index_and_field_accept" printed by this program's main.
void case_array_index_and_field_accept() {
    Fixture fx;
    const std::uint32_t main = user_id("main");
    const std::uint32_t pair = user_id("Pair");
    const std::uint32_t pa = user_id("a");
    const std::uint32_t pb = user_id("b");
    const std::uint32_t arr = user_id("arr");
    const std::uint32_t first = user_id("first");
    const std::uint32_t p = user_id("p");
    ast::Node* pair_struct = d_struct(fx.arena, pair, {{pa, u32_type(fx.arena)}, {pb, u32_type(fx.arena)}});
    ast::Node* main_fn = d_fn(fx.arena, main, {}, u32_type(fx.arena),
                              s_block(fx.arena, {s_let(fx.arena, arr, t_array(fx.arena, u32_type(fx.arena), kArrayDeclaredLength),
                                                       e_array(fx.arena, {e_u32(fx.arena, 1U), e_u32(fx.arena, kArraySecondElement), e_u32(fx.arena, kArrayThirdElement)})),
                                                 s_let(fx.arena, first, u32_type(fx.arena), e_index(fx.arena, e_ident(fx.arena, arr), e_u32(fx.arena, 0U))),
                                                 s_let(fx.arena, p, t_path(fx.arena, pair),
                                                       e_struct_literal(fx.arena, pair, {{pa, e_ident(fx.arena, first)}, {pb, e_u32(fx.arena, kPairFieldValue)}})),
                                                 e_return(fx.arena, e_field(fx.arena, e_ident(fx.arena, p), pb))}));
    expect_accept(fx, *make_module(fx.arena, {pair_struct, main_fn}));
}

// CEP:ID: TEST-217
// CEP:WHAT: Generic calls need explicit type arguments, which are then bound through the signature.
// CEP:WHY: TTH-015: pick<T> called as pick<u32> must check, and the bare call must fail with type_generic_argument_required.
// CEP:STATUS: complete
// CEP:FAILURE: the accepting fixture aborts on any diagnostic; the rejecting fixture aborts unless the exact id is observed.
// CEP:ASSUMES: e_generic_call attaches the explicit argument list to the call node.
// CEP:COST: two fixtures, one per verdict.
// CEP:EVIDENCE: the pass line "generic_fn_call" printed by this program's main.
void case_generic_fn_call() {
    const std::uint32_t main = user_id("main");
    const std::uint32_t pick = user_id("pick");
    const std::uint32_t t = user_id("T");
    const std::uint32_t v = user_id("v");

    Fixture accepting;
    ast::Node* pick_fn = d_fn(accepting.arena, pick, {d_param(accepting.arena, v, t_path(accepting.arena, t))},
                              t_path(accepting.arena, t),
                              s_block(accepting.arena, {e_return(accepting.arena, e_ident(accepting.arena, v))}),
                              0U, false, {d_generic(accepting.arena, t)});
    ast::Node* caller = d_fn(accepting.arena, main, {}, u32_type(accepting.arena),
                             s_block(accepting.arena, {e_return(accepting.arena,
                                                                e_generic_call(accepting.arena, pick, {e_u32(accepting.arena, kPickArgument)}, {u32_type(accepting.arena)}))}));
    expect_accept(accepting, *make_module(accepting.arena, {pick_fn, caller}));

    Fixture rejecting;
    ast::Node* pick_fn2 = d_fn(rejecting.arena, pick, {d_param(rejecting.arena, v, t_path(rejecting.arena, t))},
                               t_path(rejecting.arena, t),
                               s_block(rejecting.arena, {e_return(rejecting.arena, e_ident(rejecting.arena, v))}),
                               0U, false, {d_generic(rejecting.arena, t)});
    ast::Node* caller2 = d_fn(rejecting.arena, main, {}, u32_type(rejecting.arena),
                              s_block(rejecting.arena, {e_return(rejecting.arena, e_call_named(rejecting.arena, pick, {e_u32(rejecting.arena, kPickArgument)}))}));
    expect_reject(rejecting, *make_module(rejecting.arena, {pick_fn2, caller2}), core::DiagId::type_generic_argument_required);
}

// CEP:WHAT: Two top-level functions sharing one spelling are rejected.
// CEP:WHY: TTH-016 module scoping: the second dup registration must fail with name_duplicate.
// CEP:STATUS: complete
// CEP:FAILURE: expect_reject aborts unless the exact diagnostic id is observed.
// CEP:ASSUMES: both functions share the interned dup id.
// CEP:COST: two function declarations and one fixture.
// CEP:EVIDENCE: the pass line "duplicate_decl_reject" printed by this program's main.
void case_duplicate_decl_reject() {
    Fixture fx;
    const std::uint32_t dup = user_id("dup");
    ast::Node* first = d_fn(fx.arena, dup, {}, t_unit(fx.arena), s_block(fx.arena, {}));
    ast::Node* second = d_fn(fx.arena, dup, {}, t_unit(fx.arena), s_block(fx.arena, {}));
    expect_reject(fx, *make_module(fx.arena, {first, second}), core::DiagId::name_duplicate);
}

// CEP:ID: TEST-218
// CEP:WHAT: Methods declared for Self on an impl resolve through their receiver, and unknown methods are rejected.
// CEP:WHY: TTH-015 method resolution: cat.speak() must typecheck through the inherent impl while a u32 receiver must fail with name_undefined.
// CEP:STATUS: complete
// CEP:FAILURE: the accepting fixture aborts on any diagnostic; the rejecting fixture aborts unless name_undefined is observed.
// CEP:ASSUMES: d_self_param marks the receiver parameter so the checker binds Self.
// CEP:COST: two fixtures, one per verdict.
// CEP:EVIDENCE: the pass line "method_call_self" printed by this program's main.
void case_method_call_self() {
    const std::uint32_t main = user_id("main");
    const std::uint32_t cat = user_id("Cat");
    const std::uint32_t speak = user_id("speak");
    const std::uint32_t c = user_id("c");

    Fixture accepting;
    ast::Node* cat_struct = d_struct(accepting.arena, cat, {});
    ast::Node* impl = d_impl(accepting.arena, 0U, t_path(accepting.arena, cat),
                             {d_fn(accepting.arena, speak, {d_self_param(accepting.arena)}, u32_type(accepting.arena),
                                   s_block(accepting.arena, {e_return(accepting.arena, e_u32(accepting.arena, kSpeakReturnValue))}))});
    ast::Node* caller = d_fn(accepting.arena, main, {}, u32_type(accepting.arena),
                             s_block(accepting.arena, {s_let(accepting.arena, c, t_path(accepting.arena, cat),
                                                             e_struct_literal(accepting.arena, cat, {})),
                                                       e_return(accepting.arena, e_method(accepting.arena, e_ident(accepting.arena, c), speak, {}))}));
    expect_accept(accepting, *make_module(accepting.arena, {cat_struct, impl, caller}));

    Fixture rejecting;
    ast::Node* caller2 = d_fn(rejecting.arena, main, {}, u32_type(rejecting.arena),
                              s_block(rejecting.arena, {e_return(rejecting.arena, e_method(rejecting.arena, e_u32(rejecting.arena, 1U), speak, {}))}));
    expect_reject(rejecting, *make_module(rejecting.arena, {caller2}), core::DiagId::name_undefined);
}

const tether::test::CheckCase kCheckCases[] = {
    {"explicit_decls_accept", case_explicit_decls_accept},
    {"missing_type_reject", case_missing_type_reject},
    {"missing_return_type_reject", case_missing_return_type_reject},
    {"signed_unsigned_assign_reject", case_signed_unsigned_assign_reject},
    {"alias_transparent_accept", case_alias_transparent_accept},
    {"newtype_distinct_reject", case_newtype_distinct_reject},
    {"tuple_structural_accept", case_tuple_structural_accept},
    {"identical_field_structs_reject", case_identical_field_structs_reject},
    {"missing_generic_args_reject", case_missing_generic_args_reject},
    {"unknown_type_reject", case_unknown_type_reject},
    {"unchecked_generic_bound_reject", case_unchecked_generic_bound_reject},
    {"duplicate_impl_reject", case_duplicate_impl_reject},
    {"mixed_signedness_reject", case_mixed_signedness_reject},
    {"implicit_conversion_reject", case_implicit_conversion_reject},
    {"struct_literal_missing_field_reject", case_struct_literal_missing_field_reject},
    {"struct_literal_unknown_field_reject", case_struct_literal_unknown_field_reject},
    {"match_exhaustive_accept", case_match_exhaustive_accept},
    {"match_non_exhaustive_reject", case_match_non_exhaustive_reject},
    {"wildcard_match_accept", case_wildcard_match_accept},
    {"match_unreachable_arm_reject", case_match_unreachable_arm_reject},
    {"let_pattern_binds_fields", case_let_pattern_binds_fields},
    {"loop_condition_bool", case_loop_condition_bool},
    {"no_inference_enforced", case_no_inference_enforced},
    {"const_decl_check", case_const_decl_check},
    {"static_decl_accept", case_static_decl_accept},
    {"visibility_enforcement", case_visibility_enforcement},
    {"shadowing_reject", case_shadowing_reject},
    {"array_index_and_field_accept", case_array_index_and_field_accept},
    {"generic_fn_call", case_generic_fn_call},
    {"duplicate_decl_reject", case_duplicate_decl_reject},
    {"method_call_self", case_method_call_self},
};

}

// CEP:WHAT: Runs every registered case in table order and prints one pass line per case plus the total.
// CEP:WHY: The suite's evidence contract is the printed pass count, and deterministic table order keeps runs comparable.
// CEP:STATUS: complete
// CEP:FAILURE: a failed assertion inside a case aborts the program before the summary line prints.
// CEP:ASSUMES: kCheckCases lists every case function of this program exactly once.
// CEP:COST: one printf per case.
// CEP:EVIDENCE: the "passed 31 typecheck cases" summary line of this binary.
auto main() -> int {
    for (const tether::test::CheckCase& entry : kCheckCases) {
        entry.run();
        std::printf("pass %s\n", entry.name);
    }
    std::printf("passed %zu typecheck cases\n", sizeof(kCheckCases) / sizeof(kCheckCases[0]));
    return 0;
}
