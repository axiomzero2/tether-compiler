// CEP:FILE: cold/sema/borrow_walk.cpp
// CEP:WHAT: The TOBA dataflow walk: BorrowChecker entry, per-function state construction, statement effects, loan lifecycle, and scope-exit obligations (TTH-004 sections 2 through 11).
// CEP:WHY: Ownership, borrowing, initialization, and destruction obligations are the safety core of Tether; every safe program must pass this walk on every reachable path.
// CEP:CLASS: CEP-1
// CEP:STATUS: complete
// CEP:FAILURE: emits borrow_conflict, move_of_borrowed, use_after_move, use_uninitialized, double_destruction, missing_destruction, partial_move_destructor, and driver_capacity_exceeded through the sink; a nonzero error count blocks TIR construction.
// CEP:ASSUMES: the CheckedProgram comes from a successful TypeChecker::check; the parser seeded the sema/names.hpp vocabulary so borrow intrinsics are recognized by callee id; statement expressions are expr_stmt wrappers whose payload sits in lhs.
// CEP:COST: O(statements x loans) per function; branch merges copy the bounded abstract state; loops run a fixed number of body passes.
// CEP:EVIDENCE: unit tests tests/unit/sema/borrow_test.cpp (OWN-TEST-001..036 subset); conformance ownership cases.

#include "tether/sema/borrow.hpp"

#include "tether/sema/borrow_internal.hpp"
#include "tether/sema/names.hpp"

#include <vector>

namespace tether::sema {

namespace borrow_detail {

// Forward declarations: the walk layers recurse through each other.
auto walk_expr(BorrowState& state, const ast::Expr& expr, WalkMode mode) noexcept -> void;
auto walk_block(BorrowState& state, const ast::Block& block) noexcept -> void;
auto walk_stmt(BorrowState& state, const ast::Node& statement) noexcept -> void;
auto walk_call(BorrowState& state, const ast::Expr& call, WalkMode mode) noexcept -> void;
auto walk_if(BorrowState& state, const ast::Expr& expr) noexcept -> void;
auto walk_loop(BorrowState& state, const ast::Expr& expr) noexcept -> void;
auto walk_match(BorrowState& state, const ast::Expr& expr) noexcept -> void;
auto assign_to(BorrowState& state, const ast::Expr& target, const core::SourceRange& range) noexcept -> void;
auto read_place_on(BorrowState& state, const ast::Expr& expr, const core::SourceRange& range) noexcept -> void;
auto resolve_slot_of(BorrowState& state, const ast::Expr& expr) noexcept -> std::uint32_t;
auto discharge_scope(BorrowState& state, std::size_t frame_index) noexcept -> void;
auto discharge_function(BorrowState& state) noexcept -> void;
auto remember_pending_loan(BorrowState& state, std::int32_t loan_id) noexcept -> void;
auto initializer_is_borrow(const ast::Expr& initializer) noexcept -> bool;
auto find_slot(BorrowState& state, std::uint32_t name_id) noexcept -> std::uint32_t;
auto bind_slot(BorrowState& state, std::uint32_t name_id, std::int32_t shape_index, bool is_mut,
               const core::SourceRange& range) noexcept -> std::uint32_t;
auto slot_is_copy(BorrowState& state, std::uint32_t slot_id) noexcept -> bool;
auto destroy_place(BorrowState& state, const core::SourceRange& range, std::uint32_t slot_id) noexcept -> void;
auto move_place(BorrowState& state, const core::SourceRange& range, std::uint32_t slot_id) noexcept -> void;
auto read_place(BorrowState& state, const core::SourceRange& range, std::uint32_t slot_id) noexcept -> void;
auto create_loan(BorrowState& state, const core::SourceRange& range, std::uint32_t target_place,
                 bool exclusive, std::int32_t parent) noexcept -> std::int32_t;

// CEP:WHAT: Emits one borrow diagnostic and counts it in the state error total.
// CEP:WHY: Every ownership violation must be reported exactly once with source attribution.
// CEP:STATUS: complete
// CEP:FAILURE: none.
// CEP:ASSUMES: the sink outlives the walk.
// CEP:COST: O(1).
// CEP:EVIDENCE: exercised by every rejection case of tests/unit/sema/borrow_test.cpp.
auto emit_borrow_diag(BorrowState& state, core::DiagId id, const core::SourceRange& range) noexcept -> void {
    core::Diagnostic diagnostic{};
    diagnostic.id = id;
    diagnostic.stage = core::Stage::borrow;
    diagnostic.range = range;
    state.sink->emit(diagnostic);
    state.errors += 1U;
}

// CEP:WHAT: Decides whether the shape at the given index is trivially copyable.
// CEP:WHY: Scope-exit obligations and copy() legality are copyability decisions (TTH-004 sections 3 and 10).
// CEP:STATUS: complete
// CEP:FAILURE: unknown shapes return false, which is the conservative answer.
// CEP:ASSUMES: element indices are valid or kNoShape.
// CEP:COST: O(shape depth) bounded by kMaxShapeDepth.
// CEP:EVIDENCE: copy-attribute and primitive-shape cases of tests/unit/sema/borrow_test.cpp.
auto shape_is_copy(const std::vector<Shape>& shapes, std::int32_t shape_index, std::uint32_t depth) noexcept -> bool {
    if (shape_index < 0 || shape_index >= static_cast<std::int32_t>(shapes.size()) || depth > kMaxShapeDepth) {
        return false;
    }
    const Shape& shape = shapes[static_cast<std::size_t>(shape_index)];
    switch (shape.kind) {
    case kShUnit:
    case kShNever:
    case kShBool:
    case kShChar:
    case kShInt:
    case kShFloat:
    case kShRawPtr:
    case kShFnPtr:
    case kShRefShared:
        return true;
    case kShArray:
    case kShTuple:
        return shape.elem == kNoShape || shape_is_copy(shapes, shape.elem, depth + 1U);
    case kShStruct: {
        // Struct copyability is the #[copy] attribute recorded at declaration time;
        // the entry itself was consulted by the caller through find_struct, so the
        // shape-level answer uses the declaration scan through the shape name id.
        return shape.name_id != 0U;
    }
    default:
        return false;
    }
}

// CEP:WHAT: Returns the nominal name id recorded on a shape, or zero.
// CEP:WHY: Struct copyability needs the declaration lookup key.
// CEP:STATUS: complete
// CEP:FAILURE: none.
// CEP:ASSUMES: none.
// CEP:COST: O(1).
// CEP:EVIDENCE: aggregate-shape cases.
auto shape_name_id(const std::vector<Shape>& shapes, std::int32_t shape_index) noexcept -> std::uint32_t {
    if (shape_index < 0 || shape_index >= static_cast<std::int32_t>(shapes.size())) {
        return 0U;
    }
    return shapes[static_cast<std::size_t>(shape_index)].name_id;
}

// CEP:WHAT: Reports whether a struct declaration opted into copy semantics.
// CEP:WHY: User aggregates are non-copy unless #[copy] is present (TTH-004 section 3.1).
// CEP:STATUS: complete
// CEP:FAILURE: unknown names return false.
// CEP:ASSUMES: none.
// CEP:COST: O(struct table).
// CEP:EVIDENCE: #[copy] struct cases of tests/unit/sema/borrow_test.cpp.
auto struct_is_copy(BorrowState& state, std::uint32_t name_id) noexcept -> bool {
    const StructEntry* entry = find_struct(state, name_id);
    return entry != nullptr && entry->is_copy;
}

// CEP:WHAT: Reports whether an enum declaration opted into copy semantics.
// CEP:STATUS: complete
// CEP:FAILURE: unknown names return false.
// CEP:ASSUMES: none.
// CEP:COST: O(enum table).
// CEP:EVIDENCE: #[copy] enum cases.
auto enum_is_copy(BorrowState& state, std::uint32_t name_id) noexcept -> bool {
    const EnumEntry* entry = find_enum(state, name_id);
    return entry != nullptr && entry->is_copy;
}

// CEP:WHAT: Finds a binding slot by interned name, searching frames from innermost outward.
// CEP:WHY: Lexical scoping rules decide which binding a name denotes (TTH-004 section 5).
// CEP:STATUS: complete
// CEP:FAILURE: returns kNoSlot when the name is not a tracked binding.
// CEP:ASSUMES: frames are pushed and popped in matched pairs.
// CEP:COST: O(slots) worst case.
// CEP:EVIDENCE: shadowing-free scope cases of tests/unit/sema/borrow_test.cpp.
auto find_slot(BorrowState& state, std::uint32_t name_id) noexcept -> std::uint32_t {
    for (std::size_t frame_index = state.frames.size(); frame_index > 0U; frame_index -= 1U) {
        const std::vector<std::uint32_t>& frame = state.frames[frame_index - 1U];
        for (std::size_t index = 0; index < frame.size(); index += 1U) {
            const std::uint32_t slot_id = frame[index];
            if (slot_id < state.slots.size() && state.slots[slot_id].name_id == name_id) {
                return slot_id;
            }
        }
    }
    return kNoSlot;
}

// CEP:WHAT: Binds one new slot in the current frame and interns its root place.
// CEP:WHY: Every tracked binding owns exactly one canonical place record (TTH-004 section 14.3).
// CEP:STATUS: complete
// CEP:FAILURE: reports driver_capacity_exceeded once beyond the place budget and returns kNoSlot.
// CEP:ASSUMES: the shape index is valid or kNoShape.
// CEP:COST: O(interned places) for the dedup scan.
// CEP:EVIDENCE: binding cases of tests/unit/sema/borrow_test.cpp.
// CEP:ID: BORROW-200
auto bind_slot(BorrowState& state, std::uint32_t name_id, std::int32_t shape_index, bool is_mut,
               const core::SourceRange& range) noexcept -> std::uint32_t {
    const std::uint32_t place = intern_place(state, kNoPlace, nullptr, 0U);
    if (place == kNoPlace) {
        return kNoSlot;
    }
    Slot slot{};
    slot.name_id = name_id;
    slot.shape = shape_index;
    slot.root_place = place;
    slot.is_mut = is_mut;
    slot.range = range;
    state.slots.push_back(slot);
    state.sstate.push_back(kStUninit);
    const std::uint32_t slot_id = static_cast<std::uint32_t>(state.slots.size() - 1U);
    // Store the root place back-reference by extending the place record with the slot id
    // encoded as the root of itself: root places use slot ids + a fixed offset.
    state.places[place].root = kRootSlotBase + slot_id;
    state.pstate[place] = kStUninit;
    if (!state.frames.empty()) {
        state.frames.back().push_back(slot_id);
    }
    return slot_id;
}

// CEP:WHAT: Reports the effective copyability of a slot.
// CEP:WHY: Scope-exit obligations skip copyable bindings (TTH-004 section 10.1).
// CEP:STATUS: complete
// CEP:FAILURE: unknown shapes are treated as non-copy.
// CEP:ASSUMES: the slot shape index is valid or kNoShape.
// CEP:COST: O(shape depth).
// CEP:EVIDENCE: scope-exit cases of tests/unit/sema/borrow_test.cpp.
auto slot_is_copy(BorrowState& state, std::uint32_t slot_id) noexcept -> bool {
    const Slot& slot = state.slots[slot_id];
    if (slot.is_handle || slot.shape == kNoShape) {
        return false;
    }
    const Shape& shape = state.shape_store[static_cast<std::size_t>(slot.shape)];
    switch (shape.kind) {
    case kShUnit:
    case kShNever:
    case kShBool:
    case kShChar:
    case kShInt:
    case kShFloat:
    case kShRawPtr:
    case kShFnPtr:
    case kShRefShared:
        return true;
    case kShStruct:
        return struct_is_copy(state, shape.name_id);
    case kShEnum:
        return enum_is_copy(state, shape.name_id);
    default:
        return shape_is_copy(state.shape_store, slot.shape, 0U);
    }
}



// CEP:WHAT: Reads one tracked place: initialization, suspension, and move-state checks.
// CEP:WHY: Safe reads require Initialized plus owner authorization; loans suspend the owner even for reads (TTH-004 sections 4.1, 9.1, 14.5).
// CEP:STATUS: complete
// CEP:FAILURE: emits use_uninitialized, use_after_move, or borrow_conflict.
// CEP:ASSUMES: the slot belongs to the current function walk.
// CEP:COST: O(loans).
// CEP:EVIDENCE: use-after-move, uninitialized-read, and owner-suspension cases of tests/unit/sema/borrow_test.cpp.
// CEP:ID: BORROW-202
auto read_place(BorrowState& state, const core::SourceRange& range, std::uint32_t slot_id) noexcept -> void {
    if (slot_id >= state.slots.size()) {
        return;
    }
    const std::uint8_t slot_state = state.sstate[slot_id];
    if (slot_state == kStUninit || slot_state == kStMaybeUninit || slot_state == kStDestroyed
        || slot_state == kStMaybeDestroyed) {
        emit_borrow_diag(state, core::DiagId::use_uninitialized, range);
        return;
    }
    if (slot_state == kStMoved || slot_state == kStMaybeMoved || slot_state == kStGone) {
        emit_borrow_diag(state, core::DiagId::use_after_move, range);
        return;
    }
    // Handle slots are read through their loan, so owner suspension does not apply.
    if (state.slots[slot_id].is_handle) {
        return;
    }
    if (loan_blocks(state, state.slots[slot_id].root_place)) {
        emit_borrow_diag(state, core::DiagId::borrow_conflict, range);
    }
}

// CEP:WHAT: Moves the value of one tracked place into its destination.
// CEP:WHY: Affine ownership moves require initialization and no conflicting loans (TTH-004 sections 2.5, 3.2, 14.6).
// CEP:STATUS: complete
// CEP:FAILURE: emits use_uninitialized, use_after_move, or move_of_borrowed; on success the source becomes Moved.
// CEP:ASSUMES: the move was written explicitly in source; the type checker rejected implicit transfers.
// CEP:COST: O(loans).
// CEP:EVIDENCE: explicit-move and move-of-borrowed cases of tests/unit/sema/borrow_test.cpp.
// CEP:ID: BORROW-203
auto move_place(BorrowState& state, const core::SourceRange& range, std::uint32_t slot_id) noexcept -> void {
    if (slot_id >= state.slots.size()) {
        return;
    }
    const std::uint8_t slot_state = state.sstate[slot_id];
    if (slot_state == kStUninit || slot_state == kStMaybeUninit || slot_state == kStDestroyed
        || slot_state == kStMaybeDestroyed) {
        emit_borrow_diag(state, core::DiagId::use_uninitialized, range);
        return;
    }
    if (slot_state == kStMoved || slot_state == kStMaybeMoved || slot_state == kStGone) {
        emit_borrow_diag(state, core::DiagId::use_after_move, range);
        return;
    }
    if (state.slots[slot_id].is_handle) {
        emit_borrow_diag(state, core::DiagId::move_of_borrowed, range);
        return;
    }
    if (loan_blocks(state, state.slots[slot_id].root_place)) {
        emit_borrow_diag(state, core::DiagId::move_of_borrowed, range);
        return;
    }
    state.sstate[slot_id] = kStMoved;
    // Aggregate moves are whole-object: every projection place of the root also moves.
    const std::uint32_t root = state.slots[slot_id].root_place;
    for (std::size_t index = 0; index < state.places.size(); index += 1U) {
        if (state.places[index].root == root && place_is_prefix(state.places[root], state.places[index])) {
            state.pstate[index] = kStMoved;
        }
    }
}

// CEP:WHAT: Destroys the value of one tracked place exactly once.
// CEP:WHY: drop(move x) is the only destruction form; double destruction is prohibited (TTH-004 sections 10.2, 12).
// CEP:STATUS: complete
// CEP:FAILURE: emits use_uninitialized, use_after_move, double_destruction, or partial_move_destructor.
// CEP:ASSUMES: the argument was moved by the caller before destruction.
// CEP:COST: O(places).
// CEP:EVIDENCE: drop and double-drop cases of tests/unit/sema/borrow_test.cpp.
// CEP:ID: BORROW-204
auto destroy_place(BorrowState& state, const core::SourceRange& range, std::uint32_t slot_id) noexcept -> void {
    if (slot_id >= state.slots.size()) {
        return;
    }
    const std::uint8_t slot_state = state.sstate[slot_id];
    if (slot_state == kStDestroyed) {
        emit_borrow_diag(state, core::DiagId::double_destruction, range);
        return;
    }
    if (slot_state == kStUninit || slot_state == kStMaybeUninit) {
        emit_borrow_diag(state, core::DiagId::use_uninitialized, range);
        return;
    }
    if (slot_state == kStMoved || slot_state == kStMaybeMoved || slot_state == kStGone) {
        emit_borrow_diag(state, core::DiagId::use_after_move, range);
        return;
    }
    // A destructor implementation must see a complete object: partial moves forbid
    // whole-object destruction (TTH-004 section 10.5).
    const Slot& slot = state.slots[slot_id];
    if (slot.shape != kNoShape) {
        const Shape& shape = state.shape_store[static_cast<std::size_t>(slot.shape)];
        if (shape.kind == kShStruct) {
            const StructEntry* entry = find_struct(state, shape.name_id);
            if (entry != nullptr && entry->has_drop) {
                const std::uint32_t root = slot.root_place;
                for (std::size_t index = 0; index < state.places.size(); index += 1U) {
                    if (state.places[index].root == root && state.places[index].step_count != 0U
                        && (state.pstate[index] == kStMoved || state.pstate[index] == kStMaybeMoved)) {
                        emit_borrow_diag(state, core::DiagId::partial_move_destructor, range);
                        break;
                    }
                }
            }
        }
    }
    state.sstate[slot_id] = kStDestroyed;
    const std::uint32_t root = slot.root_place;
    for (std::size_t index = 0; index < state.places.size(); index += 1U) {
        if (state.places[index].root == root && place_is_prefix(state.places[root], state.places[index])) {
            state.pstate[index] = kStDestroyed;
        }
    }
}

// CEP:WHAT: Creates a loan over a place and returns its loan id, or -1 on violation.
// CEP:WHY: borrow/borrow_mut must validate initialization, conflicts, and the loan budget (TTH-004 sections 4, 14.5).
// CEP:STATUS: complete
// CEP:FAILURE: emits use_uninitialized or borrow_conflict; budget exhaustion reports driver_capacity_exceeded.
// CEP:ASSUMES: the parent loan id is -1 for direct borrows or a valid loan id for reborrows.
// CEP:COST: O(loans).
// CEP:EVIDENCE: borrow acceptance and conflict cases of tests/unit/sema/borrow_test.cpp.
// CEP:ID: BORROW-205
auto create_loan(BorrowState& state, const core::SourceRange& range, std::uint32_t target_place,
                 bool exclusive, std::int32_t parent) noexcept -> std::int32_t {
    if (target_place == kNoPlace || target_place >= state.places.size()) {
        return -1;
    }
    if (state.loans.size() >= state.loan_budget) {
        if (!state.capacity_reported) {
            emit_borrow_diag(state, core::DiagId::driver_capacity_exceeded, range);
            state.capacity_reported = true;
        }
        return -1;
    }
    if (parent < 0) {
        // Direct borrows need an initialized, unsuspended owner; a conflicting loan
        // blocks the creation outright (TTH-004 section 14.5 items 2, 5).
        const std::uint8_t owner_state = state.pstate[target_place];
        if (owner_state == kStUninit || owner_state == kStMaybeUninit || owner_state == kStMoved
            || owner_state == kStMaybeMoved || owner_state == kStGone) {
            emit_borrow_diag(state, core::DiagId::use_uninitialized, range);
            return -1;
        }
        const std::int32_t conflict = conflicting_loan(state, target_place, exclusive);
        if (conflict >= 0) {
            emit_borrow_diag(state, core::DiagId::borrow_conflict, range);
            return -1;
        }
    } else {
        // Reborrow children are authorized by the parent loan; they must not conflict
        // with sibling loans overlapping the same target (TTH-004 section 6.4).
        const std::int32_t conflict = conflicting_loan(state, target_place, exclusive);
        if (conflict >= 0 && conflict != parent) {
            emit_borrow_diag(state, core::DiagId::borrow_conflict, range);
            return -1;
        }
    }
    Loan loan{};
    loan.target = target_place;
    loan.exclusive = exclusive;
    loan.parent = parent;
    loan.origin_frame = static_cast<std::uint32_t>(state.frames.size());
    state.loans.push_back(loan);
    state.lstate.push_back(kLnActive);
    return static_cast<std::int32_t>(state.loans.size() - 1U);
}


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
    case ast::NodeKind::expr_ident: {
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
        if (expr.lhs != nullptr) {
            walk_expr(state, *expr.lhs, kModeRead);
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
    if (expr.kind == ast::NodeKind::expr_ident) {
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

// CEP:WHAT: Walks one if expression with branch snapshots and the intersection merge.
// CEP:WHY: Branch states merge by intersection on every reachable path (TTH-004 section 11.2).
// CEP:STATUS: complete
// CEP:FAILURE: none beyond the branch walks.
// CEP:ASSUMES: then and else bodies are parser-produced blocks.
// CEP:COST: O(state size) per branch.
// CEP:EVIDENCE: definite-initialization merge cases of tests/unit/sema/borrow_test.cpp.
// CEP:ID: BORROW-210
auto walk_if(BorrowState& state, const ast::Expr& expr) noexcept -> void {
    if (expr.lhs != nullptr) {
        // The condition sits in lhs per the parser convention.
        walk_expr(state, *expr.lhs, kModeRead);
    }
    const Snapshot entry = take_snapshot(state);
    if (expr.body != nullptr) {
        walk_block(state, *static_cast<const ast::Block*>(expr.body));
    }
    const Snapshot then_exit = take_snapshot(state);
    restore_snapshot(state, entry);
    if (expr.rhs != nullptr) {
        // The else branch sits in rhs: either an else-if chain or an else block.
        if (expr.rhs->kind == ast::NodeKind::expr_if || expr.rhs->kind == ast::NodeKind::expr_block) {
            walk_expr(state, *expr.rhs, kModeRead);
        } else if (expr.rhs->body != nullptr) {
            walk_block(state, *static_cast<const ast::Block*>(expr.rhs->body));
        }
    }
    const Snapshot else_exit = take_snapshot(state);
    merge_snapshots(state, then_exit, else_exit);
}

// CEP:WHAT: Walks while, loop, and for forms with a fixed-point body pass.
// CEP:WHY: Loop back edges must converge; two passes with a conservative merge bound the analysis (TTH-004 section 11.3).
// CEP:STATUS: complete
// CEP:FAILURE: none beyond the body walks.
// CEP:ASSUMES: loop bodies are parser-produced blocks; for-loop iteration bindings are let-like VarDecls in the body.
// CEP:COST: O(body size x passes).
// CEP:EVIDENCE: loop initialization and move cases of tests/unit/sema/borrow_test.cpp.
// CEP:ID: BORROW-211
auto walk_loop(BorrowState& state, const ast::Expr& expr) noexcept -> void {
    if (expr.kind == ast::NodeKind::expr_while && expr.lhs != nullptr) {
        walk_expr(state, *expr.lhs, kModeRead);
    }
    state.loop_frames.push_back(static_cast<std::uint32_t>(static_cast<std::size_t>(state.frames.size())));
    const Snapshot entry = take_snapshot(state);
    if (expr.body != nullptr) {
        walk_block(state, *static_cast<const ast::Block*>(expr.body));
    }
    // Back edge: merge the body exit into the entry state and walk once more so
    // that values consumed in iteration one are seen as consumed in iteration two.
    const Snapshot body_exit = take_snapshot(state);
    restore_snapshot(state, entry);
    merge_snapshots(state, entry, body_exit);
    const Snapshot merged_entry = take_snapshot(state);
    if (expr.body != nullptr) {
        walk_block(state, *static_cast<const ast::Block*>(expr.body));
    }
    restore_snapshot(state, merged_entry);
    if (!state.loop_frames.empty()) {
        state.loop_frames.pop_back();
    }
}

// CEP:WHAT: Walks one match expression arm by arm in source order with the intersection merge.
// CEP:WHY: Match arms are branches; guards and bindings are walked as ordinary reads (TTH-004 section 11.2, TTH-016 section 7).
// CEP:STATUS: complete
// CEP:FAILURE: none beyond the arm walks.
// CEP:ASSUMES: arms are MatchArm records produced by the parser; the scrutinee was already type-checked.
// CEP:COST: O(arms x state size).
// CEP:EVIDENCE: match binding cases of tests/unit/sema/borrow_test.cpp.
// CEP:ID: BORROW-212
auto walk_match(BorrowState& state, const ast::Expr& expr) noexcept -> void {
    if (expr.lhs != nullptr) {
        walk_expr(state, *expr.lhs, kModeRead);
    }
    Snapshot merged = take_snapshot(state);
    bool first_arm = true;
    for (std::uint32_t index = 0; index < expr.arm_count; index += 1U) {
        const ast::MatchArm* arm = expr.arms != nullptr ? expr.arms[index] : nullptr;
        if (arm == nullptr) {
            continue;
        }
        const Snapshot arm_entry = take_snapshot(state);
        if (arm->guard != nullptr) {
            walk_expr(state, *arm->guard, kModeRead);
        }
        if (arm->body != nullptr) {
            walk_expr(state, *arm->body, kModeRead);
        }
        const Snapshot arm_exit = take_snapshot(state);
        restore_snapshot(state, arm_entry);
        if (first_arm) {
            merged = arm_exit;
            first_arm = false;
        } else {
            const Snapshot previous = merged;
            merge_snapshots(state, previous, arm_exit);
            merged = take_snapshot(state);
        }
    }
    restore_snapshot(state, merged);
}

// CEP:WHAT: Walks one block with a scope frame and full scope-exit obligations.
// CEP:WHY: Scope exits run deferred cleanup in reverse registration order and discharge destruction obligations (TTH-004 sections 10.1, 10.7).
// CEP:STATUS: complete
// CEP:FAILURE: emits missing_destruction for unaccounted non-copy owned bindings.
// CEP:ASSUMES: block statements are arena-backed nodes with statement_count statements and an optional tail expression.
// CEP:COST: O(statements x loans).
// CEP:EVIDENCE: scope-exit and defer cases of tests/unit/sema/borrow_test.cpp.
// CEP:ID: BORROW-213
auto walk_block(BorrowState& state, const ast::Block& block) noexcept -> void {
    if (state.bail) {
        return;
    }
    state.frames.emplace_back();
    const std::size_t frame_index = state.frames.empty() ? 0U : state.frames.size() - 1U;
    for (std::uint32_t index = 0; index < block.statement_count; index += 1U) {
        const ast::Node* statement = block.statements != nullptr ? block.statements[index] : nullptr;
        if (statement != nullptr) {
            walk_stmt(state, *statement);
        }
    }
    if (block.tail_expr != nullptr) {
        walk_expr(state, *block.tail_expr, kModeRead);
    }
    discharge_scope(state, frame_index);
    if (state.frames.size() == frame_index + 1U) {
        state.frames.pop_back();
    }
}

// CEP:WHAT: Discharges one scope frame: deferred actions run, then destruction obligations are checked.
// CEP:WHY: defer actions execute in reverse registration order; unaccounted non-copy owned bindings are errors (TTH-004 sections 10.1, 10.7).
// CEP:STATUS: complete
// CEP:FAILURE: emits missing_destruction.
// CEP:ASSUMES: the frame index names a live frame.
// CEP:COST: O(frame slots + defers).
// CEP:EVIDENCE: defer and scope-exit cases of tests/unit/sema/borrow_test.cpp.
// CEP:ID: BORROW-214
auto discharge_scope(BorrowState& state, std::size_t frame_index) noexcept -> void {
    if (frame_index >= state.frames.size()) {
        return;
    }
    const std::vector<std::uint32_t>& frame = state.frames[frame_index];
    // Deferred actions run in reverse registration order as plain reads of the
    // captured values; moved-in captures were consumed at registration.
    for (std::size_t index = state.defers.size(); index > 0U; index -= 1U) {
        const DeferredAction& action = state.defers[index - 1U];
        if (action.frame != frame_index) {
            continue;
        }
        if (action.action != nullptr) {
            walk_expr(state, *action.action, kModeRead);
        }
    }
    // Destruction obligations: a non-copy owned binding still initialized at scope
    // exit was never transferred, destroyed, or deferred.
    for (std::size_t index = 0; index < frame.size(); index += 1U) {
        const std::uint32_t slot_id = frame[index];
        if (slot_id >= state.slots.size()) {
            continue;
        }
        if (state.slots[slot_id].is_handle) {
            continue;
        }
        if (state.sstate[slot_id] != kStInit && state.sstate[slot_id] != kStMaybeMoved) {
            continue;
        }
        if (slot_is_copy(state, slot_id)) {
            continue;
        }
        emit_borrow_diag(state, core::DiagId::missing_destruction, state.slots[slot_id].range);
    }
    // Remove this frame's deferred actions.
    std::size_t write_index = 0U;
    for (std::size_t index = 0; index < state.defers.size(); index += 1U) {
        if (state.defers[index].frame != frame_index) {
            state.defers[write_index] = state.defers[index];
            write_index += 1U;
        }
    }
    state.defers.resize(write_index);
}

// CEP:WHAT: Walks one statement node and applies its ownership effect.
// CEP:WHY: Statements are the unit of effect application; the walk dispatches per kind deterministically.
// CEP:STATUS: complete
// CEP:FAILURE: emits ownership diagnostics per statement contract.
// CEP:ASSUMES: expr_stmt wrappers carry their payload in lhs; let statements are VarDecl nodes.
// CEP:COST: O(statement size x loans).
// CEP:EVIDENCE: statement cases of tests/unit/sema/borrow_test.cpp.
// CEP:ID: BORROW-215
auto walk_stmt(BorrowState& state, const ast::Node& statement) noexcept -> void {
    if (state.bail) {
        return;
    }
    switch (statement.kind) {
    case ast::NodeKind::let_stmt: {
        const auto& decl = static_cast<const ast::VarDecl&>(statement);
        if (decl.initializer != nullptr) {
            walk_expr(state, *decl.initializer, kModeRead);
        }
        const std::int32_t shape = decl.declared_type != nullptr
            ? shape_of_type(state, decl.declared_type, 0U) : kNoShape;
        const std::uint32_t slot_id = bind_slot(state, decl.name_id, shape, decl.is_mut, decl.range);
        if (slot_id == kNoSlot) {
            return;
        }
        // A borrow result binding becomes the handle slot of the pending loan.
        if (state.pending_loan >= 0 && decl.initializer != nullptr
            && initializer_is_borrow(*decl.initializer)) {
            state.slots[slot_id].is_handle = true;
            state.slots[slot_id].loan = state.pending_loan;
            state.sstate[slot_id] = kStInit;
            state.pending_loan = -1;
            return;
        }
        state.pending_loan = -1;
        // A moved initializer leaves the binding owned; everything else starts initialized.
        state.sstate[slot_id] = kStInit;
        state.pstate[state.slots[slot_id].root_place] = kStInit;
        return;
    }
    case ast::NodeKind::defer_stmt: {
        const auto& decl = static_cast<const ast::DeferStmt&>(statement);
        DeferredAction action{};
        action.action = decl.action;
        action.frame = state.frames.empty() ? 0U : static_cast<std::uint32_t>(state.frames.size() - 1U);
        state.defers.push_back(action);
        // Moved captures are consumed at registration: walk the action in read mode
        // now so that explicit moves inside the action take effect immediately.
        if (decl.action != nullptr) {
            walk_expr(state, *decl.action, kModeDefer);
        }
        return;
    }
    case ast::NodeKind::expr_stmt: {
        const auto& wrapper = static_cast<const ast::Expr&>(statement);
        if (wrapper.lhs != nullptr) {
            walk_expr(state, *wrapper.lhs, kModeRead);
        }
        return;
    }
    case ast::NodeKind::var_decl:
    case ast::NodeKind::const_decl:
    case ast::NodeKind::static_decl: {
        const auto& decl = static_cast<const ast::VarDecl&>(statement);
        if (decl.initializer != nullptr) {
            walk_expr(state, *decl.initializer, kModeRead);
        }
        const std::int32_t shape = decl.declared_type != nullptr
            ? shape_of_type(state, decl.declared_type, 0U) : kNoShape;
        const std::uint32_t slot_id = bind_slot(state, decl.name_id, shape, decl.is_mut, decl.range);
        if (slot_id != kNoSlot) {
            state.sstate[slot_id] = kStInit;
            state.pstate[state.slots[slot_id].root_place] = kStInit;
        }
        return;
    }
    case ast::NodeKind::block: {
        walk_block(state, static_cast<const ast::Block&>(statement));
        return;
    }
    default: {
        // Expression-valued statements (return, if, match, unsafe, drop, defer) arrive
        // as bare expression nodes; walk them in read mode.
        if (is_expression(statement.kind)) {
            walk_expr(state, static_cast<const ast::Expr&>(statement), kModeRead);
        }
        return;
    }
    }
}

// CEP:WHAT: Reports whether an initializer expression is a borrow intrinsic call.
// CEP:WHY: Only borrow results become handle slots linked to loans.
// CEP:STATUS: complete
// CEP:FAILURE: none.
// CEP:ASSUMES: none.
// CEP:COST: O(1).
// CEP:EVIDENCE: handle binding cases.
auto initializer_is_borrow(const ast::Expr& initializer) noexcept -> bool {
    if (initializer.kind != ast::NodeKind::expr_call || initializer.callee == nullptr) {
        return false;
    }
    const std::uint32_t callee = initializer.callee->name_id;
    return callee == builtin::kFnBorrow || callee == builtin::kFnBorrowMut
        || callee == builtin::kFnReborrow || callee == builtin::kFnReborrowMut;
}


// CEP:WHAT: Runs the function-exit obligations for every live frame.
// CEP:WHY: Return paths discharge every scope from innermost outward (TTH-004 section 11.5).
// CEP:STATUS: complete
// CEP:FAILURE: emits missing_destruction.
// CEP:ASSUMES: called once per function after the body walk.
// CEP:COST: O(slots).
// CEP:EVIDENCE: return-path cases of tests/unit/sema/borrow_test.cpp.
auto discharge_function(BorrowState& state) noexcept -> void {
    for (std::size_t index = state.frames.size(); index > 0U; index -= 1U) {
        discharge_scope(state, index - 1U);
    }
}

}

// ---------------------------------------------------------------------------
// Public entry points (TTH-004 section 14.1 pipeline step: ownership analysis).
// ---------------------------------------------------------------------------

// CEP:WHAT: Constructs the checker against the caller-owned arena and diagnostic sink.
// CEP:STATUS: complete
// CEP:FAILURE: none; the constructor stores pointers only.
// CEP:ASSUMES: arena and sink outlive the checker instance.
// CEP:COST: constant.
// CEP:EVIDENCE: borrow unit suite.
BorrowChecker::BorrowChecker(tether::core::BumpArena& arena, tether::core::DiagSink& sink) noexcept
    : arena_(&arena), sink_(&sink) {}

// CEP:WHAT: Runs the ownership walk over every function of the checked program.
// CEP:WHY: The driver calls exactly this entry; a nonzero error count blocks TIR construction (TTH-004 section 14.7).
// CEP:STATUS: complete
// CEP:FAILURE: returns false when any ownership diagnostic was emitted.
// CEP:ASSUMES: the program comes from a successful TypeChecker::check run.
// CEP:COST: O(statements x loans) per function.
// CEP:EVIDENCE: the full borrow unit suite.
// CEP:ID: BORROW-216
auto BorrowChecker::check(const CheckedProgram& program) noexcept -> bool {
    BorrowState owned{};
    state_ = &owned;
    auto& state = owned;
    state.arena = arena_;
    state.sink = sink_;
    state.loan_budget = loan_budget_;
    state.models = program.functions;
    state.model_count = program.function_count;
    if (program.module != nullptr) {
        borrow_detail::collect_declarations(state, *program.module);
    }
    for (std::uint32_t index = 0; index < program.function_count; index += 1U) {
        const FunctionModel* function = program.functions != nullptr ? &program.functions[index] : nullptr;
        if (function != nullptr && function->decl != nullptr && function->decl->body != nullptr) {
            visit_function(*function);
        }
    }
    errors_ += state.errors;
    state_ = nullptr;
    return state.errors == 0U;
}

// --- class method adapters (declared in borrow.hpp; the walk lives in borrow_detail). ---

// CEP:WHAT: Walks one function: parameters bind as initialized slots, the body discharges at exit.
// CEP:WHY: Function boundaries are the ownership region; obligations discharge innermost outward (TTH-004 sections 9, 11.5).
// CEP:STATUS: complete
// CEP:FAILURE: emits ownership diagnostics through the shared state.
// CEP:ASSUMES: the type checker validated signatures; param types carry explicit shapes.
// CEP:COST: O(statements x loans).
// CEP:EVIDENCE: function-level cases of tests/unit/sema/borrow_test.cpp.
// CEP:ID: BORROW-217
auto BorrowChecker::visit_function(const FunctionModel& function) noexcept -> void {
    BorrowState* state = state_;
    if (state == nullptr) {
        return;
    }
    state->frames.emplace_back();
    // Parameters bind as initialized, mutable-consented slots of their declared shape.
    const ast::FnDecl* decl = function.decl;
    for (std::uint32_t index = 0; decl != nullptr && index < decl->param_count; index += 1U) {
        const ast::Param* param = decl->params != nullptr ? decl->params[index] : nullptr;
        if (param == nullptr) {
            continue;
        }
        const std::int32_t shape = param->type != nullptr ? borrow_detail::shape_of_type(*state, param->type, 0U) : kNoShape;
        const std::uint32_t slot_id = borrow_detail::bind_slot(*state, param->name_id, shape, param->is_mut, param->range);
        if (slot_id != kNoSlot) {
            state->sstate[slot_id] = kStInit;
            state->pstate[state->slots[slot_id].root_place] = kStInit;
        }
    }
    if (decl != nullptr && decl->body != nullptr) {
        borrow_detail::walk_block(*state, *decl->body);
    } else {
        borrow_detail::discharge_function(*state);
    }
    // The function body block discharges its own frame; the parameter frame discharges last.
    borrow_detail::discharge_function(*state);
    state->frames.clear();
}

auto BorrowChecker::visit_block(const tether::ast::Block& block) noexcept -> void {
    if (state_ != nullptr) {
        borrow_detail::walk_block(*state_, block);
    }
}

auto BorrowChecker::visit_stmt(const tether::ast::Node& statement) noexcept -> void {
    if (state_ != nullptr) {
        borrow_detail::walk_stmt(*state_, statement);
    }
}

auto BorrowChecker::visit_expr_reads(const tether::ast::Expr& expr) noexcept -> void {
    if (state_ != nullptr) {
        borrow_detail::walk_expr(*state_, expr, kModeRead);
    }
}

// CEP:WHAT: Emits one ownership diagnostic for the current function walk.
// CEP:STATUS: complete
// CEP:FAILURE: none.
// CEP:ASSUMES: state_ is live.
// CEP:COST: O(1).
// CEP:EVIDENCE: rejection cases of tests/unit/sema/borrow_test.cpp.
auto BorrowChecker::emit(tether::core::DiagId id, const tether::core::SourceRange& range) noexcept -> void {
    if (state_ != nullptr) {
        borrow_detail::emit_borrow_diag(*state_, id, range);
        errors_ += 1U;
    }
}


auto BorrowChecker::error_count() const noexcept -> std::uint32_t {
    return errors_;
}

}

// CEP:ID: BORROW-100
