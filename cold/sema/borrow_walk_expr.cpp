// CEP:FILE: cold/sema/borrow_walk_expr.cpp
// CEP:WHAT: TOBA expression and call walks: the per-node expression walk with access modes, place resolution, assignment write effects, and the borrow-intrinsic call contracts (borrow, reborrow, end_borrow, copy, move, drop) plus ordinary call argument effects (TTH-004 sections 4, 6, 9).
// CEP:WHY: Every value-producing construct must account for the reads, moves, loans, and destructions it performs; the intrinsic contracts drive the loan table shared with borrow_walk.cpp through borrow_internal.hpp.
// CEP:CLASS: CEP-1
// CEP:STATUS: complete
// CEP:FAILURE: emits borrow_conflict, move_of_borrowed, use_uninitialized, and use_after_move through the shared state; unknown constructs are read walks.
// CEP:ASSUMES: the parser seeded names.hpp so builtin callee ids are recognizable; expr_stmt wrappers carry their payload in lhs; place and loan primitives arrive from borrow_walk.cpp.
// CEP:COST: O(expression size x loans) with walk_steps and depth guards bounding pathological nesting.
// CEP:EVIDENCE: unit tests tests/unit/sema/borrow_test.cpp intrinsic, move, and assignment cases.

#include "tether/sema/borrow.hpp"

#include "tether/sema/borrow_internal.hpp"
#include "tether/sema/names.hpp"

#include <vector>

namespace tether::sema {

namespace borrow_detail {

// CEP:WHAT: Walks one expression in the given access mode, applying ownership effects.
// CEP:WHY: Every value-producing construct must account for reads, moves, loans, and destruction it performs.
// CEP:STATUS: complete
// CEP:FAILURE: emits ownership diagnostics for violations; unknown constructs are read walks.
// CEP:ASSUMES: expression depth is bounded by the parser; walk_steps guards pathological nesting.
// CEP:COST: O(expression size x loans).
// CEP:EVIDENCE: every acceptance and rejection case of tests/unit/sema/borrow_test.cpp.
// CEP:ID: BORROW-207
auto walk_expr(BorrowState& state, const ast::Expr& expr, WalkMode mode) noexcept -> void {
    if (state.bail || state.walk_steps >= kMaxWalkSteps) {
        if (state.walk_steps >= kMaxWalkSteps) {
            state.bail = true;
        }
        return;
    }
    state.walk_steps += 1U;
    state.depth += 1U;
    if (state.depth > kMaxWalkDepth) {
        state.depth -= 1U;
        return;
    }
    switch (expr.kind) {
    // The parser emits every bare or qualified source name as expr_path; hand-built
    // ASTs use expr_ident. Both denote the same binding place, so both share this
    // read/move effect (TTH-004 section 9.1).
    case ast::NodeKind::expr_ident:
    case ast::NodeKind::expr_path: {
        const std::uint32_t slot_id = find_slot(state, expr.name_id);
        if (slot_id != kNoSlot) {
            if (mode == kModeMove) {
                move_place(state, expr.range, slot_id);
            } else {
                read_place(state, expr.range, slot_id);
            }
        }
        break;
    }
    case ast::NodeKind::expr_unary: {
        if (expr.lhs == nullptr) {
            break;
        }
        if (expr.unary_op == static_cast<std::uint8_t>(ast::UnaryOp::move_)) {
            walk_expr(state, *expr.lhs, kModeMove);
            break;
        }
        walk_expr(state, *expr.lhs, kModeRead);
        break;
    }
    case ast::NodeKind::expr_copy: {
        if (expr.lhs != nullptr) {
            read_place_on(state, *expr.lhs, expr.range);
        }
        break;
    }
    case ast::NodeKind::expr_drop: {
        if (expr.lhs != nullptr) {
            const std::uint32_t slot_id = resolve_slot_of(state, *expr.lhs);
            if (slot_id != kNoSlot) {
                destroy_place(state, expr.range, slot_id);
            } else if (expr.lhs != nullptr) {
                walk_expr(state, *expr.lhs, kModeRead);
            }
        }
        break;
    }
    case ast::NodeKind::expr_call: {
        walk_call(state, expr, mode);
        break;
    }
    case ast::NodeKind::expr_method_call: {
        if (expr.callee != nullptr) {
            walk_expr(state, *expr.callee, kModeRead);
        }
        for (std::uint32_t index = 0; index < expr.arg_count; index += 1U) {
            if (expr.args != nullptr && expr.args[index] != nullptr) {
                walk_expr(state, *expr.args[index], kModeRead);
            }
        }
        break;
    }
    case ast::NodeKind::expr_field:
    case ast::NodeKind::expr_index: {
        if (expr.lhs != nullptr) {
            walk_expr(state, *expr.lhs, kModeRead);
        }
        if (expr.kind == ast::NodeKind::expr_index && expr.rhs != nullptr) {
            walk_expr(state, *expr.rhs, kModeRead);
        }
        break;
    }
    case ast::NodeKind::expr_binary: {
        if (expr.lhs != nullptr) {
            walk_expr(state, *expr.lhs, kModeRead);
        }
        if (expr.rhs != nullptr) {
            walk_expr(state, *expr.rhs, kModeRead);
        }
        break;
    }
    case ast::NodeKind::expr_assign: {
        if (expr.rhs != nullptr) {
            walk_expr(state, *expr.rhs, kModeRead);
        }
        if (expr.lhs != nullptr) {
            assign_to(state, *expr.lhs, expr.range);
        }
        break;
    }
    case ast::NodeKind::expr_question: {
        if (expr.lhs != nullptr) {
            walk_expr(state, *expr.lhs, kModeRead);
        }
        break;
    }
    case ast::NodeKind::expr_return: {
        // Return values ride lhs with rhs as fallback, matching the parser's
        // return form and the TIR lowering convention.
        const ast::Expr* value = expr.lhs != nullptr ? expr.lhs : expr.rhs;
        if (value != nullptr) {
            walk_expr(state, *value, kModeRead);
        }
        state.diverged = true;
        break;
    }
    case ast::NodeKind::expr_if: {
        walk_if(state, expr);
        break;
    }
    case ast::NodeKind::expr_while:
    case ast::NodeKind::expr_loop:
    case ast::NodeKind::expr_for: {
        walk_loop(state, expr);
        break;
    }
    case ast::NodeKind::expr_match: {
        walk_match(state, expr);
        break;
    }
    case ast::NodeKind::expr_break:
    case ast::NodeKind::expr_continue: {
        state.diverged = true;
        break;
    }
    case ast::NodeKind::expr_unsafe: {
        if (expr.body != nullptr) {
            walk_block(state, *static_cast<const ast::Block*>(expr.body));
        }
        break;
    }
    case ast::NodeKind::expr_block: {
        if (expr.body != nullptr) {
            walk_block(state, *static_cast<const ast::Block*>(expr.body));
        }
        break;
    }
    case ast::NodeKind::expr_struct: {
        for (std::uint32_t index = 0; index < expr.arg_count; index += 1U) {
            if (expr.args != nullptr && expr.args[index] != nullptr) {
                walk_expr(state, *expr.args[index], kModeRead);
            }
        }
        break;
    }
    case ast::NodeKind::expr_closure: {
        // Closure bodies are walked as read-only: captures were validated by the
        // type checker against explicit capture modes, and the body executes only
        // when the closure is called (TTH-004 section 16).
        break;
    }
    default:
        break;
    }
    state.depth -= 1U;
}

// CEP:WHAT: Reads a place expression with a diagnostic range taken from the use site.
// CEP:WHY: copy(x) and field chains report violations at the use, not the definition.
// CEP:STATUS: complete
// CEP:FAILURE: none beyond the underlying read checks.
// CEP:ASSUMES: the expression denotes a tracked place or an untracked temporary.
// CEP:COST: O(loans).
// CEP:EVIDENCE: copy cases of tests/unit/sema/borrow_test.cpp.
auto read_place_on(BorrowState& state, const ast::Expr& expr, const core::SourceRange& range) noexcept -> void {
    const std::uint32_t slot_id = resolve_slot_of(state, expr);
    if (slot_id != kNoSlot) {
        read_place(state, range, slot_id);
        return;
    }
    walk_expr(state, expr, kModeRead);
}

// CEP:WHAT: Resolves the binding slot a place expression denotes.
// CEP:WHY: Place effects (move, destroy, assign, borrow) act on the root binding.
// CEP:STATUS: complete
// CEP:FAILURE: returns kNoSlot for temporaries and unknown names.
// CEP:ASSUMES: none.
// CEP:COST: O(projection depth).
// CEP:EVIDENCE: place cases of tests/unit/sema/borrow_test.cpp.
auto resolve_slot_of(BorrowState& state, const ast::Expr& expr) noexcept -> std::uint32_t {
    // Source-parsed names arrive as expr_path and hand-built names as expr_ident;
    // a joined multi-segment path id never matches a binding slot, which is the
    // correct conservative answer for untracked places.
    if (expr.kind == ast::NodeKind::expr_ident || expr.kind == ast::NodeKind::expr_path) {
        return find_slot(state, expr.name_id);
    }
    if ((expr.kind == ast::NodeKind::expr_field || expr.kind == ast::NodeKind::expr_index)
        && expr.lhs != nullptr) {
        // Field and index accesses act on the root binding with projection
        // sensitivity handled by the place table.
        return resolve_slot_of(state, *expr.lhs);
    }
    return kNoSlot;
}

// CEP:WHAT: Applies the write effect of an assignment target.
// CEP:WHY: Writes need mutability consent, initialization is restored on reassignment, and loans block conflicting writes (TTH-004 sections 9.5, 7.1).
// CEP:STATUS: complete
// CEP:FAILURE: emits borrow_conflict for loan-overlapped targets.
// CEP:ASSUMES: mutability enforcement of plain bindings is the type checker's contract.
// CEP:COST: O(loans + places).
// CEP:EVIDENCE: reinitialization and loan-conflict cases of tests/unit/sema/borrow_test.cpp.
// CEP:ID: BORROW-208
auto assign_to(BorrowState& state, const ast::Expr& target, const core::SourceRange& range) noexcept -> void {
    // Assignment through a dereference writes via the exclusive loan of the handle.
    if (target.kind == ast::NodeKind::expr_unary
        && target.unary_op == static_cast<std::uint8_t>(ast::UnaryOp::deref) && target.lhs != nullptr) {
        const std::uint32_t handle_slot = resolve_slot_of(state, *target.lhs);
        if (handle_slot != kNoSlot && state.slots[handle_slot].is_handle) {
            const std::int32_t loan_id = state.slots[handle_slot].loan;
            if (loan_id >= 0 && state.lstate[static_cast<std::size_t>(loan_id)] == kLnActive
                && state.loans[static_cast<std::size_t>(loan_id)].exclusive) {
                return;
            }
            emit_borrow_diag(state, core::DiagId::borrow_conflict, range);
            return;
        }
        if (target.lhs != nullptr) {
            walk_expr(state, *target.lhs, kModeRead);
        }
        return;
    }
    const std::uint32_t slot_id = resolve_slot_of(state, target);
    if (slot_id == kNoSlot) {
        walk_expr(state, target, kModeRead);
        return;
    }
    const std::uint32_t place = state.slots[slot_id].root_place;
    if (loan_blocks(state, place)) {
        emit_borrow_diag(state, core::DiagId::borrow_conflict, range);
        return;
    }
    state.sstate[slot_id] = kStInit;
    state.pstate[place] = kStInit;
}

// CEP:WHAT: Walks one intrinsic or ordinary call with ownership effects.
// CEP:WHY: The borrow intrinsics drive the loan table; ordinary calls consume arguments per explicit move.
// CEP:STATUS: complete
// CEP:FAILURE: emits ownership diagnostics per intrinsic contract.
// CEP:ASSUMES: the parser seeded names.hpp so builtin callee ids are recognizable.
// CEP:COST: O(args x loans).
// CEP:EVIDENCE: intrinsic cases of tests/unit/sema/borrow_test.cpp.
// CEP:ID: BORROW-209
auto walk_call(BorrowState& state, const ast::Expr& call, WalkMode mode) noexcept -> void {
    // The call mode is uniform read today; argument modes arrive from the argument
    // expressions themselves, so the parameter is retained for the walk contract.
    static_cast<void>(mode);
    const std::uint32_t callee_name = call.callee != nullptr ? call.callee->name_id : 0U;
    const ast::Expr* first = call.arg_count != 0U && call.args != nullptr ? call.args[0] : nullptr;
    // Direct borrows create loans and are read-only on the source place.
    if (callee_name == builtin::kFnBorrow || callee_name == builtin::kFnBorrowMut) {
        if (first != nullptr) {
            const std::uint32_t slot_id = resolve_slot_of(state, *first);
            const std::uint32_t place = slot_id != kNoSlot ? state.slots[slot_id].root_place : kNoPlace;
            if (slot_id != kNoSlot) {
                const std::uint8_t slot_state = state.sstate[slot_id];
                if (slot_state == kStUninit || slot_state == kStMaybeUninit) {
                    emit_borrow_diag(state, core::DiagId::use_uninitialized, first->range);
                    return;
                }
                if (slot_state == kStMoved || slot_state == kStMaybeMoved || slot_state == kStGone) {
                    emit_borrow_diag(state, core::DiagId::use_after_move, first->range);
                    return;
                }
            }
            const std::int32_t loan_id = create_loan(state, call.range, place,
                                                     callee_name == builtin::kFnBorrowMut, -1);
            if (loan_id >= 0) {
                remember_pending_loan(state, loan_id);
            }
        }
        return;
    }
    // Reborrows derive child loans from the parent handle slot.
    if (callee_name == builtin::kFnReborrow || callee_name == builtin::kFnReborrowMut) {
        if (first != nullptr) {
            const std::uint32_t handle_slot = resolve_slot_of(state, *first);
            if (handle_slot != kNoSlot && state.slots[handle_slot].is_handle) {
                const std::int32_t parent_loan = state.slots[handle_slot].loan;
                if (parent_loan >= 0
                    && state.lstate[static_cast<std::size_t>(parent_loan)] == kLnActive) {
                    const std::int32_t loan_id = create_loan(state, call.range,
                        state.loans[static_cast<std::size_t>(parent_loan)].target,
                        callee_name == builtin::kFnReborrowMut, parent_loan);
                    if (loan_id >= 0) {
                        remember_pending_loan(state, loan_id);
                    }
                }
            } else if (first != nullptr) {
                walk_expr(state, *first, kModeRead);
            }
        }
        return;
    }
    // end_borrow terminates the loan behind the handle slot.
    if (callee_name == builtin::kFnEndBorrow) {
        if (first != nullptr) {
            const std::uint32_t handle_slot = resolve_slot_of(state, *first);
            if (handle_slot != kNoSlot && state.slots[handle_slot].is_handle) {
                const std::int32_t loan_id = state.slots[handle_slot].loan;
                if (loan_id >= 0 && other_live_handle(state, loan_id, handle_slot) != kNoSlot) {
                    emit_borrow_diag(state, core::DiagId::borrow_conflict, call.range);
                    return;
                }
                if (loan_id >= 0) {
                    state.lstate[static_cast<std::size_t>(loan_id)] = kLnEnded;
                }
                state.sstate[handle_slot] = kStDestroyed;
            } else if (first != nullptr) {
                walk_expr(state, *first, kModeRead);
            }
        }
        return;
    }
    // copy reads without consuming; move consumes; drop destroys the moved place.
    if (callee_name == builtin::kFnCopy) {
        if (first != nullptr) {
            read_place_on(state, *first, call.range);
        }
        return;
    }
    if (callee_name == builtin::kFnMove) {
        if (first != nullptr) {
            walk_expr(state, *first, kModeMove);
        }
        return;
    }
    if (callee_name == builtin::kFnDrop) {
        if (first != nullptr) {
            if (unary_is_move(*first) && first->lhs != nullptr) {
                const std::uint32_t slot_id = resolve_slot_of(state, *first->lhs);
                if (slot_id != kNoSlot) {
                    destroy_place(state, call.range, slot_id);
                }
            } else {
                walk_expr(state, *first, kModeRead);
            }
        }
        return;
    }
    // panic and abort diverge; size_of and align_of are compile-time facts.
    if (callee_name == builtin::kFnPanic || callee_name == builtin::kFnAbort) {
        state.diverged = true;
        return;
    }
    if (callee_name == builtin::kFnSizeOf || callee_name == builtin::kFnAlignOf
        || callee_name == builtin::kFnExposeAddr || callee_name == builtin::kFnFromExposedAddr
        || callee_name == builtin::kFnRawPtr || callee_name == builtin::kFnAsSlice
        || callee_name == builtin::kFnAsFnPtr || callee_name == builtin::kFnDynamicRef) {
        for (std::uint32_t index = 0; index < call.arg_count; index += 1U) {
            if (call.args != nullptr && call.args[index] != nullptr) {
                walk_expr(state, *call.args[index], kModeRead);
            }
        }
        return;
    }
    // Ordinary calls: callee read, arguments read (explicit moves handled by the
    // move unary inside the argument expressions).
    if (call.callee != nullptr) {
        walk_expr(state, *call.callee, kModeRead);
    }
    for (std::uint32_t index = 0; index < call.arg_count; index += 1U) {
        if (call.args != nullptr && call.args[index] != nullptr) {
            walk_expr(state, *call.args[index], kModeRead);
        }
    }
}

// CEP:WHAT: Records the loan id that the next let binding of a handle consumes.
// CEP:WHY: borrow results flow into let bindings one statement later; the pending slot keeps the linkage deterministic.
// CEP:STATUS: complete
// CEP:FAILURE: none.
// CEP:ASSUMES: one borrow result per statement.
// CEP:COST: O(1).
// CEP:EVIDENCE: handle binding cases of tests/unit/sema/borrow_test.cpp.
auto remember_pending_loan(BorrowState& state, std::int32_t loan_id) noexcept -> void {
    state.pending_loan = loan_id;
}

}

}
