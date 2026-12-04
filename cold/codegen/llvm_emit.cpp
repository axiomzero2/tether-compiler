// CEP:FILE: cold/codegen/llvm_emit.cpp
// CEP:WHAT: LlvmEmitter implementation: per-opcode TIR instruction lowering with the checked-arithmetic aux protocol, the atomic-ordering mapping, and the deterministic instruction walk.
// CEP:WHY: LLVM owns optimization; Tether emits valid LLVM IR honoring the frozen TIR contract of include/tether/ir/tir.hpp (TTH-005 section 32, TTH-003 section 17).
// CEP:CLASS: CEP-1
// CEP:STATUS: complete
// CEP:FAILURE: emits lower_unsupported_construct through the emitter sink on unknown opcodes or missing operands and returns false; each failure advances the emitter error count.
// CEP:ASSUMES: LLVM 23.1.x static libraries; the TIR contract holds (checked_* carry result+aux, cond_branch encodes true edge in target_block and false edge in rhs.id, ret values ride args, load/store offsets and alloca sizes ride const_bits, result-cell allocas carry k_flag_result_cell with one store per incoming edge).
// CEP:COST: O(1) per instruction.
// CEP:EVIDENCE: per-opcode and atomic cases of tests/unit/codegen/codegen_test.cpp.
// CEP:DETERMINISM: identical TirModule plus identical resolver text yields byte-identical textual IR: blocks named b<index>, no addresses or timestamps printed.

#include "tether/codegen/llvm_emit_internal.hpp"

#include "llvm/ADT/SmallVector.h"
#include "llvm/IR/DerivedTypes.h"

namespace tether::codegen {

namespace {

// Tether atomic-ordering byte vocabulary (the TIR encoder): monotonic=0,
// acquire=1, release=2, acquire-release=3, sequentially-consistent=4.
constexpr std::uint8_t k_atomic_acquire_encoded = 1U;
constexpr std::uint8_t k_atomic_release_encoded = 2U;
constexpr std::uint8_t k_atomic_acqrel_encoded = 3U;
constexpr std::uint8_t k_atomic_seqcst_encoded = 4U;

// atomic_rmw flags carry the llvm::AtomicRMWInst::BinOp vocabulary in bits
// 8..15 (tir.hpp k_atomic_op_shift and k_atomic_op_mask); the encoded 0 is
// Xchg and keeps the initializer default in the lowering chain below.
constexpr std::uint32_t k_atomic_binop_add = 1U;
constexpr std::uint32_t k_atomic_binop_sub = 2U;
constexpr std::uint32_t k_atomic_binop_and = 3U;
constexpr std::uint32_t k_atomic_binop_or = 4U;
constexpr std::uint32_t k_atomic_binop_xor = 5U;

// Scalar bit widths and the inline capacity of the per-call argument vectors.
constexpr unsigned k_eight_bit_width = 8U;
constexpr unsigned k_thirty_two_bit_width = 32U;
constexpr unsigned k_sixty_four_bit_width = 64U;
constexpr unsigned k_call_args_inline = 8U;

}  // namespace

// ---------------------------------------------------------------------------
// Instruction lowering.
// ---------------------------------------------------------------------------

// CEP:WHAT: Maps the TIR atomic-ordering byte (monotonic=0 .. seqcst=4) onto llvm::AtomicOrdering.
// CEP:WHY: Atomic load, store, rmw, and fence lowering share one ordering vocabulary.
// CEP:STATUS: complete
// CEP:FAILURE: returns Monotonic for unknown encodings, the LLVM default for relaxed access.
// CEP:ASSUMES: the TIR encoder emits the documented byte values (see k_atomic_*_encoded constants).
// CEP:COST: O(1) per atomic instruction.
// CEP:EVIDENCE: atomic cases of tests/unit/codegen/codegen_test.cpp.
[[nodiscard]] auto atomic_ordering_of(std::uint8_t encoded) noexcept -> llvm::AtomicOrdering {
    switch (encoded) {
    case k_atomic_acquire_encoded:
        return llvm::AtomicOrdering::Acquire;
    case k_atomic_release_encoded:
        return llvm::AtomicOrdering::Release;
    case k_atomic_acqrel_encoded:
        return llvm::AtomicOrdering::AcquireRelease;
    case k_atomic_seqcst_encoded:
        return llvm::AtomicOrdering::SequentiallyConsistent;
    default:
        return llvm::AtomicOrdering::Monotonic;
    }
}

// CEP:WHAT: Lowers one TIR instruction onto LLVM IR per the documented opcode contract.
// CEP:WHY: Every opcode has a fixed lowering shape; checked arithmetic produces result plus aux flag pairs feeding panic edges emitted by the TIR itself.
// CEP:STATUS: complete
// CEP:FAILURE: emits lower_unsupported_construct for unknown opcodes or missing operands.
// CEP:ASSUMES: operand values were defined by earlier instructions in the same function.
// CEP:COST: O(1) per instruction.
// CEP:EVIDENCE: per-opcode cases of tests/unit/codegen/codegen_test.cpp.
// CEP:ID: CODEGEN-012
[[nodiscard]] auto ModuleBuilder::emit_instruction(const ir::TirInstruction& instruction) noexcept -> bool {
    using ir::TirOpcode;
    llvm::Type* result_type = lowerer_.value_type(instruction.result.type);
    const bool has_result = instruction.result.id != 0U
        && instruction.result.type.kind != sema::TypeKind::unit
        && instruction.result.type.kind != sema::TypeKind::never;
    llvm::Value* lhs = instruction.lhs.id != 0U ? value_for(instruction.lhs.id) : nullptr;
    llvm::Value* rhs = instruction.rhs.id != 0U ? value_for(instruction.rhs.id) : nullptr;
    llvm::Value* produced = nullptr;
    switch (instruction.opcode) {
    case TirOpcode::const_int: {
        llvm::Type* int_type = result_type != nullptr
            ? result_type : llvm::IntegerType::get(context_, k_sixty_four_bit_width);
        produced = llvm::ConstantInt::get(int_type, instruction.const_bits, true);
        break;
    }
    case TirOpcode::const_float: {
        // const_bits carries the IEEE-754 binary64 bit pattern (TIR contract).
        llvm::APInt bits(k_sixty_four_bit_width, instruction.const_bits);
        llvm::APFloat value(llvm::APFloat::IEEEdouble(), bits);
        llvm::Type* float_type = result_type != nullptr ? result_type
                                                        : llvm::Type::getDoubleTy(context_);
        if (float_type->isFloatTy()) {
            value = llvm::APFloat(static_cast<float>(value.convertToDouble()));
        }
        produced = llvm::ConstantFP::get(float_type, value);
        break;
    }
    case TirOpcode::const_bool:
        produced = llvm::ConstantInt::get(llvm::IntegerType::get(context_, 1U),
                                          instruction.const_bits != 0U ? 1U : 0U);
        break;
    case TirOpcode::const_char:
        produced = llvm::ConstantInt::get(
            llvm::IntegerType::get(context_, k_thirty_two_bit_width),
            static_cast<std::uint64_t>(instruction.const_bits));
        break;
    case TirOpcode::alloca_stack: {
        llvm::Type* pointee = type_of(instruction.result.type);
        if (pointee == nullptr || !pointee->isSized()) {
            // Byte-sized storage from the const_bits size keeps opaque aggregates addressable.
            pointee = llvm::ArrayType::get(
                llvm::IntegerType::get(context_, k_eight_bit_width),
                instruction.const_bits != 0U ? instruction.const_bits : 1U);
        }
        produced = builder_.CreateAlloca(pointee, nullptr, "slot");
        if ((instruction.flags & ir::k_flag_result_cell) != 0U) {
            if (auto* cell = llvm::dyn_cast<llvm::AllocaInst>(produced)) {
                cell_allocas_.insert_or_assign(instruction.result.id, cell);
            }
        }
        break;
    }
    case TirOpcode::alloca_static:
        produced = new llvm::GlobalVariable(*llvm_module_, type_of(instruction.result.type), false,
                                            llvm::GlobalValue::InternalLinkage,
                                            llvm::Constant::getNullValue(type_of(instruction.result.type)),
                                            "static_slot");
        break;
    case TirOpcode::load: {
        if (lhs == nullptr) {
            emit_diag(core::DiagId::lower_unsupported_construct);
            return false;
        }
        llvm::Value* address = lhs;
        if (instruction.const_bits != 0U) {
            address = builder_.CreateConstInBoundsGEP1_64(
                llvm::Type::getInt8Ty(context_), lhs, instruction.const_bits);
        }
        llvm::LoadInst* load = builder_.CreateLoad(result_type != nullptr ? result_type
                                                                          : llvm::Type::getInt8Ty(context_),
                                                   address);
        load->setAlignment(llvm::Align(lowerer_.value_alignment(instruction.result.type)));
        if (cell_allocas_.count(instruction.lhs.id) != 0U) {
            cell_loads_.emplace_back(load, instruction.lhs.id);
        }
        produced = load;
        break;
    }
    case TirOpcode::store: {
        if (lhs == nullptr || rhs == nullptr) {
            emit_diag(core::DiagId::lower_unsupported_construct);
            return false;
        }
        llvm::Value* address = lhs;
        if (instruction.const_bits != 0U) {
            address = builder_.CreateConstInBoundsGEP1_64(
                llvm::Type::getInt8Ty(context_), lhs, instruction.const_bits);
        }
        llvm::StoreInst* store = builder_.CreateStore(rhs, address);
        store->setAlignment(llvm::Align(lowerer_.value_alignment(instruction.lhs.type)));
        if ((instruction.flags & ir::k_flag_result_store) != 0U) {
            cell_stores_.emplace_back(store, instruction.lhs.id);
        }
        break;
    }
    case TirOpcode::add:
    case TirOpcode::sub:
    case TirOpcode::mul: {
        // Plain arithmetic is float-only per the TIR contract; integers use checked or wrapping forms.
        if (result_type != nullptr && result_type->isFloatingPointTy()) {
            if (instruction.opcode == TirOpcode::add) {
                produced = builder_.CreateFAdd(lhs, rhs);
            } else if (instruction.opcode == TirOpcode::sub) {
                produced = builder_.CreateFSub(lhs, rhs);
            } else {
                produced = builder_.CreateFMul(lhs, rhs);
            }
        } else {
            emit_diag(core::DiagId::lower_unsupported_construct);
            return false;
        }
        break;
    }
    case TirOpcode::div:
    case TirOpcode::rem:
        produced = instruction.opcode == TirOpcode::div ? builder_.CreateFDiv(lhs, rhs)
                                                        : builder_.CreateFRem(lhs, rhs);
        break;
    case TirOpcode::checked_add:
    case TirOpcode::checked_sub:
    case TirOpcode::checked_mul: {
        const llvm::Intrinsic::ID intrinsic = overflow_intrinsic(instruction.lhs.type.kind, instruction.opcode);
        if (intrinsic == llvm::Intrinsic::not_intrinsic || lhs == nullptr || rhs == nullptr) {
            emit_diag(core::DiagId::lower_unsupported_construct);
            return false;
        }
        llvm::Function* fn = llvm::Intrinsic::getOrInsertDeclaration(llvm_module_.get(), intrinsic,
                                                                     {lhs->getType()});
        llvm::Value* pair = builder_.CreateCall(fn, {lhs, rhs});
        produced = builder_.CreateExtractValue(pair, 0U);
        if (instruction.aux.id != 0U) {
            llvm::Value* flag = builder_.CreateExtractValue(pair, 1U);
            define_value(instruction.aux.id, flag);
        }
        break;
    }
    case TirOpcode::checked_div:
    case TirOpcode::checked_rem: {
        if (lhs == nullptr || rhs == nullptr) {
            emit_diag(core::DiagId::lower_unsupported_construct);
            return false;
        }
        const bool signed_arith = is_signed_kind(instruction.lhs.type.kind);
        produced = instruction.opcode == TirOpcode::checked_div
            ? (signed_arith ? builder_.CreateSDiv(lhs, rhs) : builder_.CreateUDiv(lhs, rhs))
            : (signed_arith ? builder_.CreateSRem(lhs, rhs) : builder_.CreateURem(lhs, rhs));
        // The aux flag (divisor-is-zero) was emitted by the TIR as a comparison;
        // nothing extra is required here.
        break;
    }
    case TirOpcode::checked_shl:
    case TirOpcode::checked_shr: {
        if (lhs == nullptr || rhs == nullptr) {
            emit_diag(core::DiagId::lower_unsupported_construct);
            return false;
        }
        const bool signed_arith = is_signed_kind(instruction.lhs.type.kind);
        produced = instruction.opcode == TirOpcode::checked_shl
            ? builder_.CreateShl(lhs, rhs)
            : (signed_arith ? builder_.CreateAShr(lhs, rhs) : builder_.CreateLShr(lhs, rhs));
        break;
    }
    case TirOpcode::wrapping_add:
        produced = builder_.CreateAdd(lhs, rhs);
        break;
    case TirOpcode::wrapping_sub:
        produced = builder_.CreateSub(lhs, rhs);
        break;
    case TirOpcode::wrapping_mul:
        produced = builder_.CreateMul(lhs, rhs);
        break;
    case TirOpcode::wrapping_shl:
        produced = builder_.CreateShl(lhs, rhs);
        break;
    case TirOpcode::wrapping_shr:
        produced = is_signed_kind(instruction.lhs.type.kind) ? builder_.CreateAShr(lhs, rhs)
                                                             : builder_.CreateLShr(lhs, rhs);
        break;
    case TirOpcode::bit_and:
        produced = builder_.CreateAnd(lhs, rhs);
        break;
    case TirOpcode::bit_or:
        produced = builder_.CreateOr(lhs, rhs);
        break;
    case TirOpcode::bit_xor:
        produced = builder_.CreateXor(lhs, rhs);
        break;
    case TirOpcode::shift_left:
        produced = builder_.CreateShl(lhs, rhs);
        break;
    case TirOpcode::shift_right:
        produced = is_signed_kind(instruction.lhs.type.kind) ? builder_.CreateAShr(lhs, rhs)
                                                             : builder_.CreateLShr(lhs, rhs);
        break;
    case TirOpcode::cmp_eq:
        produced = builder_.CreateICmpEQ(lhs, rhs);
        break;
    case TirOpcode::cmp_ne:
        produced = builder_.CreateICmpNE(lhs, rhs);
        break;
    case TirOpcode::cmp_lt:
        produced = is_signed_kind(instruction.lhs.type.kind) ? builder_.CreateICmpSLT(lhs, rhs)
                                                             : builder_.CreateICmpULT(lhs, rhs);
        break;
    case TirOpcode::cmp_le:
        produced = is_signed_kind(instruction.lhs.type.kind) ? builder_.CreateICmpSLE(lhs, rhs)
                                                             : builder_.CreateICmpULE(lhs, rhs);
        break;
    case TirOpcode::cmp_gt:
        produced = is_signed_kind(instruction.lhs.type.kind) ? builder_.CreateICmpSGT(lhs, rhs)
                                                             : builder_.CreateICmpUGT(lhs, rhs);
        break;
    case TirOpcode::cmp_ge:
        produced = is_signed_kind(instruction.lhs.type.kind) ? builder_.CreateICmpSGE(lhs, rhs)
                                                             : builder_.CreateICmpUGE(lhs, rhs);
        break;
    case TirOpcode::logical_and:
        produced = builder_.CreateAnd(lhs, rhs);
        break;
    case TirOpcode::logical_or:
        produced = builder_.CreateOr(lhs, rhs);
        break;
    case TirOpcode::logical_not:
        produced = builder_.CreateNot(lhs);
        break;
    case TirOpcode::bit_not:
        produced = builder_.CreateNot(lhs);
        break;
    case TirOpcode::neg:
        produced = result_type != nullptr && result_type->isFloatingPointTy()
            ? builder_.CreateFNeg(lhs) : builder_.CreateNeg(lhs);
        break;
    case TirOpcode::select:
        produced = builder_.CreateSelect(lhs, rhs, value_for(instruction.target_block));
        break;
    case TirOpcode::branch: {
        llvm::BasicBlock* target = blocks_[instruction.target_block];
        if (target == nullptr) {
            emit_diag(core::DiagId::lower_unsupported_construct);
            return false;
        }
        builder_.CreateBr(target);
        break;
    }
    case TirOpcode::cond_branch: {
        llvm::BasicBlock* true_edge = blocks_[instruction.target_block];
        llvm::BasicBlock* false_edge = blocks_[instruction.rhs.id];
        if (lhs == nullptr || true_edge == nullptr || false_edge == nullptr) {
            emit_diag(core::DiagId::lower_unsupported_construct);
            return false;
        }
        builder_.CreateCondBr(lhs, true_edge, false_edge);
        break;
    }
    case TirOpcode::unreachable:
        builder_.CreateUnreachable();
        break;
    case TirOpcode::call_direct: {
        llvm::Function* callee = instruction.callee_id < function_table_.size()
            ? function_table_[instruction.callee_id] : nullptr;
        if (callee == nullptr) {
            emit_diag(core::DiagId::lower_unsupported_construct);
            return false;
        }
        llvm::SmallVector<llvm::Value*, k_call_args_inline> args;
        for (std::uint32_t arg = 0; arg < instruction.arg_count; ++arg) {
            llvm::Value* operand = value_for(instruction.args[arg].id);
            if (operand == nullptr) {
                emit_diag(core::DiagId::lower_unsupported_construct);
                return false;
            }
            args.push_back(operand);
        }
        produced = builder_.CreateCall(callee, args);
        break;
    }
    case TirOpcode::call_indirect: {
        llvm::FunctionType* callee_type = result_type != nullptr && result_type->isVoidTy()
            ? llvm::FunctionType::get(llvm::Type::getVoidTy(context_), {}, false)
            : llvm::FunctionType::get(result_type != nullptr ? result_type
                                                             : llvm::Type::getInt32Ty(context_),
                                      {}, false);
        produced = builder_.CreateCall(callee_type, lhs, {});
        break;
    }
    case TirOpcode::call_extern: {
        // callee_id 0 is tether_panic; externs number from 1 in declaration order.
        llvm::Function* callee = instruction.callee_id == ir::k_callee_tether_panic
            ? panic_fn_
            : (instruction.callee_id < extern_table_.size() ? extern_table_[instruction.callee_id] : nullptr);
        if (callee == nullptr) {
            emit_diag(core::DiagId::lower_unsupported_construct);
            return false;
        }
        llvm::SmallVector<llvm::Value*, k_call_args_inline> args;
        for (std::uint32_t arg = 0; arg < instruction.arg_count; ++arg) {
            llvm::Value* operand = value_for(instruction.args[arg].id);
            if (operand == nullptr) {
                emit_diag(core::DiagId::lower_unsupported_construct);
                return false;
            }
            args.push_back(operand);
        }
        produced = builder_.CreateCall(callee, args);
        break;
    }
    case TirOpcode::ret: {
        if (instruction.arg_count != 0U && instruction.args != nullptr) {
            llvm::Value* operand = value_for(instruction.args[0].id);
            if (operand == nullptr) {
                emit_diag(core::DiagId::lower_unsupported_construct);
                return false;
            }
            builder_.CreateRet(operand);
        } else {
            builder_.CreateRetVoid();
        }
        break;
    }
    case TirOpcode::cast_bitcast:
        produced = builder_.CreateBitCast(lhs, result_type);
        break;
    case TirOpcode::cast_trunc:
        produced = builder_.CreateTrunc(lhs, result_type);
        break;
    case TirOpcode::cast_extend:
        produced = is_signed_kind(instruction.lhs.type.kind) ? builder_.CreateSExt(lhs, result_type)
                                                             : builder_.CreateZExt(lhs, result_type);
        break;
    case TirOpcode::cast_inttoptr:
        produced = builder_.CreateIntToPtr(lhs, result_type);
        break;
    case TirOpcode::cast_ptrtoint:
        produced = builder_.CreatePtrToInt(lhs, result_type);
        break;
    case TirOpcode::atomic_load: {
        llvm::LoadInst* load = builder_.CreateLoad(result_type != nullptr ? result_type
                                                                          : llvm::Type::getInt32Ty(context_),
                                                   lhs);
        load->setOrdering(atomic_ordering_of(instruction.atomic_ordering));
        load->setAlignment(llvm::Align(lowerer_.value_alignment(instruction.result.type)));
        produced = load;
        break;
    }
    case TirOpcode::atomic_store: {
        llvm::StoreInst* store = builder_.CreateStore(rhs, lhs);
        store->setOrdering(atomic_ordering_of(instruction.atomic_ordering));
        store->setAlignment(llvm::Align(lowerer_.value_alignment(instruction.lhs.type)));
        break;
    }
    case TirOpcode::atomic_rmw: {
        const std::uint32_t bin_op =
            (instruction.flags & ir::k_atomic_op_mask) >> ir::k_atomic_op_shift;
        llvm::AtomicRMWInst::BinOp op = llvm::AtomicRMWInst::BinOp::Xchg;
        if (bin_op == k_atomic_binop_add) {
            op = llvm::AtomicRMWInst::BinOp::Add;
        } else if (bin_op == k_atomic_binop_sub) {
            op = llvm::AtomicRMWInst::BinOp::Sub;
        } else if (bin_op == k_atomic_binop_and) {
            op = llvm::AtomicRMWInst::BinOp::And;
        } else if (bin_op == k_atomic_binop_or) {
            op = llvm::AtomicRMWInst::BinOp::Or;
        } else if (bin_op == k_atomic_binop_xor) {
            op = llvm::AtomicRMWInst::BinOp::Xor;
        }
        produced = builder_.CreateAtomicRMW(op, lhs, rhs, llvm::MaybeAlign(),
                                            atomic_ordering_of(instruction.atomic_ordering));
        break;
    }
    case TirOpcode::fence:
        builder_.CreateFence(atomic_ordering_of(instruction.atomic_ordering));
        break;
    case TirOpcode::volatile_load: {
        llvm::LoadInst* load = builder_.CreateLoad(result_type != nullptr ? result_type
                                                                          : llvm::Type::getInt32Ty(context_),
                                                   lhs);
        load->setVolatile(true);
        load->setAlignment(llvm::Align(lowerer_.value_alignment(instruction.result.type)));
        produced = load;
        break;
    }
    case TirOpcode::volatile_store: {
        llvm::StoreInst* store = builder_.CreateStore(rhs, lhs);
        store->setVolatile(true);
        store->setAlignment(llvm::Align(lowerer_.value_alignment(instruction.lhs.type)));
        break;
    }
    case TirOpcode::copy_value:
    case TirOpcode::move_value:
    case TirOpcode::drop_owned:
        // The borrow checker discharged destruction obligations; copies and moves are
        // value identities at the LLVM level (no reference counting exists in 0.1).
        if (lhs != nullptr && has_result) {
            produced = lhs;
        }
        break;
    default:
        emit_diag(core::DiagId::lower_unsupported_construct);
        return false;
    }
    if (produced != nullptr) {
        define_value(instruction.result.id, produced);
    }
    return ok_;
}

}

// CEP:ID: CODEGEN-000
