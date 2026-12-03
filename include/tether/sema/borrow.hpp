// CEP:FILE: include/tether/sema/borrow.hpp
// CEP:WHAT: Ownership, borrowing, initialization, and destruction verification over the checked program (TTH-004).
// CEP:WHY: Safe code must not produce undefined memory behavior; the checker enforces affine ownership, exclusive mutable access, definite initialization, and definite destruction on every path.
// CEP:CLASS: CC
// CEP:STATUS: complete
// CEP:FAILURE: emits borrow_*/move_*/use_* diagnostics; violations block lowering.
// CEP:ASSUMES: the type checker succeeded; function bodies are bounded by the parse depth limit.
// CEP:COST: O(statements x loans) per function with a fixed loan budget per function.
// CEP:EVIDENCE: unit tests tests/unit/sema/borrow_test.cpp; adversarial ownership tests tests/conformance/.

#pragma once

#include <cstdint>

#include "tether/ast/ast.hpp"
#include "tether/core/arena.hpp"
#include "tether/core/diag.hpp"
#include "tether/sema/typecheck.hpp"

namespace tether::sema {

enum class LoanState : std::uint8_t {
    inactive = 0,
    shared_active,
    exclusive_active,
};

[[nodiscard]] constexpr auto core_limits_default_loan_budget() noexcept -> std::uint32_t {
    return 4096U;
}

struct BorrowState;

class BorrowChecker {
public:
    BorrowChecker(tether::core::BumpArena& arena, tether::core::DiagSink& sink) noexcept;

    [[nodiscard]] auto check(const CheckedProgram& program) noexcept -> bool;

    [[nodiscard]] auto error_count() const noexcept -> std::uint32_t;

private:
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
