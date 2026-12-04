// CEP:FILE: include/tether/sema/borrow.hpp
// CEP:WHAT: Ownership, borrowing, initialization, and destruction verification over the checked program (TTH-004).
// CEP:WHY: Safe code must not produce undefined memory behavior; the checker enforces affine ownership, exclusive mutable access, definite initialization, and definite destruction on every path.
// CEP:CLASS: CC
// CEP:STATUS: complete
// CEP:FAILURE: emits borrow_*/move_*/use_* diagnostics; violations block lowering.
// CEP:ASSUMES: the type checker succeeded; function bodies are bounded by the parse depth limit; the parser interns the compiler vocabulary of sema/names.hpp so builtin callee ids below kFirstUserNameId are recognizable.
// CEP:COST: O(statements x loans) per function with a fixed loan budget per function.
// CEP:EVIDENCE: unit tests tests/unit/sema/borrow_test.cpp; adversarial ownership tests tests/conformance/.

#pragma once

#include <cstdint>

#include "tether/ast/ast.hpp"
#include "tether/core/arena.hpp"
#include "tether/core/diag.hpp"
#include "tether/sema/typecheck.hpp"

namespace tether::sema {

// Loan activation as observed on one control-flow path; the abstract merge
// treats any disagreement as the more restrictive of the two sides.
enum class LoanState : std::uint8_t {
    inactive = 0,
    shared_active,
    exclusive_active,
};

[[nodiscard]] constexpr auto core_limits_default_loan_budget() noexcept -> std::uint32_t {
    return 4096U;
}

// Upper bound on interned places (binding roots plus projections) per check.
[[nodiscard]] constexpr auto core_limits_default_place_budget() noexcept -> std::uint32_t {
    return 8192U;
}

struct BorrowState;

// TOBA (Tether Ownership and Borrow Analysis). One instance may run one or
// more check() calls; each call walks every function body of the program as a
// deterministic forward dataflow pass and reports violations through the sink.
class BorrowChecker {
public:
    BorrowChecker(tether::core::BumpArena& arena, tether::core::DiagSink& sink) noexcept;

    // Returns true when no ownership diagnostic was emitted for the program.
    // The CheckedProgram must come from a successful TypeChecker::check run.
    [[nodiscard]] auto check(const CheckedProgram& program) noexcept -> bool;

    [[nodiscard]] auto error_count() const noexcept -> std::uint32_t;

private:
    // --- per-function pipeline (borrow.cpp).
    auto visit_function(const FunctionModel& function) noexcept -> void;
    auto visit_block(const tether::ast::Block& block) noexcept -> void;
    auto visit_stmt(const tether::ast::Node& statement) noexcept -> void;
    auto visit_expr_reads(const tether::ast::Expr& expr) noexcept -> void;
    auto emit(tether::core::DiagId id, const tether::core::SourceRange& range) noexcept -> void;

    tether::core::BumpArena* arena_ = nullptr;
    tether::core::DiagSink* sink_ = nullptr;
    std::uint32_t errors_ = 0;
    std::uint32_t loan_budget_ = core_limits_default_loan_budget();
    BorrowState* state_ = nullptr;
};

}

// CEP:ID: SEMA-009
