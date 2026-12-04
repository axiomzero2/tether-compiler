// CEP:FILE: tests/unit/ir/tir_cases.hpp
// CEP:WHAT: Shared interface of the TIR unit suite: the pipeline fixture with reserved arena and counting sink, the harness constants, and the case functions the driver table calls.
// CEP:WHY: The TIR is the frontend contract consumed by LLVM emission; every opcode, operand, flag, and block-shape rule of the lowering must be pinned by a named case so emission and the IR record stay in lockstep.
// CEP:CLASS: CC
// CEP:STATUS: complete
// CEP:FAILURE: a failed assertion aborts the binary through the standard assert path (-UNDEBUG); no silent substitutions exist.
// CEP:ASSUMES: cases compile small in-memory sources through the real Parser, TypeChecker, BorrowChecker, and TirBuilder wired exactly like the driver (the parser-owned interner resolves names for the builder); the checked and borrow stages accept every case source before lowering runs.
// CEP:COST: milliseconds per case; each case owns a fresh arena, sink, parser, and builder.
// CEP:EVIDENCE: bound by the case table in tir_test.cpp; zero exit proves every assertion held.

#pragma once

#include <cstddef>
#include <cstdint>
#include <memory>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "tether/core/arena.hpp"
#include "tether/core/diag.hpp"
#include "tether/core/diag_sink.hpp"
#include "tether/ir/tir.hpp"
#include "tether/lexer/lexer.hpp"
#include "tether/parser/parser.hpp"
#include "tether/sema/borrow.hpp"
#include "tether/sema/typecheck.hpp"

namespace tether::ir_test::tir {

namespace ast = tether::ast;
namespace core = tether::core;
namespace ir = tether::ir;
namespace lexer = tether::lexer;
namespace parser = tether::parser;
namespace sema = tether::sema;

// ---------------------------------------------------------------------------
// Harness: one pipeline instance per case, mirroring the driver wiring.
// ---------------------------------------------------------------------------

constexpr std::size_t kFixtureArenaBytes = 1U << 22U;
constexpr std::uint32_t kEntryBlock = 0U;
constexpr std::uint32_t kTwoParams = 2U;
constexpr std::uint32_t kTwoSites = 2U;
constexpr std::uint32_t kPanicBlockLength = 3U;
constexpr std::uint32_t kSingleInstruction = 1U;
constexpr std::uint64_t kU32CellBytes = 4U;
constexpr std::uint64_t kInitialCell = 1U;
constexpr std::uint64_t kAssignedCell = 2U;
constexpr std::uint64_t kThenEdgeValue = 10U;
constexpr std::uint64_t kElseEdgeValue = 20U;
constexpr std::uint64_t kFirstArmPattern = 1U;
constexpr std::uint64_t kSecondArmPattern = 2U;
constexpr std::uint64_t kFirstArmTag = 100U;
constexpr std::uint64_t kSecondArmTag = 200U;
constexpr std::uint64_t kWildcardTag = 300U;
constexpr std::uint32_t kMinimumControlBlocks = 9U;

// --- Pipeline fixture shared by every TIR case. ---
struct Pipeline {
    std::vector<std::byte> storage{};
    core::BumpArena arena{};
    core::CountingSink sink{};
    std::string source{};
    std::unique_ptr<parser::Parser> parser{};
    std::unique_ptr<ir::TirBuilder> builder{};

    explicit Pipeline(std::string_view text) : storage(kFixtureArenaBytes), source(text) {
        arena.reserve(std::span<std::byte>(storage.data(), storage.size()));
    }

    [[nodiscard]] auto build() -> const ir::TirModule&;
};

// ---------------------------------------------------------------------------
// Cases: definitions live in tir_cases.cpp; the driver table calls each one.
// ---------------------------------------------------------------------------

auto case_checked_add_panic_site() -> void;
auto case_wrapping_add_plain_site() -> void;
auto case_checked_div_zero_site() -> void;
auto case_literal_typing_regression() -> void;
auto case_mut_cell_load_store() -> void;
auto case_if_else_join_cell() -> void;
auto case_match_decision_chain() -> void;
auto case_param_value_binding() -> void;
auto case_deterministic_rebuild() -> void;
auto case_all_blocks_terminated() -> void;

} // namespace tether::ir_test::tir
