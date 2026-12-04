// CEP:FILE: tests/unit/ir/tir_test.cpp
// CEP:WHAT: Assert-based unit tests for TIR construction over the real parse-check-borrow-lower pipeline: checked arithmetic panic sites, wrapping arithmetic, literal typing, mutable cells, the result-cell join protocol, match decision chains, parameter binding, deterministic rebuilds, and block termination.
// CEP:WHY: The TIR is the frontend contract consumed by LLVM emission; every opcode, operand, flag, and block-shape rule of the lowering must be pinned by a named case so emission and the IR record stay in lockstep.
// CEP:CLASS: CC
// CEP:STATUS: complete
// CEP:FAILURE: a failed assertion aborts the binary through the standard assert path (-UNDEBUG); no silent substitutions exist.
// CEP:ASSUMES: cases compile small in-memory sources through the real Parser, TypeChecker, BorrowChecker, and TirBuilder wired exactly like the driver (the parser-owned interner resolves names for the builder); the checked and borrow stages accept every case source before lowering runs.
// CEP:COST: milliseconds per case; each case owns a fresh arena, sink, parser, and builder.
// CEP:EVIDENCE: main() prints one pass line per case and exits zero only when every assertion holds.

#include <cassert>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

#include "../test_case.hpp"

#include "tether/core/arena.hpp"
#include "tether/core/diag.hpp"
#include "tether/core/diag_sink.hpp"
#include "tether/ir/tir.hpp"
#include "tether/lexer/lexer.hpp"
#include "tether/parser/parser.hpp"
#include "tether/sema/borrow.hpp"
#include "tether/sema/typecheck.hpp"

namespace {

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

// Name resolution hook: the parser owns the interner, and the builder resolves
// primitive type spellings, method names, and repr text through it.
auto resolve_interner_text(void* context, std::uint32_t id, std::string_view* text) noexcept -> bool {
    auto* interner = static_cast<lexer::Interner*>(context);
    if (interner == nullptr || id > interner->size()) {
        return false;
    }
    const std::string_view view = interner->view(id);
    if (view.empty()) {
        return false;
    }
    *text = view;
    return true;
}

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

    // CEP:ID: TEST-1
    // CEP:WHAT: Runs parse, typecheck, borrowcheck, and TIR build over the case source and returns the module.
    // CEP:WHY: Every case must observe the TIR exactly as the driver produces it, with every earlier stage asserted clean first.
    // CEP:STATUS: complete
    // CEP:FAILURE: any stage diagnostic aborts through the assert contract after printing what was seen.
    // CEP:ASSUMES: the parser and builder outlive the returned module through the owned unique pointers.
    // CEP:COST: one full pipeline pass over a small source.
    // CEP:EVIDENCE: used by every case in this file.
    [[nodiscard]] auto build() -> const ir::TirModule& {
        parser = std::make_unique<parser::Parser>(source, arena, sink);
        ast::Module* module = parser->parse_unit();
        assert(module != nullptr);
        if (sink.error_count() != 0U) {
            for (const core::Diagnostic& diagnostic : sink.diagnostics()) {
                std::printf("      parse diag id=%u\n", static_cast<unsigned>(diagnostic.id));
            }
        }
        assert(sink.error_count() == 0U);

        sema::TypeChecker checker(arena, sink);
        const bool checked = checker.check(*module);
        if (!checked || sink.error_count() != 0U) {
            for (const core::Diagnostic& diagnostic : sink.diagnostics()) {
                std::printf("      typecheck diag id=%u\n", static_cast<unsigned>(diagnostic.id));
            }
        }
        assert(checked);
        assert(sink.error_count() == 0U);

        sema::BorrowChecker borrower(arena, sink);
        const bool borrowed = borrower.check(checker.result());
        if (!borrowed || sink.error_count() != 0U) {
            for (const core::Diagnostic& diagnostic : sink.diagnostics()) {
                std::printf("      borrow diag id=%u\n", static_cast<unsigned>(diagnostic.id));
            }
        }
        assert(borrowed);
        assert(sink.error_count() == 0U);

        builder = std::make_unique<ir::TirBuilder>(arena, sink);
        builder->set_name_text_resolver(&parser->interner(), resolve_interner_text);
        const bool built = builder->build(checker.result());
        if (!built || sink.error_count() != 0U) {
            for (const core::Diagnostic& diagnostic : sink.diagnostics()) {
                std::printf("      tir diag id=%u\n", static_cast<unsigned>(diagnostic.id));
            }
        }
        assert(built);
        assert(builder->error_count() == 0U);
        assert(sink.error_count() == 0U);
        return builder->result();
    }
};

// ---------------------------------------------------------------------------
// Module queries.
// ---------------------------------------------------------------------------

auto function_at(const ir::TirModule& module, std::uint32_t index) -> const ir::TirFunction& {
    assert(index < module.function_count);
    assert(module.functions != nullptr && module.functions[index] != nullptr);
    return *module.functions[index];
}

auto instruction_at(const ir::TirFunction& function, std::uint32_t block,
                    std::uint32_t index) -> const ir::TirInstruction& {
    assert(block < function.block_count);
    assert(function.blocks != nullptr && function.blocks[block] != nullptr);
    const ir::TirBlock& target = *function.blocks[block];
    assert(index < target.instruction_count);
    assert(target.instructions != nullptr && target.instructions[index] != nullptr);
    return *target.instructions[index];
}

auto last_instruction(const ir::TirFunction& function, std::uint32_t block) -> const ir::TirInstruction& {
    assert(block < function.block_count);
    assert(function.blocks != nullptr && function.blocks[block] != nullptr);
    const ir::TirBlock& target = *function.blocks[block];
    assert(target.instruction_count != 0U);
    return instruction_at(function, block, target.instruction_count - 1U);
}

auto find_instruction(const ir::TirFunction& function, ir::TirOpcode opcode) -> const ir::TirInstruction* {
    for (std::uint32_t block = 0U; block < function.block_count; block += 1U) {
        const ir::TirBlock* target = function.blocks != nullptr ? function.blocks[block] : nullptr;
        if (target == nullptr) {
            continue;
        }
        for (std::uint32_t index = 0U; index < target->instruction_count; index += 1U) {
            const ir::TirInstruction* instruction =
                target->instructions != nullptr ? target->instructions[index] : nullptr;
            if (instruction != nullptr && instruction->opcode == opcode) {
                return instruction;
            }
        }
    }
    return nullptr;
}

auto find_const_int(const ir::TirFunction& function, std::uint64_t bits) -> const ir::TirInstruction* {
    for (std::uint32_t block = 0U; block < function.block_count; block += 1U) {
        const ir::TirBlock* target = function.blocks != nullptr ? function.blocks[block] : nullptr;
        if (target == nullptr) {
            continue;
        }
        for (std::uint32_t index = 0U; index < target->instruction_count; index += 1U) {
            const ir::TirInstruction* instruction =
                target->instructions != nullptr ? target->instructions[index] : nullptr;
            if (instruction != nullptr && instruction->opcode == ir::TirOpcode::const_int
                && instruction->const_bits == bits) {
                return instruction;
            }
        }
    }
    return nullptr;
}

auto count_opcode(const ir::TirFunction& function, ir::TirOpcode opcode) -> std::uint32_t {
    std::uint32_t total = 0U;
    for (std::uint32_t block = 0U; block < function.block_count; block += 1U) {
        const ir::TirBlock* target = function.blocks != nullptr ? function.blocks[block] : nullptr;
        if (target == nullptr) {
            continue;
        }
        for (std::uint32_t index = 0U; index < target->instruction_count; index += 1U) {
            const ir::TirInstruction* instruction =
                target->instructions != nullptr ? target->instructions[index] : nullptr;
            if (instruction != nullptr && instruction->opcode == opcode) {
                total += 1U;
            }
        }
    }
    return total;
}

auto count_opcode_with_flags(const ir::TirFunction& function, ir::TirOpcode opcode,
                             std::uint32_t flags) -> std::uint32_t {
    std::uint32_t total = 0U;
    for (std::uint32_t block = 0U; block < function.block_count; block += 1U) {
        const ir::TirBlock* target = function.blocks != nullptr ? function.blocks[block] : nullptr;
        if (target == nullptr) {
            continue;
        }
        for (std::uint32_t index = 0U; index < target->instruction_count; index += 1U) {
            const ir::TirInstruction* instruction =
                target->instructions != nullptr ? target->instructions[index] : nullptr;
            if (instruction != nullptr && instruction->opcode == opcode && instruction->flags == flags) {
                total += 1U;
            }
        }
    }
    return total;
}

// Reports whether any branch or conditional branch targets the block.
auto block_is_branch_target(const ir::TirFunction& function, std::uint32_t block) -> bool {
    for (std::uint32_t index = 0U; index < function.block_count; index += 1U) {
        const ir::TirBlock* target = function.blocks != nullptr ? function.blocks[index] : nullptr;
        if (target == nullptr) {
            continue;
        }
        for (std::uint32_t item = 0U; item < target->instruction_count; item += 1U) {
            const ir::TirInstruction* instruction =
                target->instructions != nullptr ? target->instructions[item] : nullptr;
            if (instruction == nullptr) {
                continue;
            }
            if (instruction->opcode == ir::TirOpcode::branch && instruction->target_block == block) {
                return true;
            }
            if (instruction->opcode == ir::TirOpcode::cond_branch
                && (instruction->target_block == block || instruction->rhs.id == block)) {
                return true;
            }
        }
    }
    return false;
}

auto opcode_terminates(ir::TirOpcode opcode) -> bool {
    return opcode == ir::TirOpcode::branch || opcode == ir::TirOpcode::cond_branch
        || opcode == ir::TirOpcode::ret || opcode == ir::TirOpcode::unreachable;
}

// ---------------------------------------------------------------------------
// Cases.
// ---------------------------------------------------------------------------

// CEP:ID: TEST-2
// CEP:WHAT: Ordinary u32 addition lowers to checked_add with result and aux values, a conditional branch on the aux flag into the shared panic block (const reason, tether_panic extern call, unreachable), and the non-panic edge returning the exact sum.
void case_checked_add_panic_site() {
    Pipeline pipeline("fn add(a: u32, b: u32) -> u32 effects { panic } {\n"
                      "    return a + b;\n"
                      "}\n");
    const ir::TirModule& module = pipeline.build();
    assert(module.function_count == 1U);
    const ir::TirFunction& function = function_at(module, 0U);
    assert(function.param_count == kTwoParams);

    const ir::TirInstruction* site = find_instruction(function, ir::TirOpcode::checked_add);
    assert(site != nullptr);
    assert(site->result.type.kind == sema::TypeKind::u32);
    assert(site->lhs.id == function.params[0]->value.id);
    assert(site->rhs.id == function.params[1]->value.id);
    assert(site->aux.id != 0U);
    assert(site->aux.type.kind == sema::TypeKind::bool_);

    assert(count_opcode(function, ir::TirOpcode::cond_branch) == 1U);
    const ir::TirInstruction& branch = *find_instruction(function, ir::TirOpcode::cond_branch);
    assert(branch.lhs.id == site->aux.id);
    const std::uint32_t panic_block = branch.target_block;
    const std::uint32_t ok_block = branch.rhs.id;
    assert(panic_block != ok_block);

    const ir::TirBlock& panic = *function.blocks[panic_block];
    assert(panic.instruction_count == kPanicBlockLength);
    const ir::TirInstruction& reason = instruction_at(function, panic_block, 0U);
    assert(reason.opcode == ir::TirOpcode::const_int);
    assert(reason.result.type.kind == sema::TypeKind::i32);
    assert(reason.const_bits == ir::k_panic_overflow);
    const ir::TirInstruction& call = instruction_at(function, panic_block, 1U);
    assert(call.opcode == ir::TirOpcode::call_extern);
    assert(call.callee_id == ir::k_callee_tether_panic);
    assert(call.arg_count == 1U);
    assert(call.args != nullptr && call.args[0].id == reason.result.id);
    assert(instruction_at(function, panic_block, kPanicBlockLength - 1U).opcode
           == ir::TirOpcode::unreachable);

    const ir::TirInstruction& tail = last_instruction(function, ok_block);
    assert(tail.opcode == ir::TirOpcode::ret);
    assert(tail.arg_count == 1U);
    assert(tail.args != nullptr && tail.args[0].id == site->result.id);
}

// CEP:ID: TEST-3
// CEP:WHAT: The wrapping_add method lowers to the plain wrapping opcode with no aux flag, no panic edge, and one straight-line block.
void case_wrapping_add_plain_site() {
    Pipeline pipeline("fn wrap(a: u32, b: u32) -> u32 effects { panic } {\n"
                      "    return a.wrapping_add(b);\n"
                      "}\n");
    const ir::TirModule& module = pipeline.build();
    const ir::TirFunction& function = function_at(module, 0U);

    assert(function.block_count == 1U);
    const ir::TirInstruction* site = find_instruction(function, ir::TirOpcode::wrapping_add);
    assert(site != nullptr);
    assert(site->aux.id == 0U);
    assert(site->result.type.kind == sema::TypeKind::u32);
    assert(site->lhs.id == function.params[0]->value.id);
    assert(site->rhs.id == function.params[1]->value.id);

    assert(count_opcode(function, ir::TirOpcode::cond_branch) == 0U);
    assert(count_opcode(function, ir::TirOpcode::call_extern) == 0U);
    assert(count_opcode(function, ir::TirOpcode::unreachable) == 0U);

    const ir::TirInstruction& tail = last_instruction(function, kEntryBlock);
    assert(tail.opcode == ir::TirOpcode::ret);
    assert(tail.arg_count == 1U);
    assert(tail.args != nullptr && tail.args[0].id == site->result.id);
}

// CEP:ID: TEST-4
// CEP:WHAT: Division lowers to checked_div whose aux flag is the divisor-zero trap, branching into the panic block with reason 2.
void case_checked_div_zero_site() {
    Pipeline pipeline("fn divide(a: u32, b: u32) -> u32 effects { panic } {\n"
                      "    return a / b;\n"
                      "}\n");
    const ir::TirModule& module = pipeline.build();
    const ir::TirFunction& function = function_at(module, 0U);

    const ir::TirInstruction* site = find_instruction(function, ir::TirOpcode::checked_div);
    assert(site != nullptr);
    assert(site->aux.id != 0U);
    assert(site->aux.type.kind == sema::TypeKind::bool_);

    const ir::TirInstruction& branch = *find_instruction(function, ir::TirOpcode::cond_branch);
    assert(branch.lhs.id == site->aux.id);
    const ir::TirInstruction& reason = instruction_at(function, branch.target_block, 0U);
    assert(reason.opcode == ir::TirOpcode::const_int);
    assert(reason.const_bits == ir::k_panic_divide_by_zero);

    const ir::TirInstruction& tail = last_instruction(function, branch.rhs.id);
    assert(tail.opcode == ir::TirOpcode::ret);
    assert(tail.args != nullptr && tail.args[0].id == site->result.id);
}

// CEP:ID: TEST-5
// CEP:WHAT: Literal typing lands on the exact TIR types: true becomes a bool constant with value 1 and 1_u32 becomes a u32 constant (booleans never decode as i8).
void case_literal_typing_regression() {
    Pipeline pipeline("fn lit() -> bool effects { panic } {\n"
                      "    let b: bool = true;\n"
                      "    let u: u32 = 1_u32;\n"
                      "    return b;\n"
                      "}\n");
    const ir::TirModule& module = pipeline.build();
    const ir::TirFunction& function = function_at(module, 0U);

    assert(count_opcode(function, ir::TirOpcode::const_bool) == 1U);
    const ir::TirInstruction* flag = find_instruction(function, ir::TirOpcode::const_bool);
    assert(flag != nullptr);
    assert(flag->const_bits == 1U);
    assert(flag->result.type.kind == sema::TypeKind::bool_);

    assert(count_opcode(function, ir::TirOpcode::const_int) == 1U);
    const ir::TirInstruction* number = find_const_int(function, 1U);
    assert(number != nullptr);
    assert(number->result.type.kind == sema::TypeKind::u32);

    const ir::TirInstruction& tail = last_instruction(function, kEntryBlock);
    assert(tail.opcode == ir::TirOpcode::ret);
    assert(tail.args != nullptr && tail.args[0].id == flag->result.id);
}

// CEP:ID: TEST-6
// CEP:WHAT: A let mut u32 cell is one size-4 alloca with an initializer store, assignment stores into the same cell, and reads load it; the cell never carries the join flag.
void case_mut_cell_load_store() {
    Pipeline pipeline("fn cell() -> u32 effects { panic } {\n"
                      "    let mut x: u32 = 1_u32;\n"
                      "    x = 2_u32;\n"
                      "    return x;\n"
                      "}\n");
    const ir::TirModule& module = pipeline.build();
    const ir::TirFunction& function = function_at(module, 0U);

    assert(count_opcode(function, ir::TirOpcode::alloca_stack) == 1U);
    const ir::TirInstruction* cell = find_instruction(function, ir::TirOpcode::alloca_stack);
    assert(cell != nullptr);
    assert(cell->const_bits == kU32CellBytes);
    assert(cell->result.type.kind == sema::TypeKind::u32);
    assert((cell->flags & ir::k_flag_result_cell) == 0U);

    assert(count_opcode(function, ir::TirOpcode::store) == kTwoSites);
    const ir::TirInstruction* initial = find_const_int(function, kInitialCell);
    const ir::TirInstruction* assigned = find_const_int(function, kAssignedCell);
    assert(initial != nullptr && assigned != nullptr);
    bool saw_initial = false;
    bool saw_assigned = false;
    for (std::uint32_t block = 0U; block < function.block_count; block += 1U) {
        for (std::uint32_t index = 0U; index < function.blocks[block]->instruction_count; index += 1U) {
            const ir::TirInstruction& instruction = instruction_at(function, block, index);
            if (instruction.opcode != ir::TirOpcode::store) {
                continue;
            }
            assert(instruction.lhs.id == cell->result.id);
            if (instruction.rhs.id == initial->result.id) {
                saw_initial = true;
            }
            if (instruction.rhs.id == assigned->result.id) {
                saw_assigned = true;
            }
        }
    }
    assert(saw_initial);
    assert(saw_assigned);

    assert(count_opcode(function, ir::TirOpcode::load) == 1U);
    const ir::TirInstruction* load = find_instruction(function, ir::TirOpcode::load);
    assert(load != nullptr);
    assert(load->lhs.id == cell->result.id);
    assert(load->result.type.kind == sema::TypeKind::u32);

    const ir::TirInstruction& tail = last_instruction(function, kEntryBlock);
    assert(tail.opcode == ir::TirOpcode::ret);
    assert(tail.args != nullptr && tail.args[0].id == load->result.id);
    assert(function.block_count == 1U);
}

// CEP:ID: TEST-7
// CEP:WHAT: An if/else value join allocates one flagged result cell hoisted into the entry block, stores once per edge with the join-store flag, and the merge block opens with a single load of the cell.
void case_if_else_join_cell() {
    Pipeline pipeline("fn pick(c: bool) -> u32 effects { panic } {\n"
                      "    let v: u32 = if (c) { 10_u32 } else { 20_u32 };\n"
                      "    return v;\n"
                      "}\n");
    const ir::TirModule& module = pipeline.build();
    const ir::TirFunction& function = function_at(module, 0U);

    assert(count_opcode_with_flags(function, ir::TirOpcode::alloca_stack, ir::k_flag_result_cell) == 1U);
    const ir::TirInstruction* cell = find_instruction(function, ir::TirOpcode::alloca_stack);
    assert(cell != nullptr);
    assert(cell->flags == ir::k_flag_result_cell);
    assert(cell->const_bits == kU32CellBytes);
    assert(&instruction_at(function, kEntryBlock, 0U) == cell);

    assert(count_opcode_with_flags(function, ir::TirOpcode::store, ir::k_flag_result_store) == kTwoSites);
    const ir::TirInstruction* then_value = find_const_int(function, kThenEdgeValue);
    const ir::TirInstruction* else_value = find_const_int(function, kElseEdgeValue);
    assert(then_value != nullptr && else_value != nullptr);
    bool saw_then = false;
    bool saw_else = false;
    for (std::uint32_t block = 0U; block < function.block_count; block += 1U) {
        for (std::uint32_t index = 0U; index < function.blocks[block]->instruction_count; index += 1U) {
            const ir::TirInstruction& instruction = instruction_at(function, block, index);
            if (instruction.opcode != ir::TirOpcode::store
                || instruction.flags != ir::k_flag_result_store) {
                continue;
            }
            assert(instruction.lhs.id == cell->result.id);
            if (instruction.rhs.id == then_value->result.id) {
                saw_then = true;
            }
            if (instruction.rhs.id == else_value->result.id) {
                saw_else = true;
            }
        }
    }
    assert(saw_then);
    assert(saw_else);

    assert(count_opcode(function, ir::TirOpcode::load) == 1U);
    const ir::TirInstruction* load = find_instruction(function, ir::TirOpcode::load);
    assert(load != nullptr);
    assert(load->lhs.id == cell->result.id);

    const ir::TirInstruction& branch = *find_instruction(function, ir::TirOpcode::cond_branch);
    assert(branch.lhs.id == function.params[0]->value.id);
    std::uint32_t merge_block = function.block_count;
    for (std::uint32_t block = 0U; block < function.block_count; block += 1U) {
        for (std::uint32_t index = 0U; index < function.blocks[block]->instruction_count; index += 1U) {
            if (&instruction_at(function, block, index) == load) {
                merge_block = block;
            }
        }
    }
    assert(merge_block < function.block_count);
    assert(&instruction_at(function, merge_block, 0U) == load);
    const ir::TirInstruction& tail = last_instruction(function, merge_block);
    assert(tail.opcode == ir::TirOpcode::ret);
    assert(tail.args != nullptr && tail.args[0].id == load->result.id);
}

// CEP:ID: TEST-8
// CEP:WHAT: A literal-arm match lowers to a terminated scrutinee block branching into the first arm test, cmp_eq comparisons per literal arm, a reachable wildcard body, and a final chain block ending in unreachable.
void case_match_decision_chain() {
    Pipeline pipeline("fn describe(day: u32) -> u32 effects { panic } {\n"
                      "    let mut tag: u32 = 0_u32;\n"
                      "    match day {\n"
                      "        1_u32 => { tag = 100_u32; }\n"
                      "        2_u32 => { tag = 200_u32; }\n"
                      "        _ => { tag = 300_u32; }\n"
                      "    }\n"
                      "    return tag;\n"
                      "}\n");
    const ir::TirModule& module = pipeline.build();
    const ir::TirFunction& function = function_at(module, 0U);
    const std::uint32_t scrutinee = function.params[0]->value.id;

    const ir::TirInstruction& entry_tail = last_instruction(function, kEntryBlock);
    assert(entry_tail.opcode == ir::TirOpcode::branch);

    assert(count_opcode(function, ir::TirOpcode::cmp_eq) == kTwoSites);
    const ir::TirInstruction* first_pattern = find_const_int(function, kFirstArmPattern);
    const ir::TirInstruction* second_pattern = find_const_int(function, kSecondArmPattern);
    assert(first_pattern != nullptr && second_pattern != nullptr);
    bool saw_first = false;
    bool saw_second = false;
    for (std::uint32_t block = 0U; block < function.block_count; block += 1U) {
        for (std::uint32_t index = 0U; index < function.blocks[block]->instruction_count; index += 1U) {
            const ir::TirInstruction& instruction = instruction_at(function, block, index);
            if (instruction.opcode != ir::TirOpcode::cmp_eq) {
                continue;
            }
            assert(instruction.lhs.id == scrutinee);
            assert(instruction.result.type.kind == sema::TypeKind::bool_);
            if (instruction.rhs.id == first_pattern->result.id) {
                saw_first = true;
            }
            if (instruction.rhs.id == second_pattern->result.id) {
                saw_second = true;
            }
        }
    }
    assert(saw_first);
    assert(saw_second);

    const ir::TirInstruction* wildcard_tag = find_const_int(function, kWildcardTag);
    const ir::TirInstruction* first_tag = find_const_int(function, kFirstArmTag);
    const ir::TirInstruction* second_tag = find_const_int(function, kSecondArmTag);
    assert(wildcard_tag != nullptr && first_tag != nullptr && second_tag != nullptr);
    std::uint32_t wildcard_block = function.block_count;
    for (std::uint32_t block = 0U; block < function.block_count; block += 1U) {
        for (std::uint32_t index = 0U; index < function.blocks[block]->instruction_count; index += 1U) {
            if (&instruction_at(function, block, index) == wildcard_tag) {
                wildcard_block = block;
            }
        }
    }
    assert(wildcard_block < function.block_count);
    assert(block_is_branch_target(function, wildcard_block));

    std::uint32_t unreachable_tails = 0U;
    std::uint32_t dead_chain_block = function.block_count;
    for (std::uint32_t block = 0U; block < function.block_count; block += 1U) {
        const ir::TirInstruction& tail = last_instruction(function, block);
        if (tail.opcode == ir::TirOpcode::unreachable) {
            unreachable_tails += 1U;
            dead_chain_block = block;
        }
    }
    assert(unreachable_tails == kSingleInstruction);
    assert(dead_chain_block < function.block_count);
    assert(!block_is_branch_target(function, dead_chain_block));

    const ir::TirInstruction* load = find_instruction(function, ir::TirOpcode::load);
    assert(load != nullptr);
    std::uint32_t merge_block = function.block_count;
    for (std::uint32_t block = 0U; block < function.block_count; block += 1U) {
        for (std::uint32_t index = 0U; index < function.blocks[block]->instruction_count; index += 1U) {
            if (&instruction_at(function, block, index) == load) {
                merge_block = block;
            }
        }
    }
    assert(merge_block < function.block_count);
    const ir::TirInstruction& tail = last_instruction(function, merge_block);
    assert(tail.opcode == ir::TirOpcode::ret);
    assert(tail.args != nullptr && tail.args[0].id == load->result.id);
}

// CEP:ID: TEST-9
// CEP:WHAT: Parameters bind to fresh values: a mutable parameter's entry store references its own param value, assignments through it hit its cell, and a plain parameter's uses are the param value itself.
void case_param_value_binding() {
    Pipeline pipeline("fn combine(a: u32, mut b: u32) -> u32 effects { panic } {\n"
                      "    b = a;\n"
                      "    return a + b;\n"
                      "}\n");
    const ir::TirModule& module = pipeline.build();
    const ir::TirFunction& function = function_at(module, 0U);
    assert(function.param_count == kTwoParams);
    const std::uint32_t plain = function.params[0]->value.id;
    const std::uint32_t mutable_value = function.params[1]->value.id;
    assert(plain != 0U && mutable_value != 0U && plain != mutable_value);

    const ir::TirInstruction& cell = instruction_at(function, kEntryBlock, 0U);
    assert(cell.opcode == ir::TirOpcode::alloca_stack);
    assert(cell.const_bits == kU32CellBytes);
    const ir::TirInstruction& entry_store = instruction_at(function, kEntryBlock, 1U);
    assert(entry_store.opcode == ir::TirOpcode::store);
    assert(entry_store.lhs.id == cell.result.id);
    assert(entry_store.rhs.id == mutable_value);

    bool saw_assignment = false;
    for (std::uint32_t block = 0U; block < function.block_count; block += 1U) {
        for (std::uint32_t index = 0U; index < function.blocks[block]->instruction_count; index += 1U) {
            const ir::TirInstruction& instruction = instruction_at(function, block, index);
            if (instruction.opcode == ir::TirOpcode::store && instruction.rhs.id == plain) {
                assert(instruction.lhs.id == cell.result.id);
                saw_assignment = true;
            }
        }
    }
    assert(saw_assignment);

    const ir::TirInstruction* site = find_instruction(function, ir::TirOpcode::checked_add);
    assert(site != nullptr);
    assert(site->lhs.id == plain);
    assert(site->rhs.id != plain);
    const ir::TirInstruction* load = find_instruction(function, ir::TirOpcode::load);
    assert(load != nullptr);
    assert(load->lhs.id == cell.result.id);
    assert(site->rhs.id == load->result.id);
}

// CEP:ID: TEST-10
// CEP:WHAT: Two independent builds of the same source produce identical opcode, operand, flag, and block-target sequences.
void case_deterministic_rebuild() {
    const std::string_view source =
        "fn classify(day: u32, flag: bool) -> u32 effects { panic } {\n"
        "    let mut tag: u32 = if (flag) { 1_u32 } else { 2_u32 };\n"
        "    match day {\n"
        "        1_u32 => { tag = 100_u32; }\n"
        "        _ => { tag = 300_u32; }\n"
        "    }\n"
        "    return tag;\n"
        "}\n";
    Pipeline first(source);
    Pipeline second(source);
    const ir::TirModule& left = first.build();
    const ir::TirModule& right = second.build();

    assert(left.function_count == right.function_count);
    for (std::uint32_t index = 0U; index < left.function_count; index += 1U) {
        const ir::TirFunction& left_fn = function_at(left, index);
        const ir::TirFunction& right_fn = function_at(right, index);
        assert(left_fn.name_id == right_fn.name_id);
        assert(left_fn.param_count == right_fn.param_count);
        for (std::uint32_t param = 0U; param < left_fn.param_count; param += 1U) {
            assert(left_fn.params[param]->value.id == right_fn.params[param]->value.id);
        }
        assert(left_fn.block_count == right_fn.block_count);
        for (std::uint32_t block = 0U; block < left_fn.block_count; block += 1U) {
            assert(left_fn.blocks[block]->instruction_count == right_fn.blocks[block]->instruction_count);
            for (std::uint32_t item = 0U; item < left_fn.blocks[block]->instruction_count; item += 1U) {
                const ir::TirInstruction& a = instruction_at(left_fn, block, item);
                const ir::TirInstruction& b = instruction_at(right_fn, block, item);
                assert(a.opcode == b.opcode);
                assert(a.result.id == b.result.id);
                assert(a.result.type.kind == b.result.type.kind);
                assert(a.lhs.id == b.lhs.id);
                assert(a.rhs.id == b.rhs.id);
                assert(a.aux.id == b.aux.id);
                assert(a.arg_count == b.arg_count);
                for (std::uint32_t arg = 0U; arg < a.arg_count; arg += 1U) {
                    assert(a.args[arg].id == b.args[arg].id);
                }
                assert(a.callee_id == b.callee_id);
                assert(a.const_bits == b.const_bits);
                assert(a.flags == b.flags);
                assert(a.target_block == b.target_block);
            }
        }
    }
}

// CEP:ID: TEST-11
// CEP:WHAT: Every block of every lowered function ends in branch, cond_branch, ret, or unreachable, including panic epilogues and match chain tails.
void case_all_blocks_terminated() {
    Pipeline control("fn classify(day: u32, flag: bool) -> u32 effects { panic } {\n"
                     "    let mut tag: u32 = if (flag) { 1_u32 } else { 2_u32 };\n"
                     "    match day {\n"
                     "        1_u32 => { tag = 100_u32; }\n"
                     "        _ => { tag = 300_u32; }\n"
                     "    }\n"
                     "    return tag;\n"
                     "}\n");
    const ir::TirModule& module = control.build();
    const ir::TirFunction& function = function_at(module, 0U);
    assert(function.block_count >= kMinimumControlBlocks);
    for (std::uint32_t block = 0U; block < function.block_count; block += 1U) {
        assert(opcode_terminates(last_instruction(function, block).opcode));
    }

    Pipeline panic("fn add(a: u32, b: u32) -> u32 effects { panic } {\n"
                   "    return a + b;\n"
                   "}\n");
    const ir::TirModule& panic_module = panic.build();
    const ir::TirFunction& panic_function = function_at(panic_module, 0U);
    for (std::uint32_t block = 0U; block < panic_function.block_count; block += 1U) {
        assert(opcode_terminates(last_instruction(panic_function, block).opcode));
    }
}

const tether::test::CheckCase kCheckCases[] = {
    {"checked_add_panic_site", case_checked_add_panic_site},
    {"wrapping_add_plain_site", case_wrapping_add_plain_site},
    {"checked_div_zero_site", case_checked_div_zero_site},
    {"literal_typing_regression", case_literal_typing_regression},
    {"mut_cell_load_store", case_mut_cell_load_store},
    {"if_else_join_cell", case_if_else_join_cell},
    {"match_decision_chain", case_match_decision_chain},
    {"param_value_binding", case_param_value_binding},
    {"deterministic_rebuild", case_deterministic_rebuild},
    {"all_blocks_terminated", case_all_blocks_terminated},
};

}

auto main() -> int {
    for (const tether::test::CheckCase& entry : kCheckCases) {
        entry.run();
        std::printf("pass %s\n", entry.name);
    }
    std::printf("passed %zu tir cases\n", sizeof(kCheckCases) / sizeof(kCheckCases[0]));
    return 0;
}

// CEP:ID: TEST-100
