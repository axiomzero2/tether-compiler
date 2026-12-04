// CEP:FILE: include/tether/sema/borrow_internal.hpp
// CEP:WHAT: Internal place, loan, and ownership tables plus the shared helper contracts of the borrow checker's translation units.
// CEP:WHY: The checker is split across a state and construction unit and a dataflow walk unit; both share one deterministic abstract state (TTH-004 section 14).
// CEP:CLASS: CC
// CEP:STATUS: complete
// CEP:FAILURE: none; the header declares contracts only; failures surface as diagnostics through the state sink.
// CEP:ASSUMES: one state per function walk; vectors inside the state are bounded by the place, slot, and loan budgets.
// CEP:COST: one arena allocation per interned place; vector growth bounded by budgets.
// CEP:EVIDENCE: unit tests tests/unit/sema/borrow_test.cpp.

#pragma once

#include <cstdint>
#include <vector>

#include "tether/ast/ast.hpp"
#include "tether/core/arena.hpp"
#include "tether/core/diag.hpp"
#include "tether/sema/typecheck.hpp"

namespace tether::sema {

// Deferred cleanup registered by a defer statement; actions run at scope exit in reverse registration order.
struct DeferredAction {
    const ast::Expr* action = nullptr;
    std::uint32_t frame = 0;
};

// Ownership states of one tracked place on one control-flow path (TTH-004 section 2.4).
enum OwnerState : std::uint8_t {
    kStUninit = 0, kStInit, kStMoved, kStDestroyed,
    kStMaybeUninit, kStMaybeMoved, kStMaybeDestroyed, kStGone,
};

// Loan bookkeeping on one path: active loans suspend the owner, ended loans
// were terminated early, maybe loans exist on some branch only.
enum LoanActive : std::uint8_t { kLnInactive = 0, kLnActive, kLnEnded, kLnMaybe };

// Canonical shape vocabulary for copyability and aggregate decisions.
enum ShapeKind : std::uint8_t {
    kShUnit = 0, kShNever, kShBool, kShChar, kShInt, kShFloat,
    kShRawPtr, kShFnPtr, kShRefShared, kShRefMut, kShArray, kShSlice,
    kShTuple, kShStruct, kShEnum, kShUnion, kShError,
};

struct Shape {
    ShapeKind kind = kShUnit;
    std::uint32_t name_id = 0;
    std::int32_t elem = -1;
    std::uint64_t length = 0;
    bool ref_mut = false;
    const ast::TypeExpr* source = nullptr;
};

inline constexpr std::int32_t kNoShape = -1;
inline constexpr std::uint32_t kNoSlot = 0xFFFFFFFFU;
inline constexpr std::uint32_t kNoPlace = 0xFFFFFFFFU;
inline constexpr std::uint32_t kMaxPlaceSteps = 8U;
inline constexpr std::uint32_t kMaxWalkDepth = 64U;
inline constexpr std::uint32_t kMaxShapeDepth = 16U;
inline constexpr std::uint32_t kMaxLoopPasses = 2U;
inline constexpr std::uint32_t kMaxWalkSteps = 200000U;
inline constexpr std::uint32_t k_loan_budget = 4096U;
inline constexpr std::uint32_t k_place_budget = 8192U;

struct PlaceStep {
    bool is_index = false;
    bool dynamic = false;
    std::uint32_t name_id = 0;
    std::uint64_t index_value = 0;
};

struct Place {
    std::uint32_t root = kNoPlace;
    PlaceStep steps[kMaxPlaceSteps]{};
    std::uint32_t step_count = 0;
};

struct Slot {
    std::uint32_t name_id = 0;
    std::int32_t shape = kNoShape;
    std::uint32_t root_place = kNoPlace;
    bool is_handle = false;
    std::int32_t loan = -1;
    bool is_mut = false;
    std::uint32_t frame = 0;
    core::SourceRange range{};
};

struct Loan {
    std::uint32_t target = kNoPlace;
    bool exclusive = false;
    std::int32_t parent = -1;
    std::uint32_t origin_frame = 0;
};

struct StructEntry {
    std::uint32_t name_id = 0;
    bool is_copy = false;
    bool has_drop = false;
    std::vector<std::uint32_t> field_names{};
    std::vector<const ast::TypeExpr*> field_types{};
};

struct EnumEntry {
    std::uint32_t name_id = 0;
    bool is_copy = false;
};

struct AliasEntry {
    std::uint32_t name_id = 0;
    const ast::TypeExpr* target = nullptr;
};

struct Snapshot {
    std::vector<std::uint8_t> places{};
    std::vector<std::uint8_t> slots{};
    std::vector<std::uint8_t> loans{};
    bool diverged = false;
};

struct BorrowState {
    tether::core::BumpArena* arena = nullptr;
    tether::core::DiagSink* sink = nullptr;
    std::uint32_t errors = 0;
    std::uint32_t loan_budget = k_loan_budget;
    std::uint32_t place_budget = k_place_budget;

    std::vector<StructEntry> structs{};
    std::vector<EnumEntry> enums{};
    std::vector<AliasEntry> aliases{};
    std::vector<std::pair<std::uint32_t, std::uint32_t>> fn_index{};
    const FunctionModel* models = nullptr;
    std::uint32_t model_count = 0;

    std::vector<Place> places{};
    std::vector<std::uint8_t> pstate{};
    std::vector<Slot> slots{};
    std::vector<std::uint8_t> sstate{};
    std::vector<Loan> loans{};
    std::vector<std::uint8_t> lstate{};
    std::vector<std::vector<std::uint32_t>> frames{};
    std::vector<std::uint32_t> loop_frames{};
    std::vector<Shape> shape_store{};
    bool diverged = false;
    bool capacity_reported = false;
    bool bail = false;
    std::uint32_t quiet = 0;
    std::uint32_t walk_steps = 0;
    std::uint32_t depth = 0;
    std::int32_t pending_loan = -1;
    std::vector<DeferredAction> defers{};
};

// Root places for bindings start at this base so slot ids never collide with the kNoPlace sentinel.
inline constexpr std::uint32_t kRootSlotBase = 0x40000000U;

// Access mode of one expression walk: reads, explicit moves, and deferred actions
// carry different authorization requirements.
enum WalkMode : std::uint8_t { kModeRead = 0, kModeMove, kModeDefer };

namespace borrow_detail {

// --- shared helper contracts (definitions live in borrow.cpp / borrow_walk.cpp). ---
auto join_state(std::uint8_t a, std::uint8_t b) noexcept -> std::uint8_t;
auto join_loan(std::uint8_t a, std::uint8_t b) noexcept -> std::uint8_t;
auto places_overlap(const Place& a, const Place& b) noexcept -> bool;
auto place_is_prefix(const Place& parent, const Place& child) noexcept -> bool;
auto take_snapshot(BorrowState& state) noexcept -> Snapshot;
auto restore_snapshot(BorrowState& state, const Snapshot& snap) noexcept -> void;
auto merge_snapshots(BorrowState& state, const Snapshot& left, const Snapshot& right) noexcept -> void;
auto loan_blocks(BorrowState& state, std::uint32_t place) noexcept -> bool;
auto conflicting_loan(BorrowState& state, std::uint32_t place, bool exclusive) noexcept -> std::int32_t;
auto active_child_count(BorrowState& state, std::int32_t loan_id) noexcept -> std::uint32_t;
auto other_live_handle(BorrowState& state, std::int32_t loan_id, std::uint32_t except_slot) noexcept -> std::uint32_t;
auto intern_place(BorrowState& state, std::uint32_t root, const PlaceStep* steps,
                  std::uint32_t step_count) noexcept -> std::uint32_t;
auto collect_declarations(BorrowState& state, const ast::Module& module) noexcept -> void;
auto find_struct(BorrowState& state, std::uint32_t name_id) noexcept -> StructEntry*;
auto find_enum(BorrowState& state, std::uint32_t name_id) noexcept -> const EnumEntry*;
auto shape_of_type(BorrowState& state, const ast::TypeExpr* type, std::uint32_t depth) noexcept -> std::int32_t;
auto is_init_like(std::uint8_t state) noexcept -> bool;
auto unary_is_move(const ast::Expr& expr) noexcept -> bool;
auto emit_borrow_diag(BorrowState& state, core::DiagId id, const core::SourceRange& range) noexcept -> void;
auto shape_is_copy(const std::vector<Shape>& shapes, std::int32_t shape_index, std::uint32_t depth) noexcept -> bool;
auto shape_name_id(const std::vector<Shape>& shapes, std::int32_t shape_index) noexcept -> std::uint32_t;
auto struct_is_copy(BorrowState& state, std::uint32_t name_id) noexcept -> bool;
auto enum_is_copy(BorrowState& state, std::uint32_t name_id) noexcept -> bool;
auto find_slot(BorrowState& state, std::uint32_t name_id) noexcept -> std::uint32_t;
auto bind_slot(BorrowState& state, std::uint32_t name_id, std::int32_t shape_index, bool is_mut,
               const core::SourceRange& range) noexcept -> std::uint32_t;
auto slot_is_copy(BorrowState& state, std::uint32_t slot_id) noexcept -> bool;
auto resolve_slot_of(BorrowState& state, const ast::Expr& expr) noexcept -> std::uint32_t;
auto read_place(BorrowState& state, const core::SourceRange& range, std::uint32_t slot_id) noexcept -> void;
auto move_place(BorrowState& state, const core::SourceRange& range, std::uint32_t slot_id) noexcept -> void;
auto destroy_place(BorrowState& state, const core::SourceRange& range, std::uint32_t slot_id) noexcept -> void;
auto create_loan(BorrowState& state, const core::SourceRange& range, std::uint32_t target_place,
                 bool exclusive, std::int32_t parent) noexcept -> std::int32_t;
auto walk_expr(BorrowState& state, const ast::Expr& expr, WalkMode mode) noexcept -> void;
auto read_place_on(BorrowState& state, const ast::Expr& expr, const core::SourceRange& range) noexcept -> void;
auto assign_to(BorrowState& state, const ast::Expr& target, const core::SourceRange& range) noexcept -> void;
auto walk_call(BorrowState& state, const ast::Expr& call, WalkMode mode) noexcept -> void;
auto remember_pending_loan(BorrowState& state, std::int32_t loan_id) noexcept -> void;
auto walk_if(BorrowState& state, const ast::Expr& expr) noexcept -> void;
auto walk_loop(BorrowState& state, const ast::Expr& expr) noexcept -> void;
auto walk_match(BorrowState& state, const ast::Expr& expr) noexcept -> void;
auto walk_block(BorrowState& state, const ast::Block& block) noexcept -> void;
auto discharge_scope(BorrowState& state, std::size_t frame_index) noexcept -> void;
auto walk_stmt(BorrowState& state, const ast::Node& statement) noexcept -> void;
auto initializer_is_borrow(const ast::Expr& initializer) noexcept -> bool;
auto discharge_function(BorrowState& state) noexcept -> void;

}

}

// CEP:ID: BORROW-050
