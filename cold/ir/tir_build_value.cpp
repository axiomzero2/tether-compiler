// CEP:FILE: cold/ir/tir_build_value.cpp
// CEP:WHAT: TirBuilder value lowering: scalar literal constants through both literal-kind encodings, identifier and path reads from the binding table, direct and extern calls, the panic/size_of/align_of/borrow intrinsics, wrapping method calls, and explicit casts.
// CEP:WHY: Every value-producing leaf must land on one deterministic TIR constant, load, or call shape (TTH-005 section 32), and the literal-kind encoding is shared with sema::names.hpp so parser and lowering agree on every literal's type.
// CEP:CLASS: CEP-1
// CEP:STATUS: complete
// CEP:FAILURE: unknown names emit name_undefined; literal kinds matching no convention emit type_no_inference; unknown intrinsics and undocumented casts emit lower_unsupported_construct; call arity mismatches emit type_mismatch; every failure is a counted diagnostic.
// CEP:ASSUMES: the type checker accepted the expression; literal_kind carries either a scalar sema::TypeKind (0 = context-typed) or the base|suffix<<8 encoding of sema::names.hpp; expr_method_call uses callee=receiver and name_id=method text.
// CEP:COST: O(expression size) with one arena allocation per instruction; calls keep argument evaluation in source order.
// CEP:EVIDENCE: tests/unit/ir/tir_test.cpp literal, identifier, call, intrinsic, wrapping, and cast cases.

#include "tether/ir/tir.hpp"

#include <cstddef>
#include <cstring>
#include <string_view>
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

// Integer suffix bit widths select the typed constant kinds below; the tiers
// come from lexer::suffix_bit_width.
constexpr std::uint32_t k_suffix_width_8 = 8U;
constexpr std::uint32_t k_suffix_width_16 = 16U;
constexpr std::uint32_t k_suffix_width_32 = 32U;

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
        case k_suffix_width_8:
            *direct_kind = is_signed ? sema::TypeKind::i8 : sema::TypeKind::u8;
            return true;
        case k_suffix_width_16:
            *direct_kind = is_signed ? sema::TypeKind::i16 : sema::TypeKind::u16;
            return true;
        case k_suffix_width_32:
            *direct_kind = is_signed ? sema::TypeKind::i32 : sema::TypeKind::u32;
            return true;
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
// Literal and identifier lowering.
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

// CEP:WHAT: Lowers an identifier or path expression to its binding's value, loading cell-backed bindings and reusing direct values.
// CEP:WHY: Name reads are the leaf of most expressions; mutable bindings live in entry cells while immutable ones carry their value directly, and both resolve through one binding table.
// CEP:STATUS: complete
// CEP:FAILURE: unknown names emit name_undefined and return the error kind.
// CEP:ASSUMES: the parser emits bare identifiers as expr_path (with self as the one expr_ident spelling); enclosing statements registered the binding.
// CEP:COST: O(scope depth) for the binding lookup plus one load for cell-backed bindings.
// CEP:EVIDENCE: tests/unit/ir/tir_test.cpp identifier and binding cases.
// CEP:ID: TIR-145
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
// Calls, intrinsics, method calls, casts.
// ---------------------------------------------------------------------------

// CEP:WHAT: Looks up one declared function entry by name id.
// CEP:WHY: Direct-call lowering must distinguish module functions from intrinsics through one table lookup.
// CEP:STATUS: complete
// CEP:FAILURE: returns nullptr when the name matches no declaration; callers fall back to intrinsic lowering or diagnostics.
// CEP:ASSUMES: the function table was registered in declaration order before body lowering.
// CEP:COST: O(functions) per lookup.
// CEP:EVIDENCE: tests/unit/ir/tir_test.cpp direct-call cases.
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
