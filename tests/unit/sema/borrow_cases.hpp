// CEP:FILE: tests/unit/sema/borrow_cases.hpp
// CEP:WHAT: Shared interface of the borrow unit suite: the arena fixture with counting sink and pointer-array builder, declarations of the shared builders and verdict helpers, and the case functions the driver table calls.
// CEP:WHY: Every acceptance and rejection rule of TTH-004 that the borrow stage owns must be pinned by a named case; the suite is the evidence contract for the safety core of the pipeline.
// CEP:CLASS: CC
// CEP:STATUS: complete
// CEP:FAILURE: a failed assertion aborts the binary through the standard assert path (-UNDEBUG); no silent substitutions exist.
// CEP:ASSUMES: cases build in-memory AST modules directly through the arena (the parser front end is a separate stage with its own suite) with the node shapes the pipeline consumes (let_stmt declarations, expr_stmt wrappers, expr_copy/expr_drop forms) and run the real TypeChecker::check followed by BorrowChecker::check per module; user name ids start at kFirstUserNameId per names.hpp.
// CEP:COST: microseconds per case; each case owns a fresh arena and sink.
// CEP:EVIDENCE: main() prints one pass line per case and exits zero only when every assertion holds.

#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <utility>
#include <vector>

#include "tether/core/arena.hpp"
#include "tether/core/diag.hpp"
#include "tether/core/diag_sink.hpp"
#include "tether/sema/borrow.hpp"
#include "tether/sema/names.hpp"
#include "tether/sema/typecheck.hpp"

namespace tether::sema_test::borrow {

namespace ast = tether::ast;
namespace core = tether::core;
namespace sema = tether::sema;
namespace builtin = tether::sema::builtin;

// ---------------------------------------------------------------------------
// Harness: fixture storage, counting sink, pointer-array builder.
// ---------------------------------------------------------------------------

constexpr std::size_t kFixtureArenaBytes = 1U << 22U;

struct Fixture {
    std::vector<std::byte> storage{};
    core::BumpArena arena{};
    core::CountingSink sink{};

    explicit Fixture(std::size_t bytes = kFixtureArenaBytes) : storage(bytes) {
        arena.reserve(std::span<std::byte>(storage.data(), storage.size()));
    }

    [[nodiscard]] auto seen(core::DiagId id) const -> bool {
        for (const core::Diagnostic& diagnostic : sink.diagnostics()) {
            if (diagnostic.id == id) {
                return true;
            }
        }
        return false;
    }
};

template <typename T>
auto pointer_array(core::BumpArena& arena, const std::vector<T*>& items) noexcept -> T** {
    if (items.empty()) {
        return nullptr;
    }
    auto** out = static_cast<T**>(arena.allocate(items.size() * sizeof(T*), alignof(T*)));
    for (std::size_t index = 0U; index < items.size(); index += 1U) {
        out[index] = items[index];
    }
    return out;
}

// ---------------------------------------------------------------------------
// Shared builders and verdicts: definitions live in borrow_test.cpp.
// ---------------------------------------------------------------------------

// User identifiers intern at kFirstUserNameId and above (names.hpp); the table
// hands out one stable id per spelling for the whole process run.
auto user_id(const std::string& spelling) -> std::uint32_t;

// --- type expressions.

auto t_path(core::BumpArena& arena, std::uint32_t name) -> ast::TypeExpr*;
auto t_ref(core::BumpArena& arena, ast::TypeExpr* element, bool is_mut) -> ast::TypeExpr*;
auto t_unit(core::BumpArena& arena) -> ast::TypeExpr*;

// --- expressions.

auto e_node(core::BumpArena& arena, ast::NodeKind kind) -> ast::Expr*;
auto e_literal(core::BumpArena& arena, std::uint64_t value, std::uint32_t suffix_id) -> ast::Expr*;
auto e_bool(core::BumpArena& arena, bool value) -> ast::Expr*;
auto e_ident(core::BumpArena& arena, std::uint32_t name_id) -> ast::Expr*;
auto e_call(core::BumpArena& arena, ast::Expr* callee,
            const std::vector<ast::Expr*>& args) -> ast::Expr*;
auto e_call_named(core::BumpArena& arena, std::uint32_t callee_id,
                  const std::vector<ast::Expr*>& args) -> ast::Expr*;
auto e_field(core::BumpArena& arena, ast::Expr* base, std::uint32_t field_id) -> ast::Expr*;
auto e_unary(core::BumpArena& arena, ast::UnaryOp op, ast::Expr* operand) -> ast::Expr*;
auto e_copy(core::BumpArena& arena, ast::Expr* operand) -> ast::Expr*;
auto e_drop(core::BumpArena& arena, ast::Expr* operand) -> ast::Expr*;
auto e_if(core::BumpArena& arena, ast::Expr* condition, ast::Block* then_body) -> ast::Expr*;
auto e_struct_literal(core::BumpArena& arena, std::uint32_t struct_id,
                      const std::vector<std::pair<std::uint32_t, ast::Expr*>>& fields)
    -> ast::Expr*;

// --- statements and declarations.

auto s_block(core::BumpArena& arena, const std::vector<ast::Node*>& statements) -> ast::Block*;
auto s_let(core::BumpArena& arena, std::uint32_t name_id, ast::TypeExpr* declared,
           ast::Expr* initializer, bool is_mut = false) -> ast::Node*;
auto s_let_underscore(core::BumpArena& arena, ast::TypeExpr* declared,
                      ast::Expr* initializer) -> ast::Node*;
auto s_expr_stmt(core::BumpArena& arena, ast::Expr* payload) -> ast::Node*;
auto d_field(core::BumpArena& arena, std::uint32_t name_id, ast::TypeExpr* type) -> ast::Field*;
auto d_struct(core::BumpArena& arena, std::uint32_t name_id,
              const std::vector<std::pair<std::uint32_t, ast::TypeExpr*>>& fields) -> ast::Node*;
auto d_fn(core::BumpArena& arena, std::uint32_t name_id, ast::TypeExpr* return_type,
          ast::Block* body) -> ast::Node*;
auto make_module(core::BumpArena& arena, const std::vector<ast::Node*>& items) -> ast::Module*;

// --- shorthand types and literals.

auto u32_type(core::BumpArena& arena) -> ast::TypeExpr*;
auto bool_type(core::BumpArena& arena) -> ast::TypeExpr*;
auto e_u32(core::BumpArena& arena, std::uint64_t value) -> ast::Expr*;
auto shared_ref(core::BumpArena& arena) -> ast::TypeExpr*;
auto mut_ref(core::BumpArena& arena) -> ast::TypeExpr*;
auto owned_struct_items(Fixture& fixture, std::uint32_t struct_id, std::uint32_t field_id)
    -> std::vector<ast::Node*>;

// --- verdicts.

auto expect_accept(Fixture& fixture, ast::Module& module) -> void;
auto expect_borrow_reject(Fixture& fixture, ast::Module& module, core::DiagId id) -> void;
auto expect_type_reject(Fixture& fixture, ast::Module& module, core::DiagId id) -> void;

// ---------------------------------------------------------------------------
// Cases: definitions live in borrow_cases.cpp; the driver table calls each one.
// ---------------------------------------------------------------------------

void case_shared_loans_coexist_accept();
void case_shared_exclusive_conflict_reject();
void case_exclusive_exclusive_conflict_reject();
void case_use_after_move_reject();
void case_unterminated_branch_loan_reject();
void case_terminated_handle_read_reject();
void case_double_destruction_reject();
void case_missing_destruction_reject();
void case_conditional_destruction_boundary();
void case_drop_terminates_accept();
void case_let_underscore_obligation_reject();
void case_sequential_loans_accept();
void case_move_of_borrowed_reject();
void case_reborrow_chain_accept();
void case_shadowing_reject();
void case_unused_owned_value_reject();
void case_uninitialized_let_read_reject();

} // namespace tether::sema_test::borrow
