// CEP:FILE: tests/unit/sema/typecheck_reserved_test.cpp
// CEP:WHAT: Assert-based unit tests for the reserved vocabulary and unsafe authority of the cold sema type checker: the borrow family, copy, checked/wrapping/saturating/overflowing arithmetic, explicit conversion methods, the ? operator, effectful builtins and externs, unsafe blocks, move and drop, fn pointer types, and the instantiation budget.
// CEP:WHY: The builtin callee vocabulary of TTH-015 and the authority rules of TTH-016 (effects, extern registration, unsafe blocks, bounded instantiation) must be pinned by named cases in their own program, separate from the core typing suite of typecheck_test.cpp; both programs build their modules through the shared harness of typecheck_harness.hpp.
// CEP:CLASS: CC
// CEP:STATUS: complete
// CEP:FAILURE: a failed assertion aborts the binary through the standard assert path (-UNDEBUG); no silent substitutions exist.
// CEP:ASSUMES: cases build in-memory AST modules directly through the shared harness and run the real TypeChecker::check pipeline per module; builtin callee ids below kFirstUserNameId come from the reserved vocabulary of names.hpp.
// CEP:COST: microseconds per case; each case owns a fresh fixture arena and sink; the budget case is bounded by k_max_instantiations.
// CEP:EVIDENCE: main() prints one pass line per case and exits zero only when every assertion holds.

#include <cstdint>
#include <cstdio>
#include <string>
#include <vector>

#include "../test_case.hpp"

#include "typecheck_harness.hpp"

namespace {

namespace ast = tether::ast;
namespace core = tether::core;
namespace sema = tether::sema;
namespace builtin = tether::sema::builtin;

using namespace tether::sema_test;

// Pinned literal operands; each constant names the expectation of the case that uses it.
constexpr std::uint32_t kCopyLiteral = 5U;          // u32 operand accepted by copy()
constexpr std::uint32_t kArithReceiverValue = 4U;   // receiver x of the checked-arith methods
constexpr std::uint32_t kArithOperandValue = 5U;    // operand y of the checked-arith methods
constexpr std::uint32_t kTruncIntoSource = 300U;    // u64 literal narrowed into u8 by trunc_into
constexpr std::uint32_t kWidenRejectSource = 3U;    // u8 literal whose trunc_into target is wider
constexpr std::uint32_t kIndirectCallArgument = 4U; // u32 routed through the fn-pointer call
constexpr std::uint32_t kMoveLiteral = 5U;          // u32 literal rejected by move

// --- Cases.

// CEP:ID: TEST-100
// CEP:WHAT: copy() requires a trivially copyable or deriving type; a plain struct is rejected and a u32 passes.
// CEP:WHY: TTH-007 copy semantics: Buffer without the Copy attribute must fail while the primitive checks.
// CEP:STATUS: complete
// CEP:FAILURE: the rejecting fixture aborts unless type_mismatch is observed; the accepting fixture aborts on any diagnostic.
// CEP:ASSUMES: d_struct attaches the kAttrCopy attribute only when asked, so Buffer is non-copy by construction.
// CEP:COST: two fixtures, one per verdict.
// CEP:EVIDENCE: the pass line "copy_non_copy_reject" printed by this program's main.
void case_copy_non_copy_reject() {
    Fixture fx;
    const std::uint32_t main = user_id("main");
    const std::uint32_t buffer = user_id("Buffer");
    const std::uint32_t data = user_id("data");
    const std::uint32_t buf = user_id("buf");
    const std::uint32_t copied = user_id("copied");
    ast::Node* buffer_struct = d_struct(fx.arena, buffer, {{data, u32_type(fx.arena)}});
    ast::Node* main_fn = d_fn(fx.arena, main, {}, t_unit(fx.arena),
                              s_block(fx.arena, {s_let(fx.arena, buf, t_path(fx.arena, buffer),
                                                       e_struct_literal(fx.arena, buffer, {{data, e_u32(fx.arena, 1U)}})),
                                                 s_let(fx.arena, copied, t_path(fx.arena, buffer),
                                                       e_call_named(fx.arena, builtin::kFnCopy, {e_ident(fx.arena, buf)}))}));
    expect_reject(fx, *make_module(fx.arena, {buffer_struct, main_fn}), core::DiagId::type_mismatch);

    Fixture trivial;
    const std::uint32_t y = user_id("y");
    ast::Node* accept_fn = d_fn(trivial.arena, main, {}, t_unit(trivial.arena),
                                s_block(trivial.arena, {s_let(trivial.arena, y, u32_type(trivial.arena),
                                                              e_call_named(trivial.arena, builtin::kFnCopy, {e_u32(trivial.arena, kCopyLiteral)}))}));
    expect_accept(trivial, *make_module(trivial.arena, {accept_fn}));
}

// CEP:ID: TEST-101
// CEP:WHAT: borrow, borrow_mut, reborrow, and reborrow_mut produce reference types and end_borrow closes them.
// CEP:WHY: TTH-015 borrow vocabulary: the shared and mutable builtins must check against ref and ref mut types inside one body.
// CEP:STATUS: complete
// CEP:FAILURE: expect_accept aborts if any builtin call mistypes or end_borrow rejects a live reference.
// CEP:ASSUMES: the binding x is mutable so the mutable borrows are legal.
// CEP:COST: one fixture, four borrows, two ends.
// CEP:EVIDENCE: the pass line "borrow_family_accept" printed by this program's main.
void case_borrow_family_accept() {
    Fixture fx;
    const std::uint32_t main = user_id("main");
    const std::uint32_t x = user_id("x");
    const std::uint32_t shared = user_id("r");
    const std::uint32_t mutable_ref = user_id("m");
    const std::uint32_t shared2 = user_id("r2");
    const std::uint32_t mutable_ref2 = user_id("m2");
    ast::TypeExpr* shared_ref = t_ref(fx.arena, u32_type(fx.arena), false);
    ast::TypeExpr* mutable_ref_type = t_ref(fx.arena, u32_type(fx.arena), true);
    std::vector<ast::Node*> statements{
        s_let(fx.arena, x, u32_type(fx.arena), e_u32(fx.arena, 1U), true),
        s_let(fx.arena, shared, shared_ref, e_call_named(fx.arena, builtin::kFnBorrow, {e_ident(fx.arena, x)})),
        s_let(fx.arena, mutable_ref, mutable_ref_type, e_call_named(fx.arena, builtin::kFnBorrowMut, {e_ident(fx.arena, x)})),
        s_let(fx.arena, shared2, shared_ref, e_call_named(fx.arena, builtin::kFnReborrow, {e_ident(fx.arena, shared)})),
        s_let(fx.arena, mutable_ref2, mutable_ref_type, e_call_named(fx.arena, builtin::kFnReborrowMut, {e_ident(fx.arena, mutable_ref)})),
        e_call_named(fx.arena, builtin::kFnEndBorrow, {e_ident(fx.arena, shared)}),
        e_call_named(fx.arena, builtin::kFnEndBorrow, {e_ident(fx.arena, mutable_ref)}),
    };
    ast::Node* main_fn = d_fn(fx.arena, main, {}, t_unit(fx.arena), s_block(fx.arena, statements));
    expect_accept(fx, *make_module(fx.arena, {main_fn}));
}

// CEP:WHAT: end_borrow consumes a reference, not an owned value.
// CEP:WHY: The end of a borrow must only accept ref-typed arguments, so calling it on the owned u32 must fail with type_mismatch.
// CEP:STATUS: complete
// CEP:FAILURE: expect_reject aborts unless the exact diagnostic id is observed.
// CEP:ASSUMES: x is a plain u32 let, so no reference is live at the call.
// CEP:COST: one fixture and one rejection module.
// CEP:EVIDENCE: the pass line "end_borrow_reject" printed by this program's main.
void case_end_borrow_reject() {
    Fixture fx;
    const std::uint32_t main = user_id("main");
    const std::uint32_t x = user_id("x");
    ast::Node* main_fn = d_fn(fx.arena, main, {}, t_unit(fx.arena),
                              s_block(fx.arena, {s_let(fx.arena, x, u32_type(fx.arena), e_u32(fx.arena, 1U)),
                                                 e_call_named(fx.arena, builtin::kFnEndBorrow, {e_ident(fx.arena, x)})}));
    expect_reject(fx, *make_module(fx.arena, {main_fn}), core::DiagId::type_mismatch);
}

// CEP:ID: TEST-102
// CEP:WHAT: checked_, wrapping_, saturating_, and overflowing_ arithmetic methods typecheck against the operand type.
// CEP:WHY: TTH-007 reserved arithmetic vocabulary: all four prefixes must resolve as u32 methods returning u32.
// CEP:STATUS: complete
// CEP:FAILURE: expect_accept aborts if any method id fails to resolve or the result type differs from u32.
// CEP:ASSUMES: builtin::arith_method_id composes the interned method names the front end would produce.
// CEP:COST: one fixture and four method calls.
// CEP:EVIDENCE: the pass line "checked_wrapping_arith_accept" printed by this program's main.
void case_checked_wrapping_arith_accept() {
    Fixture fx;
    const std::uint32_t main = user_id("main");
    const std::uint32_t x = user_id("x");
    const std::uint32_t y = user_id("y");
    const std::uint32_t z = user_id("z");
    const std::uint32_t w = user_id("w");
    const std::uint32_t checked_add = builtin::arith_method_id(builtin::kArithPrefixChecked, builtin::kArithOpAdd);
    const std::uint32_t wrapping_add = builtin::arith_method_id(builtin::kArithPrefixWrapping, builtin::kArithOpAdd);
    const std::uint32_t saturating_mul = builtin::arith_method_id(builtin::kArithPrefixSaturating, builtin::kArithOpMul);
    const std::uint32_t overflowing_sub = builtin::arith_method_id(builtin::kArithPrefixOverflowing, builtin::kArithOpSub);
    ast::Node* main_fn = d_fn(fx.arena, main, {}, t_unit(fx.arena),
                              s_block(fx.arena, {s_let(fx.arena, x, u32_type(fx.arena), e_u32(fx.arena, kArithReceiverValue)),
                                                 s_let(fx.arena, y, u32_type(fx.arena), e_u32(fx.arena, kArithOperandValue)),
                                                 s_let(fx.arena, z, u32_type(fx.arena), e_method(fx.arena, e_ident(fx.arena, x), checked_add, {e_ident(fx.arena, y)})),
                                                 s_let(fx.arena, w, u32_type(fx.arena), e_method(fx.arena, e_ident(fx.arena, x), wrapping_add, {e_ident(fx.arena, y)})),
                                                 s_let(fx.arena, user_id("s"), u32_type(fx.arena), e_method(fx.arena, e_ident(fx.arena, x), saturating_mul, {e_ident(fx.arena, y)})),
                                                 s_let(fx.arena, user_id("o"), u32_type(fx.arena), e_method(fx.arena, e_ident(fx.arena, y), overflowing_sub, {e_ident(fx.arena, x)}))}));
    expect_accept(fx, *make_module(fx.arena, {main_fn}));
}

// CEP:ID: TEST-103
// CEP:WHAT: trunc_into narrows, from widens, and try_from returns the (value, bool) pair, while widening through trunc_into is rejected.
// CEP:WHY: TTH-007 explicit conversions: only the legal source and target combinations may check, so u64 to u8 through trunc_into passes and u8 to u64 fails.
// CEP:STATUS: complete
// CEP:FAILURE: the accepting fixture aborts on any diagnostic; the rejecting fixture aborts unless type_mismatch is observed.
// CEP:ASSUMES: e_conversion attaches the target type as the explicit generic argument of the method call.
// CEP:COST: two fixtures, one per verdict.
// CEP:EVIDENCE: the pass line "conversion_method_typing" printed by this program's main.
void case_conversion_method_typing() {
    const std::uint32_t main = user_id("main");
    const std::uint32_t big = user_id("big");
    const std::uint32_t small = user_id("small");
    const std::uint32_t narrowed = user_id("narrowed");
    const std::uint32_t widened = user_id("widened");
    const std::uint32_t checked = user_id("checked");

    Fixture accepting;
    std::vector<ast::Node*> statements{
        s_let(accepting.arena, big, u64_type(accepting.arena), e_u64(accepting.arena, kTruncIntoSource)),
        s_let(accepting.arena, small, u8_type(accepting.arena),
              e_conversion(accepting.arena, e_ident(accepting.arena, big), builtin::kMethodTruncInto, u8_type(accepting.arena))),
        s_let(accepting.arena, widened, u64_type(accepting.arena),
              e_conversion(accepting.arena, e_ident(accepting.arena, small), builtin::kMethodFrom, u64_type(accepting.arena))),
        s_let(accepting.arena, checked, t_tuple(accepting.arena, {u8_type(accepting.arena), t_path(accepting.arena, builtin::kTypeBool)}),
              e_conversion(accepting.arena, e_ident(accepting.arena, big), builtin::kMethodTryFrom, u8_type(accepting.arena))),
    };
    ast::Node* accept_fn = d_fn(accepting.arena, main, {}, t_unit(accepting.arena), s_block(accepting.arena, statements));
    expect_accept(accepting, *make_module(accepting.arena, {accept_fn}));

    Fixture rejecting;
    ast::Node* reject_fn = d_fn(rejecting.arena, main, {}, t_unit(rejecting.arena),
                                s_block(rejecting.arena, {s_let(rejecting.arena, big, u8_type(rejecting.arena), e_u8(rejecting.arena, kWidenRejectSource)),
                                                          s_let(rejecting.arena, narrowed, u64_type(rejecting.arena),
                                                                e_conversion(rejecting.arena, e_ident(rejecting.arena, big), builtin::kMethodTruncInto, u64_type(rejecting.arena)))}));
    expect_reject(rejecting, *make_module(rejecting.arena, {reject_fn}), core::DiagId::type_mismatch);
}

// CEP:ID: TEST-104
// CEP:WHAT: The ? operator unwraps user-declared Result-shaped enums and rejects every other operand.
// CEP:WHY: TTH-015 reserved operator: Result<T, E> with Ok and Err variants must propagate through panic effects, while a bare u32 operand must fail.
// CEP:STATUS: complete
// CEP:FAILURE: the accepting fixture aborts on any diagnostic; the rejecting fixture aborts unless type_mismatch is observed.
// CEP:ASSUMES: make_ok returns Result<u32, Fail> and both accepting callers declare the panic effect.
// CEP:COST: two fixtures and one generic enum each.
// CEP:EVIDENCE: the pass line "question_operator" printed by this program's main.
void case_question_operator() {
    const std::uint32_t main = user_id("main");
    const std::uint32_t result = user_id("Result");
    const std::uint32_t fail = user_id("Fail");
    const std::uint32_t ok = user_id("Ok");
    const std::uint32_t err = user_id("Err");
    const std::uint32_t boom = user_id("Boom");
    const std::uint32_t t = user_id("T");
    const std::uint32_t e = user_id("E");
    const std::uint32_t make_ok = user_id("make_ok");
    const std::uint32_t r = user_id("r");
    const std::uint32_t v = user_id("v");
    const std::uint32_t panic_effects = sema::effect_bit(sema::Effect::panic);

    Fixture accepting;
    ast::Node* fail_enum = d_enum(accepting.arena, fail, {d_variant(accepting.arena, boom, {})});
    ast::Node* result_enum = d_enum(accepting.arena, result,
                                    {d_variant(accepting.arena, ok, {t_path(accepting.arena, t)}),
                                     d_variant(accepting.arena, err, {t_path(accepting.arena, e)})},
                                    {d_generic(accepting.arena, t), d_generic(accepting.arena, e)});
    ast::Node* make_ok_fn = d_fn(accepting.arena, make_ok, {},
                                 t_generic(accepting.arena, result, {u32_type(accepting.arena), t_path(accepting.arena, fail)}),
                                 s_block(accepting.arena, {e_return(accepting.arena, e_call_named(accepting.arena, builtin::kFnPanic, {}))}),
                                 panic_effects);
    ast::Node* main_fn = d_fn(accepting.arena, main, {}, u32_type(accepting.arena),
                              s_block(accepting.arena, {s_let(accepting.arena, r,
                                                              t_generic(accepting.arena, result, {u32_type(accepting.arena), t_path(accepting.arena, fail)}),
                                                              e_call_named(accepting.arena, make_ok, {})),
                                                        s_let(accepting.arena, v, u32_type(accepting.arena), e_question(accepting.arena, e_ident(accepting.arena, r))),
                                                        e_return(accepting.arena, e_ident(accepting.arena, v))}),
                              panic_effects);
    expect_accept(accepting, *make_module(accepting.arena, {fail_enum, result_enum, make_ok_fn, main_fn}));

    Fixture rejecting;
    ast::Node* reject_fn = d_fn(rejecting.arena, main, {}, t_unit(rejecting.arena),
                                s_block(rejecting.arena, {s_let(rejecting.arena, v, u32_type(rejecting.arena),
                                                                e_question(rejecting.arena, e_u32(rejecting.arena, 1U)))}));
    expect_reject(rejecting, *make_module(rejecting.arena, {reject_fn}), core::DiagId::type_mismatch);
}

// CEP:ID: TEST-105
// CEP:WHAT: Calling an io-effect callee from an effects-free caller is rejected, and declaring io on the caller accepts it.
// CEP:WHY: TTH-016 effect discipline: the callee mask must be a subset of the caller mask or effect_missing fires.
// CEP:STATUS: complete
// CEP:FAILURE: the rejecting fixture aborts unless effect_missing is observed; the accepting fixture aborts on any diagnostic.
// CEP:ASSUMES: sema::effect_bit builds the io mask exactly as the parser would.
// CEP:COST: two fixtures, one per verdict.
// CEP:EVIDENCE: the pass line "effect_missing_reject" printed by this program's main.
void case_effect_missing_reject() {
    const std::uint32_t main = user_id("main");
    const std::uint32_t logger = user_id("logger");
    const std::uint32_t io_effects = sema::effect_bit(sema::Effect::io);

    Fixture rejecting;
    ast::Node* logger_fn = d_fn(rejecting.arena, logger, {}, t_unit(rejecting.arena),
                                s_block(rejecting.arena, {}), io_effects);
    ast::Node* caller = d_fn(rejecting.arena, main, {}, t_unit(rejecting.arena),
                             s_block(rejecting.arena, {e_call_named(rejecting.arena, logger, {})}));
    expect_reject(rejecting, *make_module(rejecting.arena, {logger_fn, caller}), core::DiagId::effect_missing);

    Fixture accepting;
    ast::Node* logger_fn2 = d_fn(accepting.arena, logger, {}, t_unit(accepting.arena),
                                 s_block(accepting.arena, {}), io_effects);
    ast::Node* caller2 = d_fn(accepting.arena, main, {}, t_unit(accepting.arena),
                              s_block(accepting.arena, {e_call_named(accepting.arena, logger, {})}), io_effects);
    expect_accept(accepting, *make_module(accepting.arena, {logger_fn2, caller2}));
}

// CEP:ID: TEST-106
// CEP:WHAT: panic and abort demand the panic effect, and a declared caller propagates it to its own callers.
// CEP:WHY: TTH-016: the reserved abort builtin must fail inside an effects-free function while the declared chain passes.
// CEP:STATUS: complete
// CEP:FAILURE: the accepting fixture aborts on any diagnostic; the rejecting fixture aborts unless effect_missing is observed.
// CEP:ASSUMES: both callers in the accepting fixture declare the panic effect bit.
// CEP:COST: two fixtures, one per verdict.
// CEP:EVIDENCE: the pass line "panic_effect_propagation" printed by this program's main.
void case_panic_effect_propagation() {
    const std::uint32_t main = user_id("main");
    const std::uint32_t risky = user_id("risky");
    const std::uint32_t panic_effects = sema::effect_bit(sema::Effect::panic);

    Fixture accepting;
    ast::Node* risky_fn = d_fn(accepting.arena, risky, {}, t_unit(accepting.arena),
                               s_block(accepting.arena, {e_call_named(accepting.arena, builtin::kFnPanic, {})}), panic_effects);
    ast::Node* caller = d_fn(accepting.arena, main, {}, t_unit(accepting.arena),
                             s_block(accepting.arena, {e_call_named(accepting.arena, risky, {})}), panic_effects);
    expect_accept(accepting, *make_module(accepting.arena, {risky_fn, caller}));

    Fixture rejecting;
    ast::Node* quiet_fn = d_fn(rejecting.arena, risky, {}, t_unit(rejecting.arena),
                               s_block(rejecting.arena, {e_call_named(rejecting.arena, builtin::kFnAbort, {})}));
    expect_reject(rejecting, *make_module(rejecting.arena, {quiet_fn}), core::DiagId::effect_missing);
}

// CEP:ID: TEST-107
// CEP:WHAT: An extern function needs a declared effect, and callers must carry that effect to reach it.
// CEP:WHY: TTH-016 extern contract: a bare extern must be rejected at registration and an io extern must be callable only under io.
// CEP:STATUS: complete
// CEP:FAILURE: each rejecting fixture aborts unless effect_missing is observed; the accepting fixture aborts on any diagnostic.
// CEP:ASSUMES: d_mod with a null name models the extern block and d_fn marks the function extern with a null body.
// CEP:COST: three fixtures, one per verdict.
// CEP:EVIDENCE: the pass line "extern_effects" printed by this program's main.
void case_extern_effects() {
    const std::uint32_t main = user_id("main");
    const std::uint32_t write_log = user_id("write_log");
    const std::uint32_t missing_effects = user_id("missing_effects");
    const std::uint32_t io_effects = sema::effect_bit(sema::Effect::io);

    Fixture rejecting;
    ast::Node* extern_block = d_mod(rejecting.arena, 0U,
                                    {d_fn(rejecting.arena, write_log, {d_param(rejecting.arena, user_id("p"), t_path(rejecting.arena, builtin::kTypeRawPtr))},
                                          t_unit(rejecting.arena), nullptr, io_effects, true)});
    ast::Node* caller = d_fn(rejecting.arena, main, {}, t_unit(rejecting.arena),
                             s_block(rejecting.arena, {e_call_named(rejecting.arena, write_log, {e_null(rejecting.arena)})}));
    expect_reject(rejecting, *make_module(rejecting.arena, {extern_block, caller}), core::DiagId::effect_missing);

    Fixture no_effects;
    ast::Node* bare_extern = d_mod(no_effects.arena, 0U,
                                   {d_fn(no_effects.arena, missing_effects, {}, t_unit(no_effects.arena), nullptr, 0U, true)});
    expect_reject(no_effects, *make_module(no_effects.arena, {bare_extern}), core::DiagId::effect_missing);

    Fixture accepting;
    ast::Node* extern_block2 = d_mod(accepting.arena, 0U,
                                     {d_fn(accepting.arena, write_log, {d_param(accepting.arena, user_id("p"), t_path(accepting.arena, builtin::kTypeRawPtr))},
                                           t_unit(accepting.arena), nullptr, io_effects, true)});
    ast::Node* caller2 = d_fn(accepting.arena, main, {}, t_unit(accepting.arena),
                              s_block(accepting.arena, {e_call_named(accepting.arena, write_log, {e_null(accepting.arena)})}), io_effects);
    expect_accept(accepting, *make_module(accepting.arena, {extern_block2, caller2}));
}

// CEP:ID: TEST-108
// CEP:WHAT: Raw-pointer dereference is legal only inside an unsafe block.
// CEP:WHY: TTH-016 unsafe authority: the guarded dereference must check while the bare dereference must fail with unsafe_outside_block.
// CEP:STATUS: complete
// CEP:FAILURE: the accepting fixture aborts on any diagnostic; the rejecting fixture aborts unless unsafe_outside_block is observed.
// CEP:ASSUMES: the raw pointer type is RawPtr<u8> built through the generic type expression.
// CEP:COST: two fixtures, one per verdict.
// CEP:EVIDENCE: the pass line "unsafe_block_authority" printed by this program's main.
void case_unsafe_block_authority() {
    const std::uint32_t main = user_id("main");
    const std::uint32_t p = user_id("p");

    Fixture accepting;
    ast::TypeExpr* raw_u8 = t_generic(accepting.arena, builtin::kTypeRawPtr, {u8_type(accepting.arena)});
    ast::Block* guarded = s_block(accepting.arena, {e_unary(accepting.arena, ast::UnaryOp::deref, e_ident(accepting.arena, p))});
    ast::Node* accept_fn = d_fn(accepting.arena, main, {}, t_unit(accepting.arena),
                                s_block(accepting.arena, {s_let(accepting.arena, p, raw_u8, e_null(accepting.arena)),
                                                          e_unsafe_block(accepting.arena, guarded)}));
    expect_accept(accepting, *make_module(accepting.arena, {accept_fn}));

    Fixture rejecting;
    ast::TypeExpr* raw_u8_2 = t_generic(rejecting.arena, builtin::kTypeRawPtr, {u8_type(rejecting.arena)});
    ast::Node* reject_fn = d_fn(rejecting.arena, main, {}, t_unit(rejecting.arena),
                                s_block(rejecting.arena, {s_let(rejecting.arena, p, raw_u8_2, e_null(rejecting.arena)),
                                                          e_unary(rejecting.arena, ast::UnaryOp::deref, e_ident(rejecting.arena, p))}));
    expect_reject(rejecting, *make_module(rejecting.arena, {reject_fn}), core::DiagId::unsafe_outside_block);
}

// CEP:ID: TEST-109
// CEP:WHAT: Exceeding the instantiation budget emits the capacity diagnostic.
// CEP:WHY: TTH-016 bounded checking: k_max_instantiations plus one distinct Box<[u8; n]> instantiations must trip driver_capacity_exceeded.
// CEP:STATUS: complete
// CEP:FAILURE: expect_reject aborts unless the capacity diagnostic is observed.
// CEP:ASSUMES: the budget fixture reserves the larger arena so the case finishes building before the limit fires.
// CEP:COST: one over-budget module bounded by kBudgetLetCount.
// CEP:EVIDENCE: the pass line "instantiation_budget_fires" printed by this program's main.
void case_instantiation_budget_fires() {
    Fixture fx(kBudgetArenaBytes);
    const std::uint32_t main = user_id("main");
    const std::uint32_t box = user_id("Box");
    const std::uint32_t t = user_id("T");
    const std::uint32_t inner = user_id("v");
    const std::uint32_t u8_id = builtin::kTypeU8;
    ast::Node* box_struct = d_struct(fx.arena, box, {{inner, t_path(fx.arena, t)}});
    static_cast<ast::StructDecl*>(box_struct)->generics = pointer_array(fx.arena, std::vector<ast::GenericParam*>{d_generic(fx.arena, t)});
    static_cast<ast::StructDecl*>(box_struct)->generic_count = 1U;
    std::vector<ast::Node*> statements{};
    for (std::uint32_t index = 0U; index < kBudgetLetCount; index += 1U) {
        const std::string spelling = "slot" + std::to_string(index);
        ast::TypeExpr* boxed = t_generic(fx.arena, box, {t_array(fx.arena, t_path(fx.arena, u8_id), index + 1U)});
        statements.push_back(s_let(fx.arena, user_id(spelling), boxed, nullptr));
    }
    ast::Node* main_fn = d_fn(fx.arena, main, {}, t_unit(fx.arena), s_block(fx.arena, statements));
    expect_reject(fx, *make_module(fx.arena, {box_struct, main_fn}), core::DiagId::driver_capacity_exceeded);
}

// CEP:ID: TEST-110
// CEP:WHAT: Fn pointer types carry a full signature and fn values call through them.
// CEP:WHY: TTH-003 fn types: inc must coerce to fn(u32) -> u32 at the apply call site and the indirect call must typecheck.
// CEP:STATUS: complete
// CEP:FAILURE: expect_accept aborts if the coercion or the indirect call fails to check.
// CEP:ASSUMES: t_fn assembles the fn-ptr type expression with its parameter list.
// CEP:COST: three functions and one fixture.
// CEP:EVIDENCE: the pass line "fn_ptr_type_and_call" printed by this program's main.
void case_fn_ptr_type_and_call() {
    Fixture fx;
    const std::uint32_t main = user_id("main");
    const std::uint32_t inc = user_id("inc");
    const std::uint32_t apply = user_id("apply");
    const std::uint32_t f = user_id("f");
    const std::uint32_t v = user_id("v");
    const std::uint32_t x = user_id("x");
    ast::Node* inc_fn = d_fn(fx.arena, inc, {d_param(fx.arena, x, u32_type(fx.arena))}, u32_type(fx.arena),
                             s_block(fx.arena, {e_return(fx.arena, e_binary(fx.arena, ast::BinaryOp::add, e_ident(fx.arena, x), e_u32(fx.arena, 1U)))}));
    ast::Node* apply_fn = d_fn(fx.arena, apply,
                               {d_param(fx.arena, f, t_fn(fx.arena, u32_type(fx.arena), {u32_type(fx.arena)})),
                                d_param(fx.arena, v, u32_type(fx.arena))},
                               u32_type(fx.arena),
                               s_block(fx.arena, {e_return(fx.arena, e_call(fx.arena, e_ident(fx.arena, f), {e_ident(fx.arena, v)}))}));
    ast::Node* main_fn = d_fn(fx.arena, main, {}, u32_type(fx.arena),
                              s_block(fx.arena, {e_return(fx.arena, e_call_named(fx.arena, apply, {e_ident(fx.arena, inc), e_u32(fx.arena, kIndirectCallArgument)}))}));
    expect_accept(fx, *make_module(fx.arena, {inc_fn, apply_fn, main_fn}));
}

// CEP:ID: TEST-111
// CEP:WHAT: move takes a place and drop discharges the moved value explicitly, while moving a literal is rejected.
// CEP:WHY: TTH-015 reserved move and drop vocabulary: the owned buffer must move into c and then into drop, and move of a u32 literal must fail.
// CEP:STATUS: complete
// CEP:FAILURE: the accepting fixture aborts on any diagnostic; the rejecting fixture aborts unless type_mismatch is observed.
// CEP:ASSUMES: the buffer struct has a u32 field so it is a non-trivial value worth moving.
// CEP:COST: two fixtures, one per verdict.
// CEP:EVIDENCE: the pass line "move_and_drop" printed by this program's main.
void case_move_and_drop() {
    const std::uint32_t main = user_id("main");
    const std::uint32_t buffer = user_id("Buffer");
    const std::uint32_t data = user_id("data");
    const std::uint32_t b = user_id("b");
    const std::uint32_t c = user_id("c");

    Fixture accepting;
    ast::Node* buffer_struct = d_struct(accepting.arena, buffer, {{data, u32_type(accepting.arena)}});
    ast::Node* accept_fn = d_fn(accepting.arena, main, {}, t_unit(accepting.arena),
                                s_block(accepting.arena, {s_let(accepting.arena, b, t_path(accepting.arena, buffer),
                                                                e_struct_literal(accepting.arena, buffer, {{data, e_u32(accepting.arena, 1U)}})),
                                                          s_let(accepting.arena, c, t_path(accepting.arena, buffer),
                                                                e_unary(accepting.arena, ast::UnaryOp::move_, e_ident(accepting.arena, b))),
                                                          e_call_named(accepting.arena, builtin::kFnDrop, {e_unary(accepting.arena, ast::UnaryOp::move_, e_ident(accepting.arena, c))})}));
    expect_accept(accepting, *make_module(accepting.arena, {buffer_struct, accept_fn}));

    Fixture rejecting;
    ast::Node* reject_fn = d_fn(rejecting.arena, main, {}, t_unit(rejecting.arena),
                                s_block(rejecting.arena, {s_let(rejecting.arena, c, u32_type(rejecting.arena),
                                                                e_unary(rejecting.arena, ast::UnaryOp::move_, e_u32(rejecting.arena, kMoveLiteral)))}));
    expect_reject(rejecting, *make_module(rejecting.arena, {reject_fn}), core::DiagId::type_mismatch);
}

const tether::test::CheckCase kCheckCases[] = {
    {"copy_non_copy_reject", case_copy_non_copy_reject},
    {"borrow_family_accept", case_borrow_family_accept},
    {"end_borrow_reject", case_end_borrow_reject},
    {"checked_wrapping_arith_accept", case_checked_wrapping_arith_accept},
    {"conversion_method_typing", case_conversion_method_typing},
    {"question_operator", case_question_operator},
    {"effect_missing_reject", case_effect_missing_reject},
    {"panic_effect_propagation", case_panic_effect_propagation},
    {"extern_effects", case_extern_effects},
    {"unsafe_block_authority", case_unsafe_block_authority},
    {"instantiation_budget_fires", case_instantiation_budget_fires},
    {"fn_ptr_type_and_call", case_fn_ptr_type_and_call},
    {"move_and_drop", case_move_and_drop},
};

}

// CEP:WHAT: Runs every registered reserved-vocabulary case in table order and prints one pass line per case plus the total.
// CEP:WHY: The program's evidence contract is the printed pass count, and deterministic table order keeps runs comparable.
// CEP:STATUS: complete
// CEP:FAILURE: a failed assertion inside a case aborts the program before the summary line prints.
// CEP:ASSUMES: kCheckCases lists every case function of this program exactly once.
// CEP:COST: one printf per case.
// CEP:EVIDENCE: the "passed 13 typecheck reserved cases" summary line of this binary.
auto main() -> int {
    for (const tether::test::CheckCase& entry : kCheckCases) {
        entry.run();
        std::printf("pass %s\n", entry.name);
    }
    std::printf("passed %zu typecheck reserved cases\n", sizeof(kCheckCases) / sizeof(kCheckCases[0]));
    return 0;
}
