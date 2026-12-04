// CEP:FILE: cold/ir/tir_build_expr.cpp
// CEP:WHAT: TirBuilder expression lowering: literals, identifiers, checked and wrapping arithmetic with panic edges, logical operands of short-circuit forms, unary operators including move, assignment, field access, calls (direct, extern, panic, size_of/align_of, borrow family), method calls, and casts.
// CEP:WHY: Ordinary integer arithmetic must lower to checked opcodes followed by a branch on the trap flag into the shared per-reason panic block (TTH-003 section 4.1.1); wrapping methods and floating ops lower without checks; intrinsics keep their documented TIR shapes.
// CEP:CLASS: CEP-1
// CEP:STATUS: complete
// CEP:FAILURE: unsupported constructs emit lower_unsupported_construct; unknown names emit name_undefined; literal kinds that match no convention emit type_no_inference; every failure is a counted diagnostic, never silent mislowering.
// CEP:ASSUMES: the type checker accepted the expression; literal_kind carries either a scalar sema::TypeKind (0 = context-typed) or the base|suffix<<8 encoding of sema::names.hpp; expr_method_call uses callee=receiver and name_id=method text; break/return values ride lhs with rhs as fallback.
// CEP:COST: O(expression size) with one arena allocation per instruction; checked sites add one branch and reuse the per-reason panic block.
// CEP:EVIDENCE: tests/unit/ir/tir_test.cpp arithmetic, intrinsic, and assignment cases.

#include "tether/ir/tir.hpp"

#include <cstring>
#include <string_view>
#include <utility>
#include <vector>

#include "tether/lexer/token.hpp"
#include "tether/sema/names.hpp"

namespace tether::ir {
namespace {

struct MethodMapping {
    const char* text;
    TirOpcode opcode;
};

// Wrapping arithmetic methods lower to the explicit wrapping opcodes with no
// panic path (TTH-003 section 4.1.1); checked_* methods return Option and are
// not lowered in this wave.
constexpr MethodMapping k_wrapping_methods[] = {
    {"wrapping_add", TirOpcode::wrapping_add},
    {"wrapping_sub", TirOpcode::wrapping_sub},
    {"wrapping_mul", TirOpcode::wrapping_mul},
    {"wrapping_shl", TirOpcode::wrapping_shl},
    {"wrapping_shr", TirOpcode::wrapping_shr},
};

// Borrow-family intrinsics lower to the value identity: references are
// pointer-typed values, so borrow/borrow_mut/reborrow add no instruction.
constexpr const char* k_borrow_methods[] = {
    "borrow", "borrow_mut", "reborrow", "reborrow_mut",
};

constexpr std::uint64_t k_literal_base_shift_mask = 0xFFU;

// CEP:WHAT: Maps a binary arithmetic operator and operand kind to opcode and trap reason.
// CEP:WHY: Integer add/sub/mul/div/rem/shl/shr lower to checked opcodes with per-reason panic edges; floating operands lower to plain opcodes with no checks; bitwise forms never trap.
// CEP:STATUS: complete
// CEP:FAILURE: returns checked=false with opcode unreachable for unsupported combinations; callers emit lower_unsupported_construct.
// CEP:ASSUMES: the type checker rejected type-invalid operand/operator pairs.
// CEP:COST: O(1).
// CEP:EVIDENCE: tests/unit/ir/tir_test.cpp checked-arithmetic and float cases.
// CEP:ID: TIR-130
struct ArithPlan {
    TirOpcode opcode = TirOpcode::unreachable;
    std::uint64_t panic_reason = 0;
    bool valid = false;
};
[[nodiscard]] auto arith_plan_for(ast::BinaryOp op, sema::TypeKind kind) noexcept -> ArithPlan {
    ArithPlan plan{};
    if (sema::is_floating(kind)) {
        switch (op) {
        case ast::BinaryOp::add: plan.opcode = TirOpcode::add; break;
        case ast::BinaryOp::sub: plan.opcode = TirOpcode::sub; break;
        case ast::BinaryOp::mul: plan.opcode = TirOpcode::mul; break;
        case ast::BinaryOp::div: plan.opcode = TirOpcode::div; break;
        case ast::BinaryOp::rem: plan.opcode = TirOpcode::rem; break;
        default: return plan;
        }
        plan.valid = true;
        return plan;
    }
    switch (op) {
    case ast::BinaryOp::add:
        plan.opcode = TirOpcode::checked_add;
        plan.panic_reason = k_panic_overflow;
        break;
    case ast::BinaryOp::sub:
        plan.opcode = TirOpcode::checked_sub;
        plan.panic_reason = k_panic_overflow;
        break;
    case ast::BinaryOp::mul:
        plan.opcode = TirOpcode::checked_mul;
        plan.panic_reason = k_panic_overflow;
        break;
    case ast::BinaryOp::div:
        plan.opcode = TirOpcode::checked_div;
        plan.panic_reason = k_panic_divide_by_zero;
        break;
    case ast::BinaryOp::rem:
        plan.opcode = TirOpcode::checked_rem;
        plan.panic_reason = k_panic_divide_by_zero;
        break;
    case ast::BinaryOp::shl:
        plan.opcode = TirOpcode::checked_shl;
        plan.panic_reason = k_panic_shift_excess;
        break;
    case ast::BinaryOp::shr:
        plan.opcode = TirOpcode::checked_shr;
        plan.panic_reason = k_panic_shift_excess;
        break;
    case ast::BinaryOp::bit_and: plan.opcode = TirOpcode::bit_and; break;
    case ast::BinaryOp::bit_or: plan.opcode = TirOpcode::bit_or; break;
    case ast::BinaryOp::bit_xor: plan.opcode = TirOpcode::bit_xor; break;
    default: return plan;
    }
    plan.valid = true;
    return plan;
}

// CEP:WHAT: Resolves a literal kind field in the base|suffix<<8 encoding of sema::names.hpp.
// CEP:WHY: The parser convention for literal kinds is shared with sema::names.hpp; lowering must decode the same field sema types so every literal lands on one TIR type.
// CEP:STATUS: complete
// CEP:FAILURE: returns false when the base or suffix matches no convention; callers emit type_no_inference.
// CEP:ASSUMES: the literal base rides the low byte and the suffix id rides bits 8 and above.
// CEP:COST: O(1).
// CEP:EVIDENCE: tests/unit/ir/tir_test.cpp literal cases.
// CEP:ID: TIR-131
[[nodiscard]] auto decode_literal_kind(std::uint32_t literal_kind,
                                       sema::TypeKind* direct_kind) noexcept -> bool {
    // Every producer encodes literal kinds as base | suffix << 8 (parser and
    // programmatic builders alike); unsuffixed numerics stay context-typed.
    const std::uint32_t base = literal_kind & k_literal_base_shift_mask;
    const std::uint32_t suffix = sema::builtin::literal_suffix(literal_kind);
    switch (base) {
    case sema::builtin::kLiteralBaseTrue:
    case sema::builtin::kLiteralBaseFalse:
        *direct_kind = sema::TypeKind::bool_;
        return true;
    case sema::builtin::kLiteralBaseChar:
        *direct_kind = sema::TypeKind::char_;
        return true;
    case sema::builtin::kLiteralBaseInteger:
    case sema::builtin::kLiteralBaseFloat: {
        const auto suffix_kind = static_cast<lexer::LiteralSuffix>(suffix);
        if (suffix_kind == lexer::LiteralSuffix::none) {
            return false;
        }
        if (lexer::suffix_is_floating(suffix_kind)) {
            *direct_kind =
                suffix_kind == lexer::LiteralSuffix::f64 ? sema::TypeKind::f64 : sema::TypeKind::f32;
            return true;
        }
        const std::uint8_t width = lexer::suffix_bit_width(suffix_kind);
        const bool is_signed = lexer::suffix_is_signed(suffix_kind);
        switch (width) {
        case 8U: *direct_kind = is_signed ? sema::TypeKind::i8 : sema::TypeKind::u8; return true;
        case 16U: *direct_kind = is_signed ? sema::TypeKind::i16 : sema::TypeKind::u16; return true;
        case 32U: *direct_kind = is_signed ? sema::TypeKind::i32 : sema::TypeKind::u32; return true;
        default:
            *direct_kind = is_signed ? (suffix_kind == lexer::LiteralSuffix::isize
                                            ? sema::TypeKind::isize : sema::TypeKind::i64)
                                     : (suffix_kind == lexer::LiteralSuffix::usize
                                            ? sema::TypeKind::usize : sema::TypeKind::u64);
            return true;
        }
    }
    default:
        return false;
    }
}

}

// ---------------------------------------------------------------------------
// Literal, identifier, and dispatch.
// ---------------------------------------------------------------------------

// CEP:WHAT: Reinterprets a double's bits as u64 for a const_float instruction without violating strict aliasing.
// CEP:WHY: TIR stores float constants in the shared const_bits field; memcpy is the defined way to move the bit pattern.
// CEP:STATUS: complete
// CEP:FAILURE: none.
// CEP:ASSUMES: sizeof(double) >= sizeof(u64) on the host; only the first 8 bytes are copied.
// CEP:COST: O(1).
// CEP:EVIDENCE: tests/unit/codegen/codegen_test.cpp float constant case.
// CEP:ID: TIR-132
static auto memcpy_bits(std::uint64_t* out_bits, const double* value,
                        std::size_t bytes) noexcept -> void {
    __builtin_memcpy(out_bits, value, bytes < sizeof(double) ? bytes : sizeof(double));
}

[[nodiscard]] auto TirBuilder::FunctionState::lower_unsupported(const ast::Expr& expr) noexcept
    -> ExprResult {
    fail(core::DiagId::lower_unsupported_construct, expr.range);
    ExprResult result{};
    result.type.kind = sema::TypeKind::error;
    return result;
}

[[nodiscard]] auto TirBuilder::FunctionState::lower_expr_at(const ast::Expr& expr,
                                                            const TirType& expected) noexcept
    -> ExprResult {
    if (expected.kind != sema::TypeKind::unit) {
        return lower_expr(expr, expected);
    }
    return lower_expr(expr, TirType{});
}

// CEP:WHAT: Main expression dispatch, mapping AST expression kinds to TIR sequences; dead code after a terminator opens a fresh block to keep every block well-formed.
// CEP:WHY: A single deterministic dispatch keeps parser-convention handling in one reviewed place.
// CEP:STATUS: complete
// CEP:FAILURE: unsupported constructs emit lower_unsupported_construct and return kind error.
// CEP:ASSUMES: parser field conventions documented in the file headers of the lowering units.
// CEP:COST: O(expression size).
// CEP:EVIDENCE: tests/unit/ir/tir_test.cpp; conformance positive case.
// CEP:ID: TIR-133
[[nodiscard]] auto TirBuilder::FunctionState::lower_expr(const ast::Expr& expr,
                                                         const TirType& expected) noexcept
    -> ExprResult {
    if (current_terminated) {
        const std::uint32_t dead_block = new_block();
        switch_to(dead_block);
    }
    switch (expr.kind) {
    case ast::NodeKind::expr_literal:
        return lower_literal(expr, expected);
    case ast::NodeKind::expr_ident:
    case ast::NodeKind::expr_path:
        return lower_ident(expr);
    case ast::NodeKind::expr_binary:
        return lower_binary(expr, expected);
    case ast::NodeKind::expr_unary:
        return lower_unary(expr);
    case ast::NodeKind::expr_assign:
        return lower_assign(expr);
    case ast::NodeKind::expr_call:
        return lower_call(expr);
    case ast::NodeKind::expr_method_call:
        return lower_method_call(expr);
    case ast::NodeKind::expr_field:
        return lower_field(expr);
    case ast::NodeKind::expr_if:
        return lower_if(expr);
    case ast::NodeKind::expr_match:
        return lower_match(expr);
    case ast::NodeKind::expr_loop:
    case ast::NodeKind::expr_while:
        return lower_loop_expr(expr);
    case ast::NodeKind::expr_for:
        return lower_unsupported(expr);
    case ast::NodeKind::expr_break:
        return lower_break(expr);
    case ast::NodeKind::expr_continue:
        return lower_continue(expr);
    case ast::NodeKind::expr_return:
        return lower_return(expr);
    case ast::NodeKind::expr_question:
        return lower_question(expr);
    case ast::NodeKind::expr_cast:
    case ast::NodeKind::expr_conversion:
        return lower_cast(expr);
    case ast::NodeKind::expr_block:
    case ast::NodeKind::expr_unsafe:
        if (expr.body != nullptr) {
            return lower_block_value(*static_cast<const ast::Block*>(expr.body));
        }
        return lower_unsupported(expr);
    case ast::NodeKind::expr_copy:
    case ast::NodeKind::expr_drop: {
        const ExprResult inner = lower_expr_at(*expr.lhs, expected);
        if (inner.is_void || inner.value.id == 0) {
            return inner;
        }
        TirInstruction* instruction = make_instr();
        if (instruction == nullptr) {
            ExprResult error{};
            error.type.kind = sema::TypeKind::error;
            return error;
        }
        const bool is_copy = expr.kind == ast::NodeKind::expr_copy;
        instruction->opcode = is_copy ? TirOpcode::copy_value : TirOpcode::drop_owned;
        instruction->lhs = inner.value;
        TirType result_type{};
        result_type.kind = is_copy ? inner.type.kind : sema::TypeKind::unit;
        instruction->result = fresh_value(result_type);
        append(instruction);
        ExprResult result{};
        result.value = instruction->result;
        result.type = result_type;
        result.is_void = false;
        return result;
    }
    default:
        return lower_unsupported(expr);
    }
}

// CEP:WHAT: Lowers a scalar literal to its constant instruction, honoring both literal-kind encodings.
// CEP:WHY: Integer, float, bool, and char constants feed every arithmetic and comparison test; the encoding must not change the emitted constant.
// CEP:STATUS: complete
// CEP:FAILURE: kind matching no convention emits type_no_inference and returns kind error.
// CEP:ASSUMES: integer values ride integer_value, floats ride float_value, chars ride char_value.
// CEP:COST: O(1) instructions.
// CEP:EVIDENCE: tests/unit/ir/tir_test.cpp literal and arithmetic cases.
// CEP:ID: TIR-134
[[nodiscard]] auto TirBuilder::FunctionState::lower_literal(const ast::Expr& expr,
                                                            const TirType& expected) noexcept
    -> ExprResult {
    ExprResult result{};
    sema::TypeKind kind = sema::TypeKind::unit;
    bool kind_known = false;
    if (!decode_literal_kind(expr.literal_kind, &kind)) {
        if (expr.literal_kind == 0U && expected.kind != sema::TypeKind::unit) {
            kind = expected.kind;
            kind_known = true;
        }
    } else {
        kind_known = kind_is_scalar(kind);
    }
    if (!kind_known) {
        fail(core::DiagId::type_no_inference, expr.range);
        result.type.kind = sema::TypeKind::error;
        return result;
    }
    TirType type{};
    type.kind = kind;
    result.type = type;
    result.is_void = false;
    if (kind == sema::TypeKind::bool_) {
        result.value = emit_const_bool(
            sema::builtin::literal_base(expr.literal_kind) == sema::builtin::kLiteralBaseTrue);
    } else if (kind == sema::TypeKind::f32 || kind == sema::TypeKind::f64) {
        TirInstruction* instruction = make_instr();
        if (instruction != nullptr) {
            instruction->opcode = TirOpcode::const_float;
            instruction->result = fresh_value(type);
            const double float_value = expr.float_value;
            std::uint64_t bits = 0;
            memcpy_bits(&bits, &float_value, sizeof(bits));
            instruction->const_bits = bits;
            append(instruction);
            result.value = instruction->result;
        }
    } else if (kind == sema::TypeKind::char_) {
        result.value = emit_const_int(expr.char_value, type);
    } else {
        result.value = emit_const_int(expr.integer_value, type);
    }
    return result;
}

// The parser emits bare identifiers as expr_path (with self as the one
// expr_ident spelling); every place context must accept both forms.
[[nodiscard]] auto is_bare_name_expr(const ast::Expr& expr) noexcept -> bool {
    return expr.kind == ast::NodeKind::expr_ident || expr.kind == ast::NodeKind::expr_path;
}

[[nodiscard]] auto TirBuilder::FunctionState::lower_ident(const ast::Expr& expr) noexcept
    -> ExprResult {
    ExprResult result{};
    Binding* binding = find_binding(expr.name_id);
    if (binding == nullptr) {
        fail(core::DiagId::name_undefined, expr.range);
        result.type.kind = sema::TypeKind::error;
        return result;
    }
    result.type = binding->type;
    if (binding->direct) {
        result.value = binding->value;
    } else {
        result.value = emit_load(binding->value, binding->type, 0);
    }
    result.is_void = false;
    return result;
}

// ---------------------------------------------------------------------------
// Arithmetic with the checked panic protocol.
// ---------------------------------------------------------------------------

// CEP:WHAT: Emits one checked arithmetic site: the flagged instruction plus a branch on the trap flag into the shared panic block for the reason.
// CEP:WHY: Overflow, division by zero, and shift excess must trap through tether_panic with the documented reason constants instead of wrapping silently.
// CEP:STATUS: complete
// CEP:FAILURE: arena exhaustion marks arena_failed and returns id 0.
// CEP:ASSUMES: the panic effect was validated on the containing function by the type checker; this lowering only materializes the validated trap path.
// CEP:COST: one instruction, one branch, and on first use one shared panic block per reason.
// CEP:EVIDENCE: tests/unit/ir/tir_test.cpp overflow-branch cases.
// CEP:ID: TIR-135
[[nodiscard]] auto TirBuilder::FunctionState::emit_checked_site(TirOpcode opcode, TirValue lhs,
                                                                TirValue rhs, TirType type,
                                                                std::uint64_t reason) noexcept
    -> TirValue {
    TirInstruction* instruction = make_instr();
    if (instruction == nullptr) {
        return TirValue{};
    }
    instruction->opcode = opcode;
    instruction->result = fresh_value(type);
    instruction->lhs = lhs;
    instruction->rhs = rhs;
    instruction->aux = fresh_value(bool_type());
    append(instruction);
    const std::uint32_t panic_block = panic_block_for(reason);
    const std::uint32_t ok_block = new_block();
    emit_cond_branch(instruction->aux, panic_block, ok_block);
    switch_to(ok_block);
    return instruction->result;
}

// CEP:WHAT: Lowers one arithmetic operator site through its plan, branching on the trap flag when the plan is checked.
// CEP:WHY: Binary and compound assignment share one operator plan so `a += b` keeps the exact panic shape of `a = a + b`.
// CEP:STATUS: complete
// CEP:FAILURE: invalid plans return id 0; callers emit lower_unsupported_construct.
// CEP:ASSUMES: operand values and result type come from the checked operands.
// CEP:COST: one instruction per site plus the branch for checked plans.
// CEP:EVIDENCE: tests/unit/ir/tir_test.cpp arithmetic and compound-assignment cases.
// CEP:ID: TIR-136
[[nodiscard]] auto TirBuilder::FunctionState::emit_arith_site(ast::BinaryOp op, TirValue lhs,
                                                              TirValue rhs, TirType type) noexcept
    -> TirValue {
    const ArithPlan plan = arith_plan_for(op, type.kind);
    if (!plan.valid) {
        return TirValue{};
    }
    if (plan.panic_reason != 0) {
        return emit_checked_site(plan.opcode, lhs, rhs, type, plan.panic_reason);
    }
    return emit_binary(plan.opcode, lhs, rhs, type);
}

[[nodiscard]] auto TirBuilder::FunctionState::lower_binary(const ast::Expr& expr,
                                                           const TirType& expected) noexcept
    -> ExprResult {
    const auto op = static_cast<ast::BinaryOp>(expr.binary_op);
    if (op == ast::BinaryOp::and_and || op == ast::BinaryOp::or_or) {
        return lower_short_circuit(expr, op);
    }
    const ExprResult lhs = lower_expr_at(*expr.lhs, expected);
    TirType operand_type = lhs.type;
    const ExprResult rhs = lower_expr_at(*expr.rhs, operand_type);
    if (!kind_is_scalar(operand_type.kind) && operand_type.kind != sema::TypeKind::enum_) {
        fail(core::DiagId::lower_unsupported_construct, expr.range);
        ExprResult error{};
        error.type.kind = sema::TypeKind::error;
        return error;
    }
    ExprResult result{};
    result.type = lhs.type;
    result.is_void = false;
    switch (op) {
    case ast::BinaryOp::add:
    case ast::BinaryOp::sub:
    case ast::BinaryOp::mul:
    case ast::BinaryOp::div:
    case ast::BinaryOp::rem:
    case ast::BinaryOp::shl:
    case ast::BinaryOp::shr:
    case ast::BinaryOp::bit_and:
    case ast::BinaryOp::bit_or:
    case ast::BinaryOp::bit_xor:
        result.value = emit_arith_site(op, lhs.value, rhs.value, lhs.type);
        if (result.value.id == 0) {
            result.type.kind = sema::TypeKind::error;
        }
        return result;
    case ast::BinaryOp::lt:
        result.value = emit_binary(TirOpcode::cmp_lt, lhs.value, rhs.value, bool_type());
        return result;
    case ast::BinaryOp::le:
        result.value = emit_binary(TirOpcode::cmp_le, lhs.value, rhs.value, bool_type());
        return result;
    case ast::BinaryOp::gt:
        result.value = emit_binary(TirOpcode::cmp_gt, lhs.value, rhs.value, bool_type());
        return result;
    case ast::BinaryOp::ge:
        result.value = emit_binary(TirOpcode::cmp_ge, lhs.value, rhs.value, bool_type());
        return result;
    case ast::BinaryOp::eq:
        result.value = emit_binary(TirOpcode::cmp_eq, lhs.value, rhs.value, bool_type());
        return result;
    case ast::BinaryOp::not_equal:
        result.value = emit_binary(TirOpcode::cmp_ne, lhs.value, rhs.value, bool_type());
        return result;
    default:
        fail(core::DiagId::lower_unsupported_construct, expr.range);
        result.type.kind = sema::TypeKind::error;
        return result;
    }
}

// ---------------------------------------------------------------------------
// Unary operators, assignment, fields.
// ---------------------------------------------------------------------------

// CEP:WHAT: Lowers unary operators: negation with checked underflow path, not, dereference, address-of, and move.
// CEP:WHY: Integer negation of the minimum value overflows, so it reuses the checked-subtract panic path; move marks an ownership transfer through move_value.
// CEP:STATUS: complete
// CEP:FAILURE: unsupported operators and non-place address-of targets emit lower_unsupported_construct.
// CEP:ASSUMES: deref operands are pointer/reference typed with an element type; addr_of applies to cell-backed locals only.
// CEP:COST: O(1) instructions per operator.
// CEP:EVIDENCE: tests/unit/ir/tir_test.cpp unary and move cases.
// CEP:ID: TIR-137
[[nodiscard]] auto TirBuilder::FunctionState::lower_unary(const ast::Expr& expr) noexcept
    -> ExprResult {
    const auto op = static_cast<ast::UnaryOp>(expr.unary_op);
    const ExprResult operand = lower_expr_at(*expr.lhs, TirType{});
    ExprResult result{};
    result.type = operand.type;
    result.is_void = false;
    if (op == ast::UnaryOp::neg) {
        if (sema::is_floating(operand.type.kind)) {
            result.value = emit_binary(TirOpcode::neg, operand.value, operand.value,
                                       operand.type);
            return result;
        }
        const TirValue zero = emit_const_int(0, operand.type);
        result.value = emit_checked_site(TirOpcode::checked_sub, zero, operand.value,
                                         operand.type, k_panic_overflow);
        return result;
    }
    if (op == ast::UnaryOp::not_) {
        if (operand.type.kind == sema::TypeKind::bool_) {
            result.value = emit_binary(TirOpcode::logical_not, operand.value,
                                       operand.value, bool_type());
            return result;
        }
        result.value = emit_binary(TirOpcode::bit_not, operand.value, operand.value,
                                   operand.type);
        return result;
    }
    if (op == ast::UnaryOp::move_) {
        TirInstruction* instruction = make_instr();
        if (instruction == nullptr) {
            result.type.kind = sema::TypeKind::error;
            return result;
        }
        instruction->opcode = TirOpcode::move_value;
        instruction->result = fresh_value(operand.type);
        instruction->lhs = operand.value;
        append(instruction);
        result.value = instruction->result;
        return result;
    }
    if (op == ast::UnaryOp::deref) {
        if (operand.type.element == nullptr) {
            return lower_unsupported(expr);
        }
        result.type = *operand.type.element;
        result.value = emit_load(operand.value, result.type, 0);
        return result;
    }
    if (op == ast::UnaryOp::addr_of) {
        if (expr.lhs == nullptr || !is_bare_name_expr(*expr.lhs)) {
            return lower_unsupported(expr);
        }
        Binding* binding = find_binding(expr.lhs->name_id);
        if (binding == nullptr || binding->direct) {
            return lower_unsupported(expr);
        }
        TirType ref_type{};
        ref_type.kind = sema::TypeKind::ref_shared;
        ref_type.element = binding->type.element;
        result.type = ref_type;
        result.value = binding->value;
        return result;
    }
    return lower_unsupported(expr);
}

// CEP:WHAT: Lowers plain and compound assignment to a store or a checked read-modify-write into the target cell.
// CEP:WHY: Compound assignment must reuse the checked operators so overflow keeps its defined panic path (TTH-003).
// CEP:STATUS: complete
// CEP:FAILURE: assignment to non-place expressions emits lower_unsupported_construct.
// CEP:ASSUMES: targets are local variables or single-level struct fields of locals backed by cells.
// CEP:COST: O(1) instructions per assignment plus the checked-site branch.
// CEP:EVIDENCE: tests/unit/ir/tir_test.cpp assignment cases.
// CEP:ID: TIR-138
[[nodiscard]] auto TirBuilder::FunctionState::lower_assign(const ast::Expr& expr) noexcept
    -> ExprResult {
    if (expr.lhs == nullptr) {
        return lower_unsupported(expr);
    }
    if (is_bare_name_expr(*expr.lhs)) {
        Binding* binding = find_binding(expr.lhs->name_id);
        if (binding == nullptr || binding->direct) {
            fail(core::DiagId::lower_unsupported_construct, expr.range);
            ExprResult error{};
            error.type.kind = sema::TypeKind::error;
            return error;
        }
        return lower_assign_into(binding->value, binding->type, 0, expr);
    }
    if (expr.lhs->kind == ast::NodeKind::expr_field) {
        const ast::Expr& base = *expr.lhs->lhs;
        if (!is_bare_name_expr(base)) {
            return lower_unsupported(expr);
        }
        Binding* binding = find_binding(base.name_id);
        if (binding == nullptr || binding->direct ||
            binding->type.kind != sema::TypeKind::struct_) {
            return lower_unsupported(expr);
        }
        const std::int64_t offset =
            struct_field_offset(structs, binding->type.name_id, expr.lhs->name_id, nullptr);
        if (offset < 0) {
            return lower_unsupported(expr);
        }
        return lower_assign_into(binding->value, binding->type,
                                 static_cast<std::uint64_t>(offset), expr);
    }
    return lower_unsupported(expr);
}

[[nodiscard]] auto TirBuilder::FunctionState::lower_assign_into(TirValue cell,
                                                                const TirType& struct_type,
                                                                std::uint64_t offset,
                                                                const ast::Expr& expr) noexcept
    -> ExprResult {
    TirType target_type = struct_type;
    if (offset != 0) {
        const StructEntry* entry = find_struct(structs, struct_type.name_id);
        if (entry != nullptr) {
            std::uint32_t index = 0;
            for (std::size_t item = 0; item < entry->field_offsets.size(); ++item) {
                if (entry->field_offsets[item] == offset) {
                    index = static_cast<std::uint32_t>(item);
                    break;
                }
            }
            target_type = entry->field_types[index];
        }
    }
    const auto op = static_cast<ast::AssignOp>(expr.assign_op);
    ExprResult result{};
    result.type.kind = sema::TypeKind::unit;
    if (op == ast::AssignOp::plain) {
        const ExprResult rhs = lower_expr_at(*expr.rhs, target_type);
        if (!rhs.is_void && rhs.value.id != 0) {
            emit_store(cell, rhs.value, offset, 0);
        }
        return result;
    }
    const auto binary_op = static_cast<ast::BinaryOp>(
        op == ast::AssignOp::sub ? ast::BinaryOp::sub
        : op == ast::AssignOp::mul ? ast::BinaryOp::mul
        : op == ast::AssignOp::div ? ast::BinaryOp::div
        : op == ast::AssignOp::rem ? ast::BinaryOp::rem
        : op == ast::AssignOp::bit_and ? ast::BinaryOp::bit_and
        : op == ast::AssignOp::bit_or ? ast::BinaryOp::bit_or
        : op == ast::AssignOp::bit_xor ? ast::BinaryOp::bit_xor
        : op == ast::AssignOp::shl ? ast::BinaryOp::shl
        : op == ast::AssignOp::shr ? ast::BinaryOp::shr
                                   : ast::BinaryOp::add);
    const TirValue current = emit_load(cell, target_type, offset);
    const ExprResult rhs = lower_expr_at(*expr.rhs, target_type);
    if (current.id == 0 || rhs.is_void || rhs.value.id == 0) {
        result.type.kind = sema::TypeKind::error;
        return result;
    }
    const TirValue updated = emit_arith_site(binary_op, current, rhs.value, target_type);
    if (updated.id == 0) {
        fail(core::DiagId::lower_unsupported_construct, expr.range);
        result.type.kind = sema::TypeKind::error;
        return result;
    }
    emit_store(cell, updated, offset, 0);
    return result;
}

[[nodiscard]] auto TirBuilder::FunctionState::lower_field(const ast::Expr& expr) noexcept
    -> ExprResult {
    if (expr.lhs == nullptr || !is_bare_name_expr(*expr.lhs)) {
        return lower_unsupported(expr);
    }
    Binding* binding = find_binding(expr.lhs->name_id);
    if (binding == nullptr || binding->type.kind != sema::TypeKind::struct_) {
        return lower_unsupported(expr);
    }
    std::uint32_t field_index = 0;
    const std::int64_t offset =
        struct_field_offset(structs, binding->type.name_id, expr.name_id, &field_index);
    if (offset < 0) {
        fail(core::DiagId::name_undefined, expr.range);
        ExprResult error{};
        error.type.kind = sema::TypeKind::error;
        return error;
    }
    const StructEntry* entry = find_struct(structs, binding->type.name_id);
    ExprResult result{};
    result.type = entry->field_types[field_index];
    result.is_void = false;
    result.value = emit_load(binding->value, result.type,
                             static_cast<std::uint64_t>(offset));
    return result;
}

// ---------------------------------------------------------------------------
// Calls, intrinsics, method calls, casts.
// ---------------------------------------------------------------------------

[[nodiscard]] auto TirBuilder::FunctionState::find_function(std::uint32_t name_id) const noexcept
    -> const FunctionEntry* {
    for (const FunctionEntry& entry : functions) {
        if (entry.name_id == name_id) {
            return &entry;
        }
    }
    return nullptr;
}

// CEP:WHAT: Lowers call arguments, mapping string-literal messages to zero constants for the panic intrinsic.
// CEP:WHY: panic takes a message the 0.1 TIR cannot represent; the call still lowers with a deterministic zero argument while scalar arguments keep their values.
// CEP:STATUS: complete
// CEP:FAILURE: non-scalar, non-string arguments emit lower_unsupported_construct.
// CEP:ASSUMES: used only for the panic intrinsic; ordinary calls lower arguments normally.
// CEP:COST: O(arguments).
// CEP:EVIDENCE: tests/unit/ir/tir_test.cpp panic-call case.
// CEP:ID: TIR-139
[[nodiscard]] auto TirBuilder::FunctionState::lower_panic_arg(const ast::Expr& expr) noexcept
    -> ExprResult {
    if (expr.kind == ast::NodeKind::expr_literal) {
        const std::uint32_t base =
            expr.literal_kind <= 15U
                ? 0U
                : (expr.literal_kind & sema::builtin::kLiteralBaseInteger);
        const bool is_string = base == sema::builtin::kLiteralBaseString;
        if (!is_string) {
            return lower_literal(expr, TirType{});
        }
        TirType type{};
        type.kind = sema::TypeKind::i32;
        ExprResult result{};
        result.type = type;
        result.is_void = false;
        result.value = emit_const_int(0, type);
        return result;
    }
    return lower_expr_at(expr, TirType{});
}

// CEP:WHAT: Lowers intrinsic call forms: panic(x) to the reserved tether_panic extern, size_of/align_of to layout constants, and borrow-family calls to the value identity.
// CEP:WHY: The intrinsics have fixed TIR shapes (k_callee_tether_panic, const_int layout constants, identity) that ordinary call lowering must not disturb.
// CEP:STATUS: complete
// CEP:FAILURE: unknown intrinsic names and missing type arguments emit name_undefined or lower_unsupported_construct.
// CEP:ASSUMES: the generic type of size_of::<T>() rides as_type on the call or its callee; a single value argument names the measured type.
// CEP:COST: O(arguments) plus one instruction.
// CEP:EVIDENCE: tests/unit/ir/tir_test.cpp intrinsic cases.
// CEP:ID: TIR-140
[[nodiscard]] auto TirBuilder::FunctionState::lower_intrinsic_call(
    const ast::Expr& expr, std::string_view callee_text) noexcept -> ExprResult {
    if (callee_text == "panic") {
        std::vector<TirValue> args{};
        for (std::uint32_t index = 0; index < expr.arg_count; ++index) {
            if (expr.args[index] == nullptr) {
                continue;
            }
            const ExprResult arg = lower_panic_arg(*expr.args[index]);
            if (arg.is_void || arg.value.id == 0) {
                ExprResult error{};
                error.type.kind = sema::TypeKind::error;
                return error;
            }
            args.push_back(arg.value);
        }
        ExprResult result{};
        result.type.kind = sema::TypeKind::unit;
        result.is_void = true;
        TirType unit_type{};
        result.value = emit_call_extern(k_callee_tether_panic, args.empty() ? nullptr : args.data(),
                                        static_cast<std::uint32_t>(args.size()), unit_type);
        return result;
    }
    if (callee_text == "size_of" || callee_text == "align_of") {
        const bool want_size = callee_text == "size_of";
        const ast::TypeExpr* type_expr = expr.as_type != nullptr ? expr.as_type
                                                                 : (expr.callee != nullptr
                                                                        ? expr.callee->as_type
                                                                        : nullptr);
        TirType measured{};
        if (type_expr != nullptr) {
            measured = resolve_type(type_expr);
        } else if (expr.arg_count == 1 && expr.args[0] != nullptr) {
            const ExprResult arg = lower_expr_at(*expr.args[0], TirType{});
            if (arg.is_void || arg.value.id == 0) {
                ExprResult error{};
                error.type.kind = sema::TypeKind::error;
                return error;
            }
            measured = arg.type;
        } else {
            fail(core::DiagId::type_unknown, expr.range);
            ExprResult error{};
            error.type.kind = sema::TypeKind::error;
            return error;
        }
        const std::uint64_t constant =
            want_size ? tir_type_size(measured, structs, 0) : tir_type_align(measured, structs, 0);
        TirType usize_type{};
        usize_type.kind = sema::TypeKind::usize;
        ExprResult result{};
        result.type = usize_type;
        result.is_void = false;
        result.value = emit_const_int(constant, usize_type);
        return result;
    }
    for (const char* borrow_text : k_borrow_methods) {
        if (callee_text != borrow_text) {
            continue;
        }
        if (expr.arg_count != 1 || expr.args[0] == nullptr) {
            return lower_unsupported(expr);
        }
        const ExprResult arg = lower_expr_at(*expr.args[0], TirType{});
        if (arg.is_void || arg.value.id == 0) {
            ExprResult error{};
            error.type.kind = sema::TypeKind::error;
            return error;
        }
        ExprResult result{};
        result.value = arg.value;
        result.type = arg.type;
        result.is_void = false;
        return result;
    }
    fail(core::DiagId::name_undefined, expr.range);
    ExprResult error{};
    error.type.kind = sema::TypeKind::error;
    return error;
}

// CEP:WHAT: Lowers a direct call to a module function or an extern "C" declaration.
// CEP:WHY: Module calls carry callee_id = index into TirModule.functions; extern declarations carry callee_id = position in the extern table from 1; both keep argument evaluation in source order.
// CEP:STATUS: complete
// CEP:FAILURE: unknown callees emit name_undefined; arity mismatches emit type_mismatch.
// CEP:ASSUMES: the module function table and extern table were registered in declaration order before lowering.
// CEP:COST: O(arguments) plus one call instruction.
// CEP:EVIDENCE: tests/unit/ir/tir_test.cpp extern and direct-call cases.
// CEP:ID: TIR-141
[[nodiscard]] auto TirBuilder::FunctionState::lower_call(const ast::Expr& expr) noexcept
    -> ExprResult {
    if (expr.callee == nullptr ||
        (expr.callee->kind != ast::NodeKind::expr_ident &&
         expr.callee->kind != ast::NodeKind::expr_path)) {
        return lower_unsupported(expr);
    }
    const FunctionEntry* callee = find_function(expr.callee->name_id);
    if (callee == nullptr) {
        return lower_intrinsic_call(expr, resolve_text(expr.callee->name_id));
    }
    if (expr.arg_count != static_cast<std::uint32_t>(callee->param_types.size())) {
        fail(core::DiagId::type_mismatch, expr.range);
        ExprResult error{};
        error.type.kind = sema::TypeKind::error;
        return error;
    }
    TirValue* args = expr.arg_count == 0
                         ? nullptr
                         : static_cast<TirValue*>(arena->allocate(
                               sizeof(TirValue) * expr.arg_count, alignof(TirValue)));
    if (expr.arg_count != 0 && args == nullptr) {
        arena_failed = true;
        ExprResult error{};
        error.type.kind = sema::TypeKind::error;
        return error;
    }
    for (std::uint32_t index = 0; index < expr.arg_count; ++index) {
        const ExprResult arg = lower_expr_at(*expr.args[index], callee->param_types[index]);
        new (args + index) TirValue{arg.value};
    }
    ExprResult result{};
    result.type = callee->return_type;
    result.is_void = result.type.kind == sema::TypeKind::unit;
    const std::uint32_t callee_id =
        callee->is_extern ? callee->extern_callee_id : callee->index;
    const TirOpcode opcode = callee->is_extern ? TirOpcode::call_extern : TirOpcode::call_direct;
    result.value = emit_call_shape(opcode, callee_id, args, expr.arg_count, callee->return_type);
    return result;
}

// CEP:WHAT: Lowers method calls: wrapping arithmetic without panic paths and the borrow family as the receiver value identity.
// CEP:WHY: Wrapping methods are the documented unchecked forms; borrow/borrow_mut/reborrow return references already carried by the receiver value, so they add no instruction.
// CEP:STATUS: complete
// CEP:FAILURE: unrecognized methods emit lower_unsupported_construct.
// CEP:ASSUMES: expr_method_call uses callee=receiver, name_id=method text, args[0]=operand.
// CEP:COST: O(1) instructions per recognized method.
// CEP:EVIDENCE: tests/unit/ir/tir_test.cpp wrapping and borrow cases.
// CEP:ID: TIR-142
[[nodiscard]] auto TirBuilder::FunctionState::lower_method_call(const ast::Expr& expr) noexcept
    -> ExprResult {
    if (expr.callee == nullptr) {
        return lower_unsupported(expr);
    }
    const std::string_view method = resolve_text(expr.name_id);
    if (expr.arg_count == 0 && expr.args == nullptr) {
        for (const char* borrow_text : k_borrow_methods) {
            if (method != borrow_text) {
                continue;
            }
            const ExprResult receiver = lower_expr_at(*expr.callee, TirType{});
            if (receiver.is_void || receiver.value.id == 0) {
                ExprResult error{};
                error.type.kind = sema::TypeKind::error;
                return error;
            }
            ExprResult result{};
            result.value = receiver.value;
            result.type = receiver.type;
            result.is_void = false;
            return result;
        }
    }
    if (expr.arg_count != 1 || expr.args == nullptr || expr.args[0] == nullptr) {
        return lower_unsupported(expr);
    }
    for (const MethodMapping& mapping : k_wrapping_methods) {
        if (method != mapping.text) {
            continue;
        }
        const ExprResult receiver = lower_expr_at(*expr.callee, TirType{});
        const ExprResult operand = lower_expr_at(*expr.args[0], receiver.type);
        ExprResult result{};
        result.type = receiver.type;
        result.is_void = false;
        result.value = emit_binary(mapping.opcode, receiver.value, operand.value,
                                   receiver.type);
        return result;
    }
    return lower_unsupported(expr);
}

// CEP:WHAT: Lowers explicit casts between integer widths, integers and pointers, and references to raw pointers.
// CEP:WHY: Every conversion is explicit in Tether (TTH-003); the cast opcodes carry the source and target kinds emission needs.
// CEP:STATUS: complete
// CEP:FAILURE: casts with no documented TIR shape emit lower_unsupported_construct.
// CEP:ASSUMES: as_type carries the target type; narrowing goes through cast_trunc, widening through cast_extend.
// CEP:COST: one instruction per cast.
// CEP:EVIDENCE: tests/unit/ir/tir_test.cpp cast cases.
// CEP:ID: TIR-143
[[nodiscard]] auto TirBuilder::FunctionState::lower_cast(const ast::Expr& expr) noexcept
    -> ExprResult {
    if (expr.as_type == nullptr || expr.lhs == nullptr) {
        return lower_unsupported(expr);
    }
    const ExprResult operand = lower_expr_at(*expr.lhs, TirType{});
    const TirType target = resolve_type(expr.as_type);
    ExprResult result{};
    result.type = target;
    result.is_void = false;
    const sema::TypeKind source_kind = operand.type.kind;
    if (sema::is_integer(source_kind) && sema::is_integer(target.kind)) {
        const std::uint64_t source_width = sema::bit_width(source_kind);
        const std::uint64_t target_width = sema::bit_width(target.kind);
        if (target_width < source_width) {
            result.value = emit_binary(TirOpcode::cast_trunc, operand.value,
                                       operand.value, target);
        } else {
            result.value = emit_binary(TirOpcode::cast_extend, operand.value,
                                       operand.value, target);
        }
        return result;
    }
    if (sema::is_integer(source_kind) && target.kind == sema::TypeKind::raw_ptr) {
        result.value = emit_binary(TirOpcode::cast_inttoptr, operand.value,
                                   operand.value, target);
        return result;
    }
    if (source_kind == sema::TypeKind::raw_ptr && sema::is_integer(target.kind)) {
        result.value = emit_binary(TirOpcode::cast_ptrtoint, operand.value,
                                   operand.value, target);
        return result;
    }
    if ((source_kind == sema::TypeKind::ref_shared ||
         source_kind == sema::TypeKind::ref_mut) &&
        target.kind == sema::TypeKind::raw_ptr) {
        result.value = emit_binary(TirOpcode::cast_bitcast, operand.value,
                                   operand.value, target);
        return result;
    }
    return lower_unsupported(expr);
}

}  // namespace tether::ir
