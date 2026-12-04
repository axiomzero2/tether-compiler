// CEP:FILE: tests/unit/ir/tir_test.cpp
// CEP:WHAT: Driver of the TIR unit suite: the shared harness definitions, the module-query helpers, the case table, and the pass-line main() that runs the TIR construction cases over the real parse-check-borrow-lower pipeline.
// CEP:WHY: The TIR is the frontend contract consumed by LLVM emission; every opcode, operand, flag, and block-shape rule of the lowering must be pinned by a named case so emission and the IR record stay in lockstep.
// CEP:CLASS: CC
// CEP:STATUS: complete
// CEP:FAILURE: a failed assertion aborts the binary through the standard assert path (-UNDEBUG); no silent substitutions exist.
// CEP:ASSUMES: cases compile small in-memory sources through the real Parser, TypeChecker, BorrowChecker, and TirBuilder wired exactly like the driver (the parser-owned interner resolves names for the builder); the checked and borrow stages accept every case source before lowering runs.
// CEP:COST: milliseconds per case; each case owns a fresh arena, sink, parser, and builder.
// CEP:EVIDENCE: main() exits zero only when every assertion of tir_cases.cpp holds.

#include <cassert>
#include <cstdio>
#include <string_view>

#include "../test_case.hpp"

#include "tir_cases.hpp"

#include "tether/core/arena.hpp"
#include "tether/core/diag.hpp"
#include "tether/core/diag_sink.hpp"
#include "tether/ir/tir.hpp"
#include "tether/lexer/lexer.hpp"
#include "tether/parser/parser.hpp"
#include "tether/sema/borrow.hpp"
#include "tether/sema/typecheck.hpp"

namespace tether::ir_test::tir {

// CEP:WHAT: Name-resolution hook mapping a builder name id to text owned by the parser's interner.
// CEP:WHY: The builder has no other source for primitive spellings, method names, and repr text.
// CEP:STATUS: complete
// CEP:FAILURE: returns false for a null interner, a bad id, or empty text, leaving the slot unset.
// CEP:ASSUMES: the context pointer is the parser's lexer::Interner and ids run 1..size.
// CEP:COST: O(1) per lookup.
// CEP:EVIDENCE: wired by Pipeline::build via set_name_text_resolver for every case in tir_cases.cpp.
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

// CEP:ID: TEST-1
// CEP:WHAT: Runs parse, typecheck, borrowcheck, and TIR build over the case source and returns the module.
// CEP:WHY: Every case must observe the TIR exactly as the driver produces it, with every earlier stage asserted clean first.
// CEP:STATUS: complete
// CEP:FAILURE: any stage diagnostic aborts through the assert contract after printing what was seen.
// CEP:ASSUMES: the parser and builder outlive the returned module through the owned unique pointers.
// CEP:COST: one full pipeline pass over a small source.
// CEP:EVIDENCE: used by every case in tir_cases.cpp.
auto Pipeline::build() -> const ir::TirModule& {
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

// ---------------------------------------------------------------------------
// Module queries.
// ---------------------------------------------------------------------------

// CEP:WHAT: Returns the module function at an index after asserting the slot is occupied.
// CEP:WHY: Cases need one bounds-checked accessor so index bugs fail as asserts, not null derefs.
// CEP:STATUS: complete
// CEP:FAILURE: an out-of-range index or a null function slot aborts through the assert contract.
// CEP:ASSUMES: module.functions holds function_count arena-owned entries.
// CEP:COST: O(1).
// CEP:EVIDENCE: used by every case in tir_cases.cpp.
auto function_at(const ir::TirModule& module, std::uint32_t index) -> const ir::TirFunction& {
    assert(index < module.function_count);
    assert(module.functions != nullptr && module.functions[index] != nullptr);
    return *module.functions[index];
}

// CEP:WHAT: Returns the instruction at a block/index pair after asserting both are in range.
// CEP:WHY: Central bounds checks keep case assertions focused on opcode shape, not null handling.
// CEP:STATUS: complete
// CEP:FAILURE: an out-of-range block or index, or a null slot, aborts through the assert contract.
// CEP:ASSUMES: every block carries its declared instruction_count populated entries.
// CEP:COST: O(1).
// CEP:EVIDENCE: used by every case that inspects instruction operands.
auto instruction_at(const ir::TirFunction& function, std::uint32_t block,
                    std::uint32_t index) -> const ir::TirInstruction& {
    assert(block < function.block_count);
    assert(function.blocks != nullptr && function.blocks[block] != nullptr);
    const ir::TirBlock& target = *function.blocks[block];
    assert(index < target.instruction_count);
    assert(target.instructions != nullptr && target.instructions[index] != nullptr);
    return *target.instructions[index];
}

// CEP:WHAT: Returns the final instruction of a block, which for lowered blocks is the terminator.
// CEP:WHY: Block-termination rules are pinned by asserting on the tail instruction of every block.
// CEP:STATUS: complete
// CEP:FAILURE: an out-of-range block or an empty block aborts through the assert contract.
// CEP:ASSUMES: lowered blocks are never empty and end in a terminator.
// CEP:COST: O(1) via instruction_at.
// CEP:EVIDENCE: case_all_blocks_terminated and the tail ret assertions of the other cases.
auto last_instruction(const ir::TirFunction& function, std::uint32_t block) -> const ir::TirInstruction& {
    assert(block < function.block_count);
    assert(function.blocks != nullptr && function.blocks[block] != nullptr);
    const ir::TirBlock& target = *function.blocks[block];
    assert(target.instruction_count != 0U);
    return instruction_at(function, block, target.instruction_count - 1U);
}

// CEP:WHAT: Returns the first instruction with the given opcode anywhere in the function, or null.
// CEP:WHY: Cases locate the single lowering site without hard-coding block positions.
// CEP:STATUS: complete
// CEP:FAILURE: returns null when no such instruction exists; callers assert on the pointer.
// CEP:ASSUMES: null blocks and null instruction slots are skipped rather than dereferenced.
// CEP:COST: O(blocks x instructions) worst case.
// CEP:EVIDENCE: used by every case that inspects a lowering site or counts opcodes.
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

// CEP:WHAT: Returns the first const_int instruction carrying the given bit payload, or null.
// CEP:WHY: Panic reasons and literal values are asserted through their exact bit patterns.
// CEP:STATUS: complete
// CEP:FAILURE: returns null when no matching constant exists; callers assert on the pointer.
// CEP:ASSUMES: const_bits carries the full payload of the constant instruction.
// CEP:COST: O(blocks x instructions) worst case.
// CEP:EVIDENCE: panic-reason and literal-value assertions in the case functions.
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

// CEP:WHAT: Counts instructions with the given opcode across every block of the function.
// CEP:WHY: Uniqueness rules, like one alloca or one cond_branch, are pinned by exact counts.
// CEP:STATUS: complete
// CEP:FAILURE: a wrong count trips the caller's assert and the case fails.
// CEP:ASSUMES: null blocks and null instruction slots are skipped, not counted.
// CEP:COST: O(blocks x instructions).
// CEP:EVIDENCE: count assertions in the case functions of tir_cases.cpp.
// CEP:ID: TIR-115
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

// CEP:WHAT: Counts instructions matching both the opcode and the exact flag word.
// CEP:WHY: Flag protocols like the join cell and join store are pinned exactly, not by subset.
// CEP:STATUS: complete
// CEP:FAILURE: a wrong count trips the caller's assert and the case fails.
// CEP:ASSUMES: flags compare equal against the full flag word, not a masked subset.
// CEP:COST: O(blocks x instructions).
// CEP:EVIDENCE: join-cell flag assertions in case_if_else_join_cell.
// CEP:ID: TIR-116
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

// CEP:WHAT: Reports whether any branch or conditional branch targets the given block.
// CEP:WHY: Match lowering must keep the wildcard body reachable and the final chain block dead.
// CEP:STATUS: complete
// CEP:FAILURE: returns false when nothing targets the block; callers assert on the result.
// CEP:ASSUMES: cond_branch carries the false edge in rhs.id and branch its target in target_block.
// CEP:COST: O(blocks x instructions).
// CEP:EVIDENCE: reachability assertions in case_match_decision_chain.
// CEP:ID: TIR-117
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

// CEP:WHAT: Reports whether an opcode is one of the four block terminators.
// CEP:WHY: The rule that every block ends in a terminator is expressed by this predicate.
// CEP:STATUS: complete
// CEP:FAILURE: returns false for every non-terminator opcode.
// CEP:ASSUMES: the terminator set is exactly branch, cond_branch, ret, and unreachable.
// CEP:COST: O(1).
// CEP:EVIDENCE: case_all_blocks_terminated.
auto opcode_terminates(ir::TirOpcode opcode) -> bool {
    return opcode == ir::TirOpcode::branch || opcode == ir::TirOpcode::cond_branch
        || opcode == ir::TirOpcode::ret || opcode == ir::TirOpcode::unreachable;
}

} // namespace tether::ir_test::tir

namespace {

using namespace tether::ir_test::tir;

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

// CEP:WHAT: Runs every registered case in table order and prints one pass line plus the total.
// CEP:WHY: The evidence contract is the printed pass count in deterministic table order.
// CEP:STATUS: complete
// CEP:FAILURE: a failed assertion inside a case aborts the program before the summary line prints.
// CEP:ASSUMES: kCheckCases lists every case function of this program exactly once.
// CEP:COST: one printf per case.
// CEP:EVIDENCE: the "passed 10 tir cases" summary line of this binary.
auto main() -> int {
    for (const tether::test::CheckCase& entry : kCheckCases) {
        entry.run();
        std::printf("pass %s\n", entry.name);
    }
    std::printf("passed %zu tir cases\n", sizeof(kCheckCases) / sizeof(kCheckCases[0]));
    return 0;
}

// CEP:ID: TEST-100
