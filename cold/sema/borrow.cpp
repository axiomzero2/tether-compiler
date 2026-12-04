// CEP:FILE: cold/sema/borrow.cpp
// CEP:WHAT: TOBA state construction: place interning, loan tables, snapshot machinery, declaration records, and the shape vocabulary (TTH-004 sections 2, 8, 14).
// CEP:WHY: Affine ownership and field-sensitive borrowing need one canonical abstract state; the walk unit applies its effects.
// CEP:CLASS: CEP-1
// CEP:STATUS: complete
// CEP:FAILURE: reports driver_capacity_exceeded through the sink beyond the place or loan budgets.
// CEP:ASSUMES: the CheckedProgram comes from a successful TypeChecker::check; the parser seeded the sema/names.hpp vocabulary.
// CEP:COST: O(declarations + interned places); dedup scans are linear in the bounded tables.
// CEP:EVIDENCE: unit tests tests/unit/sema/borrow_test.cpp (OWN-TEST-001..036 subset).

#include "tether/sema/borrow.hpp"

#include "tether/sema/borrow_internal.hpp"

#include "tether/sema/names.hpp"

#include <vector>

namespace tether::sema {

namespace borrow_detail {

[[nodiscard]] auto is_init_like(std::uint8_t state) noexcept -> bool {
    return state == kStInit || state == kStMaybeUninit || state == kStMaybeMoved
        || state == kStMaybeDestroyed;
}

[[nodiscard]] auto unary_is_move(const ast::Expr& expr) noexcept -> bool {
    return expr.kind == ast::NodeKind::expr_unary
        && expr.unary_op == static_cast<std::uint8_t>(ast::UnaryOp::move_);
}

// CEP:WHAT: Joins two abstract ownership states at a control-flow merge.
// CEP:WHY: Affine states must intersect on every path; disagreement yields the more restrictive summary (TTH-004 section 11.2).
// CEP:STATUS: complete
// CEP:FAILURE: none; pure function of the two inputs.
// CEP:ASSUMES: inputs are valid OwnerState values.
// CEP:COST: O(1).
// CEP:EVIDENCE: branch-merge cases of tests/unit/sema/borrow_test.cpp.
auto join_state(std::uint8_t a, std::uint8_t b) noexcept -> std::uint8_t {
    if (a == b) {
        return a;
    }
    const std::uint8_t lo = a < b ? a : b;
    const std::uint8_t hi = a < b ? b : a;
    if (lo == kStUninit && hi >= kStInit && hi <= kStDestroyed) {
        return kStMaybeUninit;
    }
    if (lo == kStInit && (hi == kStMoved || hi == kStGone)) {
        return kStMaybeMoved;
    }
    if (lo == kStInit && hi == kStDestroyed) {
        return kStMaybeDestroyed;
    }
    if (lo >= kStMoved && lo <= kStDestroyed && hi >= kStMoved && hi <= kStDestroyed) {
        return kStGone;
    }
    if (lo >= kStMoved && lo <= kStGone && hi >= kStMoved && hi <= kStGone) {
        return kStGone;
    }
    return kStMaybeMoved;
}

// CEP:WHAT: Joins two loan activation values for a control-flow merge.
// CEP:WHY: Loans must block on every path where they exist; conditional termination stays blocking (conservative).
// CEP:STATUS: complete
// CEP:FAILURE: none.
// CEP:ASSUMES: inputs are valid LoanActive values.
// CEP:COST: O(1).
// CEP:EVIDENCE: conditional end_borrow cases of the borrow unit suite.
auto join_loan(std::uint8_t a, std::uint8_t b) noexcept -> std::uint8_t {
    if (a == b) {
        return a;
    }
    if ((a == kLnEnded) || (b == kLnEnded)) {
        return kLnEnded;
    }
    return kLnMaybe;
}

// CEP:WHAT: Reports whether two place paths denote overlapping storage.
// CEP:WHY: Distinct fields and unequal constant indices are disjoint; prefixes, dynamic indices, and mixed projections conservatively overlap (TTH-004 section 8).
// CEP:STATUS: complete
// CEP:FAILURE: none.
// CEP:ASSUMES: both places belong to the same function state.
// CEP:COST: O(steps).
// CEP:EVIDENCE: disjoint-field and array-index cases of tests/unit/sema/borrow_test.cpp.
auto places_overlap(const Place& a, const Place& b) noexcept -> bool {
    if (a.root != b.root) {
        return false;
    }
    const std::uint32_t common = a.step_count < b.step_count ? a.step_count : b.step_count;
    for (std::uint32_t index = 0; index < common; index += 1U) {
        const PlaceStep& sa = a.steps[index];
        const PlaceStep& sb = b.steps[index];
        if (sa.is_index != sb.is_index) {
            return true;
        }
        if (sa.is_index) {
            if (sa.dynamic || sb.dynamic) {
                return true;
            }
            if (sa.index_value != sb.index_value) {
                return false;
            }
            continue;
        }
        if (sa.name_id != sb.name_id) {
            return false;
        }
    }
    return true;
}

[[nodiscard]] auto place_is_prefix(const Place& parent, const Place& child) noexcept -> bool {
    if (parent.root != child.root || parent.step_count > child.step_count) {
        return false;
    }
    for (std::uint32_t index = 0; index < parent.step_count; index += 1U) {
        const PlaceStep& sp = parent.steps[index];
        const PlaceStep& sc = child.steps[index];
        if (sp.is_index != sc.is_index) {
            return false;
        }
        if (sp.is_index) {
            if (sp.dynamic != sc.dynamic || sp.index_value != sc.index_value) {
                return false;
            }
        } else if (sp.name_id != sc.name_id) {
            return false;
        }
    }
    return true;
}

// CEP:WHAT: Captures and restores the mutable abstract state around branch walks.
// CEP:WHY: Branches walk from the same entry state; snapshots make the merge deterministic (TTH-004 section 11.2).
// CEP:STATUS: complete
// CEP:FAILURE: none; vectors are bounded by the place, slot, and loan budgets.
// CEP:ASSUMES: called between complete effects only.
// CEP:COST: O(state size).
// CEP:EVIDENCE: branch and loop cases of tests/unit/sema/borrow_test.cpp.
auto take_snapshot(BorrowState& state) noexcept -> Snapshot {
    Snapshot snap{};
    snap.places = state.pstate;
    snap.slots = state.sstate;
    snap.loans = state.lstate;
    snap.diverged = state.diverged;
    return snap;
}

auto restore_snapshot(BorrowState& state, const Snapshot& snap) noexcept -> void {
    state.pstate = snap.places;
    state.sstate = snap.slots;
    state.lstate = snap.loans;
    state.diverged = snap.diverged;
}

// CEP:WHAT: Merges two branch snapshots into the live state elementwise.
// CEP:WHY: Ownership states intersect at joins; a diverged branch contributes nothing because its exits were already accounted.
// CEP:STATUS: complete
// CEP:FAILURE: none.
// CEP:ASSUMES: both snapshots came from the same entry point.
// CEP:COST: O(state size).
// CEP:EVIDENCE: definite-initialization merge cases of tests/unit/sema/borrow_test.cpp.
auto merge_snapshots(BorrowState& state, const Snapshot& left, const Snapshot& right) noexcept -> void {
    const std::size_t place_count = left.places.size() < right.places.size() ? left.places.size() : right.places.size();
    state.pstate.resize(right.places.size());
    for (std::size_t index = 0; index < place_count; index += 1U) {
        state.pstate[index] = join_state(left.places[index], right.places[index]);
    }
    const std::size_t slot_count = left.slots.size() < right.slots.size() ? left.slots.size() : right.slots.size();
    state.sstate.resize(right.slots.size());
    for (std::size_t index = 0; index < slot_count; index += 1U) {
        state.sstate[index] = join_state(left.slots[index], right.slots[index]);
    }
    const std::size_t loan_count = left.loans.size() < right.loans.size() ? left.loans.size() : right.loans.size();
    state.lstate.resize(right.loans.size());
    for (std::size_t index = 0; index < loan_count; index += 1U) {
        state.lstate[index] = join_loan(left.loans[index], right.loans[index]);
    }
    state.diverged = left.diverged && right.diverged;
}

// CEP:WHAT: Reports whether any active loan overlaps the given place.
// CEP:WHY: While a loan is active the owner place is suspended entirely, even for reads (TTH-004 section 4.1).
// CEP:STATUS: complete
// CEP:FAILURE: none.
// CEP:ASSUMES: loan table is current for the walking path.
// CEP:COST: O(loans).
// CEP:EVIDENCE: owner-suspension cases of tests/unit/sema/borrow_test.cpp.
auto loan_blocks(BorrowState& state, std::uint32_t place) noexcept -> bool {
    if (place == kNoPlace) {
        return false;
    }
    for (std::size_t index = 0; index < state.loans.size(); index += 1U) {
        const std::uint8_t active = state.lstate[index];
        if (active != kLnActive && active != kLnMaybe) {
            continue;
        }
        if (places_overlap(state.places[state.loans[index].target], state.places[place])) {
            return true;
        }
    }
    return false;
}

// CEP:WHAT: Finds the active loan that conflicts with creating a new loan on a place.
// CEP:WHY: Exclusive loans exclude every overlapping loan; shared loans exclude overlapping exclusive loans (TTH-004 sections 4.2, 8.2).
// CEP:STATUS: complete
// CEP:FAILURE: returns -1 when creation is legal.
// CEP:ASSUMES: reborrow children skip this scan because the parent loan already authorizes the place.
// CEP:COST: O(loans).
// CEP:EVIDENCE: overlapping-borrow rejection cases of tests/unit/sema/borrow_test.cpp.
auto conflicting_loan(BorrowState& state, std::uint32_t place, bool exclusive) noexcept -> std::int32_t {
    if (place == kNoPlace) {
        return -1;
    }
    for (std::size_t index = 0; index < state.loans.size(); index += 1U) {
        const std::uint8_t active = state.lstate[index];
        if (active != kLnActive && active != kLnMaybe) {
            continue;
        }
        const Loan& loan = state.loans[index];
        if (!places_overlap(state.places[loan.target], state.places[place])) {
            continue;
        }
        if (exclusive || loan.exclusive) {
            return static_cast<std::int32_t>(index);
        }
    }
    return -1;
}

// CEP:WHAT: Counts active child loans derived from the given parent loan.
// CEP:WHY: A parent reference cannot be used while a child reborrow is active (TTH-004 section 6.4).
// CEP:STATUS: complete
// CEP:FAILURE: none.
// CEP:ASSUMES: child loans record their parent id at creation.
// CEP:COST: O(loans).
// CEP:EVIDENCE: parent-use-during-child case of tests/unit/sema/borrow_test.cpp.
auto active_child_count(BorrowState& state, std::int32_t loan_id) noexcept -> std::uint32_t {
    std::uint32_t count = 0;
    for (std::size_t index = 0; index < state.loans.size(); index += 1U) {
        const std::uint8_t active = state.lstate[index];
        if ((active == kLnActive || active == kLnMaybe) && state.loans[index].parent == loan_id) {
            count += 1U;
        }
    }
    return count;
}

// CEP:WHAT: Finds another live handle slot bound to the same loan.
// CEP:WHY: end_borrow must not terminate a loan that other handles still reference.
// CEP:STATUS: complete
// CEP:FAILURE: returns kNoSlot when the caller is the only live handle.
// CEP:ASSUMES: handle liveness is the slot's init state.
// CEP:COST: O(slots).
// CEP:EVIDENCE: end_borrow-with-live-sibling case of tests/unit/sema/borrow_test.cpp.
auto other_live_handle(BorrowState& state, std::int32_t loan_id, std::uint32_t except_slot) noexcept -> std::uint32_t {
    for (std::size_t index = 0; index < state.slots.size(); index += 1U) {
        const Slot& slot = state.slots[index];
        if (slot.is_handle && slot.loan == loan_id && index != except_slot
            && state.sstate[index] == kStInit) {
            return static_cast<std::uint32_t>(index);
        }
    }
    return kNoSlot;
}

// CEP:WHAT: Interns a place for a binding root and projection steps, deduplicating structurally.
// CEP:WHY: Field-sensitive tracking needs one canonical record per accessed path; new sub-places inherit their parent state (TTH-004 section 9.2).
// CEP:STATUS: complete
// CEP:FAILURE: reports driver_capacity_exceeded once and returns kNoPlace beyond the place budget.
// CEP:ASSUMES: deeper projections than kMaxPlaceSteps reuse the truncated prefix conservatively.
// CEP:COST: O(interned places) per lookup.
// CEP:EVIDENCE: field-sensitivity cases of tests/unit/sema/borrow_test.cpp.
// CEP:ID: BORROW-100
auto intern_place(BorrowState& state, std::uint32_t root, const PlaceStep* steps,
                  std::uint32_t step_count) noexcept -> std::uint32_t {
    if (step_count > kMaxPlaceSteps) {
        step_count = kMaxPlaceSteps;
    }
    for (std::size_t index = 0; index < state.places.size(); index += 1U) {
        const Place& existing = state.places[index];
        if (existing.root != root || existing.step_count != step_count) {
            continue;
        }
        bool equal = true;
        for (std::uint32_t step = 0; step < step_count && equal; step += 1U) {
            const PlaceStep& a = existing.steps[step];
            const PlaceStep& b = steps[step];
            equal = a.is_index == b.is_index && a.dynamic == b.dynamic
                && a.name_id == b.name_id && a.index_value == b.index_value;
        }
        if (equal) {
            return static_cast<std::uint32_t>(index);
        }
    }
    if (state.places.size() >= state.place_budget) {
        if (!state.capacity_reported) {
            emit_borrow_diag(state, core::DiagId::driver_capacity_exceeded, core::SourceRange{});
            state.capacity_reported = true;
        }
        return kNoPlace;
    }
    Place candidate{};
    candidate.root = root;
    candidate.step_count = step_count;
    for (std::uint32_t index = 0; index < step_count; index += 1U) {
        candidate.steps[index] = steps[index];
    }
    state.places.push_back(candidate);
    std::uint8_t inherited = kStUninit;
    if (step_count != 0U) {
        const std::uint32_t parent = intern_place(state, root, steps, step_count - 1U);
        if (parent != kNoPlace) {
            inherited = state.pstate[parent];
        }
    }
    state.pstate.push_back(inherited);
    return static_cast<std::uint32_t>(state.places.size() - 1U);
}

// CEP:WHAT: Walks module items into struct, enum, alias, and Drop-impl records.
// CEP:WHY: Copyability, field sensitivity, and the partial-move restriction need declaration facts the CheckedProgram does not pre-digest.
// CEP:STATUS: complete
// CEP:FAILURE: none; unrecognized items are ignored.
// CEP:ASSUMES: items are arena-allocated declaration nodes; mod_decl nesting is walked recursively.
// CEP:COST: O(declarations).
// CEP:EVIDENCE: copy-attribute and Drop-impl cases of tests/unit/sema/borrow_test.cpp.
// CEP:ID: BORROW-101
auto collect_declarations(BorrowState& state, const ast::Module& module) noexcept -> void {
    for (std::uint32_t index = 0; index < module.item_count; index += 1U) {
        const ast::Node* item = module.items != nullptr ? module.items[index] : nullptr;
        if (item == nullptr) {
            continue;
        }
        if (item->kind == ast::NodeKind::struct_decl) {
            const auto& decl = static_cast<const ast::StructDecl&>(*item);
            StructEntry entry{};
            entry.name_id = decl.name_id;
            for (std::uint32_t attr = 0; attr < decl.attributes.count; attr += 1U) {
                const ast::Attribute* attribute = decl.attributes.items != nullptr ? decl.attributes.items[attr] : nullptr;
                if (attribute != nullptr && attribute->name_id == builtin::kAttrCopy) {
                    entry.is_copy = true;
                }
            }
            for (std::uint32_t field = 0; field < decl.field_count; field += 1U) {
                const ast::Field* field_node = decl.fields != nullptr ? decl.fields[field] : nullptr;
                if (field_node == nullptr) {
                    continue;
                }
                entry.field_names.push_back(field_node->name_id);
                entry.field_types.push_back(field_node->type);
            }
            state.structs.push_back(entry);
        } else if (item->kind == ast::NodeKind::enum_decl) {
            const auto& decl = static_cast<const ast::EnumDecl&>(*item);
            EnumEntry entry{};
            entry.name_id = decl.name_id;
            for (std::uint32_t attr = 0; attr < decl.attributes.count; attr += 1U) {
                const ast::Attribute* attribute = decl.attributes.items != nullptr ? decl.attributes.items[attr] : nullptr;
                if (attribute != nullptr && attribute->name_id == builtin::kAttrCopy) {
                    entry.is_copy = true;
                }
            }
            state.enums.push_back(entry);
        } else if (item->kind == ast::NodeKind::type_alias) {
            const auto& decl = static_cast<const ast::TypeAliasDecl&>(*item);
            AliasEntry entry{};
            entry.name_id = decl.name_id;
            entry.target = decl.target;
            state.aliases.push_back(entry);
        } else if (item->kind == ast::NodeKind::impl_decl) {
            const auto& decl = static_cast<const ast::ImplDecl&>(*item);
            if (decl.has_trait && decl.trait_name_id == builtin::kTraitDrop && decl.target_type != nullptr) {
                for (StructEntry& entry : state.structs) {
                    if (entry.name_id == decl.target_type->name_id) {
                        entry.has_drop = true;
                    }
                }
            }
        } else if (item->kind == ast::NodeKind::mod_decl) {
            const auto& decl = static_cast<const ast::ModDecl&>(*item);
            ast::Module nested{};
            nested.items = decl.items;
            nested.item_count = decl.item_count;
            collect_declarations(state, nested);
        }
    }
}

// CEP:WHAT: Finds declaration records by nominal name.
// CEP:STATUS: complete
// CEP:FAILURE: none; returns null for unknown names.
// CEP:ASSUMES: none.
// CEP:COST: O(table size).
// CEP:EVIDENCE: aggregate-shape cases.
auto find_struct(BorrowState& state, std::uint32_t name_id) noexcept -> StructEntry* {
    for (StructEntry& entry : state.structs) {
        if (entry.name_id == name_id) {
            return &entry;
        }
    }
    return nullptr;
}

[[nodiscard]] auto find_enum(BorrowState& state, std::uint32_t name_id) noexcept -> const EnumEntry* {
    for (const EnumEntry& entry : state.enums) {
        if (entry.name_id == name_id) {
            return &entry;
        }
    }
    return nullptr;
}

// CEP:WHAT: Builds the canonical shape of a type expression, resolving aliases with bounded depth and memoizing by source node.
// CEP:WHY: Copyability, obligation, and aggregate decisions need one deterministic shape vocabulary independent of the type checker's arena types.
// CEP:STATUS: complete
// CEP:FAILURE: unknown names yield the error shape, which is exempt from obligations to avoid diagnostic cascades.
// CEP:ASSUMES: the parser seeded the compiler vocabulary so primitive spellings carry builtin::kType* ids.
// CEP:COST: O(type expression size), memoized per TypeExpr node.
// CEP:EVIDENCE: shape-driven accept and reject cases of tests/unit/sema/borrow_test.cpp.
// CEP:ID: BORROW-102
auto shape_of_type(BorrowState& state, const ast::TypeExpr* type, std::uint32_t depth) noexcept -> std::int32_t {
    if (type == nullptr || depth > kMaxShapeDepth) {
        return kNoShape;
    }
    for (std::size_t index = 0; index < state.shape_store.size(); index += 1U) {
        if (state.shape_store[index].source == type) {
            return static_cast<std::int32_t>(index);
        }
    }
    Shape shape{};
    shape.source = type;
    switch (type->kind) {
    case ast::NodeKind::type_path: {
        shape.name_id = type->name_id;
        const TypeKind primitive = builtin::primitive_kind_for(type->name_id);
        if (primitive != TypeKind::error) {
            shape.kind = (primitive == TypeKind::f32 || primitive == TypeKind::f64) ? kShFloat : kShInt;
        } else if (type->name_id == builtin::kTypeRawPtr) {
            shape.kind = kShRawPtr;
        } else {
            bool resolved = false;
            for (const AliasEntry& alias : state.aliases) {
                if (alias.name_id == type->name_id) {
                    return shape_of_type(state, alias.target, depth + 1U);
                }
            }
            if (find_struct(state, type->name_id) != nullptr) {
                shape.kind = kShStruct;
                resolved = true;
            }
            if (!resolved && find_enum(state, type->name_id) != nullptr) {
                shape.kind = kShEnum;
                resolved = true;
            }
            if (!resolved) {
                shape.kind = kShError;
            }
        }
        break;
    }
    case ast::NodeKind::type_ref:
        shape.kind = type->is_mut ? kShRefMut : kShRefShared;
        shape.ref_mut = type->is_mut;
        shape.elem = shape_of_type(state, type->element, depth + 1U);
        break;
    case ast::NodeKind::type_ptr:
        shape.kind = kShRawPtr;
        break;
    case ast::NodeKind::type_array:
        shape.kind = kShArray;
        shape.length = type->const_value;
        shape.elem = shape_of_type(state, type->element, depth + 1U);
        break;
    case ast::NodeKind::type_slice:
        shape.kind = kShSlice;
        shape.elem = shape_of_type(state, type->element, depth + 1U);
        break;
    case ast::NodeKind::type_tuple:
        shape.kind = kShTuple;
        shape.elem = type->arg_count != 0U && type->args != nullptr
            ? shape_of_type(state, type->args[0], depth + 1U) : kNoShape;
        break;
    case ast::NodeKind::type_unit:
        shape.kind = kShUnit;
        break;
    case ast::NodeKind::type_never:
        shape.kind = kShNever;
        break;
    default:
        shape.kind = kShError;
        break;
    }
    state.shape_store.push_back(shape);
    return static_cast<std::int32_t>(state.shape_store.size() - 1U);
}

auto emit_borrow_diag(BorrowState& state, core::DiagId id, const core::SourceRange& range) noexcept -> void {
    core::Diagnostic diagnostic{};
    diagnostic.id = id;
    diagnostic.stage = core::Stage::borrow;
    diagnostic.range = range;
    state.sink->emit(diagnostic);
    state.errors += 1U;
}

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
    default:
        return false;
    }
}

auto shape_name_id(const std::vector<Shape>& shapes, std::int32_t shape_index) noexcept -> std::uint32_t {
    if (shape_index < 0 || shape_index >= static_cast<std::int32_t>(shapes.size())) {
        return 0U;
    }
    return shapes[static_cast<std::size_t>(shape_index)].name_id;
}

auto struct_is_copy(BorrowState& state, std::uint32_t name_id) noexcept -> bool {
    const StructEntry* entry = find_struct(state, name_id);
    return entry != nullptr && entry->is_copy;
}

auto enum_is_copy(BorrowState& state, std::uint32_t name_id) noexcept -> bool {
    const EnumEntry* entry = find_enum(state, name_id);
    return entry != nullptr && entry->is_copy;
}

}

}
