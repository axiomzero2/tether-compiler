// CEP:FILE: cold/codegen/llvm_emit.cpp
// CEP:WHAT: LlvmEmitter implementation: TIR-to-LLVM-23 module construction with the checked-arithmetic aux protocol, join-cell phis, extern callee table, deterministic verification, new-PM optimization, and object-file emission.
// CEP:WHY: LLVM owns optimization; Tether emits valid LLVM IR honoring the frozen TIR contract of include/tether/ir/tir.hpp and configures the pipeline without competing passes (TTH-005 section 32, TTH-003 section 17).
// CEP:CLASS: CEP-1
// CEP:STATUS: complete
// CEP:FAILURE: returns a null module on unsupported constructs, broken TIR, or verifier rejection and emits lower_unsupported_construct / llvm_verification_failed / driver_capacity_exceeded through the sink; emit_object returns false on target or file failure.
// CEP:ASSUMES: LLVM 23.1.x static libraries; the native target initializes once per process; the TIR contract holds (checked_* carry result+aux, cond_branch encodes true edge in target_block and false edge in rhs.id, ret values ride args, load/store offsets and alloca sizes ride const_bits, result-cell allocas carry k_flag_result_cell with one store per incoming edge).
// CEP:COST: proportional to TIR size; optimization time is owned by LLVM at the requested level.
// CEP:EVIDENCE: tests/unit/codegen/codegen_test.cpp asserts emitted IR text; tests/conformance asserts exit codes.
// CEP:DETERMINISM: identical TirModule plus identical resolver text yields byte-identical textual IR: module name from the caller, symbol names from the resolver or _tfn/_tst fallbacks, blocks named b<index>, no addresses or timestamps printed.

#include "tether/codegen/codegen.hpp"

#include <map>
#include <string>
#include <vector>

#include "llvm/ADT/SmallVector.h"
#include "llvm/IR/BasicBlock.h"
#include "llvm/IR/Constants.h"
#include "llvm/IR/DataLayout.h"
#include "llvm/IR/DerivedTypes.h"
#include "llvm/IR/Function.h"
#include "llvm/IR/IRBuilder.h"
#include "llvm/IR/Instructions.h"
#include "llvm/IR/Intrinsics.h"
#include "llvm/IR/LLVMContext.h"
#include "llvm/IR/Module.h"
#include "llvm/IR/Type.h"
#include "llvm/IR/Verifier.h"
#include "llvm/MC/TargetRegistry.h"
#include "llvm/Passes/OptimizationLevel.h"
#include "llvm/Passes/PassBuilder.h"
#include "llvm/Support/CodeGen.h"
#include "llvm/IR/LegacyPassManager.h"
#include "llvm/Support/FileSystem.h"
#include "llvm/Support/raw_ostream.h"
#include "llvm/Support/TargetSelect.h"
#include "llvm/Target/TargetMachine.h"
#include "llvm/TargetParser/Host.h"

#include "tether/core/diag.hpp"
#include "tether/ir/tir.hpp"

namespace tether::codegen {

namespace {

// ---------------------------------------------------------------------------
// Name resolution.
// ---------------------------------------------------------------------------

// CEP:WHAT: Bridges interned identifier ids to stable symbol text through the installed resolver.
// CEP:WHY: Symbol identity must be deterministic; ids that do not resolve fall back to synthetic names.
// CEP:STATUS: complete
// CEP:FAILURE: none; unresolved ids produce deterministic fallbacks.
// CEP:ASSUMES: the resolver never throws.
// CEP:COST: O(1) per query.
// CEP:EVIDENCE: determinism cases of tests/unit/codegen/codegen_test.cpp.
class NameText {
public:
    NameText() noexcept = default;
    NameText(void* context, tether::ir::NameTextResolver resolver) noexcept
        : context_(context), resolver_(resolver) {}

    [[nodiscard]] auto text(std::uint32_t id) const noexcept -> std::string {
        std::string_view view;
        if (resolver_ != nullptr && resolver_(context_, id, &view)) {
            return std::string(view);
        }
        return std::string();
    }

    [[nodiscard]] auto symbol(std::uint32_t id, const char* fallback_prefix) const noexcept -> std::string {
        std::string resolved = text(id);
        if (!resolved.empty()) {
            return resolved;
        }
        return std::string(fallback_prefix) + std::to_string(id);
    }

private:
    void* context_ = nullptr;
    tether::ir::NameTextResolver resolver_ = nullptr;
};


// Tether atomic ordering byte (monotonic=0 .. seqcst=4) onto LLVM orderings.
[[nodiscard]] auto atomic_ordering_of(std::uint8_t encoded) noexcept -> llvm::AtomicOrdering {
    switch (encoded) {
    case 1:
        return llvm::AtomicOrdering::Acquire;
    case 2:
        return llvm::AtomicOrdering::Release;
    case 3:
        return llvm::AtomicOrdering::AcquireRelease;
    case 4:
        return llvm::AtomicOrdering::SequentiallyConsistent;
    default:
        return llvm::AtomicOrdering::Monotonic;
    }
}

// ---------------------------------------------------------------------------
// Type lowering.
// ---------------------------------------------------------------------------

// CEP:WHAT: Lowers TIR types onto LLVM types: scalars by width, references and pointers onto ptr, aggregates onto declared struct layouts, arrays and byte arrays.
// CEP:WHY: Layout must match the frontend LP64 model: char is 4 bytes (i32), enums 4 bytes (i32), isize/usize and all references 8 bytes (i64 / ptr); declared structs use llvm::StructType::create with the packed flag only when TirStruct::repr says packed.
// CEP:STATUS: complete
// CEP:FAILURE: returns null for types that cannot be materialized in value position (unknown struct without a size, error kinds); callers emit lower_unsupported_construct.
// CEP:ASSUMES: module struct entries carry complete field types, size, and alignment.
// CEP:COST: O(fields) per struct, memoized per name id.
// CEP:EVIDENCE: codegen_test struct natural and packed layout cases.
// CEP:ID: CODEGEN-003
class TypeLowerer {
public:
    TypeLowerer(llvm::LLVMContext& context, const ir::TirModule& module, const NameText& names) noexcept
        : context_(context), module_(module), names_(names) {}

    auto register_module_structs() noexcept -> bool;

    [[nodiscard]] auto value_type(const ir::TirType& type) noexcept -> llvm::Type*;
    [[nodiscard]] auto return_type(const ir::TirType& type) noexcept -> llvm::Type*;
    [[nodiscard]] auto value_alignment(const ir::TirType& type) noexcept -> std::uint32_t;

private:
    [[nodiscard]] auto struct_type(std::uint32_t name_id) noexcept -> llvm::StructType*;
    [[nodiscard]] auto byte_array_type(std::uint64_t size) noexcept -> llvm::ArrayType*;
    [[nodiscard]] auto struct_record(std::uint32_t name_id) const noexcept -> const ir::TirStruct*;

    llvm::LLVMContext& context_;
    const ir::TirModule& module_;
    const NameText& names_;
    std::map<std::uint32_t, llvm::StructType*> struct_types_{};
};

auto TypeLowerer::register_module_structs() noexcept -> bool {
    for (std::uint32_t index = 0; index < module_.struct_count; ++index) {
        const ir::TirStruct* record = module_.structs[index];
        if (record == nullptr) {
            continue;
        }
        const std::string name = names_.symbol(record->name_id, "_tst");
        llvm::SmallVector<llvm::Type*, 16> fields;
        bool fields_ok = true;
        for (std::uint32_t field = 0; field < record->field_count; ++field) {
            llvm::Type* lowered = record->field_types != nullptr
                                      ? value_type(record->field_types[field])
                                      : nullptr;
            if (lowered == nullptr) {
                fields_ok = false;
                break;
            }
            fields.push_back(lowered);
        }
        if (!fields_ok || fields.size() != record->field_count) {
            return false;
        }
        llvm::StructType* created = llvm::StructType::create(
            context_, fields, name, record->repr == ir::k_struct_repr_packed);
        struct_types_.insert_or_assign(record->name_id, created);
    }
    return true;
}

[[nodiscard]] auto TypeLowerer::struct_type(std::uint32_t name_id) noexcept -> llvm::StructType* {
    const auto found = struct_types_.find(name_id);
    if (found != struct_types_.end()) {
        return found->second;
    }
    // Declared but not laid out in the module table: declare an opaque named
    // struct so symbol names stay stable; value materialization of an opaque
    // struct is rejected by callers because it has no size.
    llvm::StructType* created = llvm::StructType::create(context_, names_.symbol(name_id, "_tst"));
    struct_types_.insert_or_assign(name_id, created);
    return created;
}

[[nodiscard]] auto TypeLowerer::byte_array_type(std::uint64_t size) noexcept -> llvm::ArrayType* {
    return llvm::ArrayType::get(llvm::IntegerType::get(context_, 8U), size);
}

[[nodiscard]] auto TypeLowerer::struct_record(std::uint32_t name_id) const noexcept -> const ir::TirStruct* {
    for (std::uint32_t index = 0; index < module_.struct_count; ++index) {
        const ir::TirStruct* record = module_.structs[index];
        if (record != nullptr && record->name_id == name_id) {
            return record;
        }
    }
    return nullptr;
}

[[nodiscard]] auto TypeLowerer::value_type(const ir::TirType& type) noexcept -> llvm::Type* {
    using sema::TypeKind;
    switch (type.kind) {
    case TypeKind::bool_:
        return llvm::IntegerType::get(context_, 1U);
    case TypeKind::char_:
    case TypeKind::enum_:
        return llvm::IntegerType::get(context_, 32U);
    case TypeKind::i8:
    case TypeKind::u8:
        return llvm::IntegerType::get(context_, 8U);
    case TypeKind::i16:
    case TypeKind::u16:
        return llvm::IntegerType::get(context_, 16U);
    case TypeKind::i32:
    case TypeKind::u32:
        return llvm::IntegerType::get(context_, 32U);
    case TypeKind::i64:
    case TypeKind::u64:
    case TypeKind::isize:
    case TypeKind::usize:
        return llvm::IntegerType::get(context_, 64U);
    case TypeKind::f32:
        return llvm::Type::getFloatTy(context_);
    case TypeKind::f64:
        return llvm::Type::getDoubleTy(context_);
    case TypeKind::slice:
    case TypeKind::ref_shared:
    case TypeKind::ref_mut:
    case TypeKind::raw_ptr:
    case TypeKind::fn_ptr:
    case TypeKind::trait_object:
        return llvm::PointerType::get(context_, 0U);
    case TypeKind::array:
        if (type.element == nullptr || type.array_length == 0U) {
            return nullptr;
        }
        return llvm::ArrayType::get(value_type(*type.element), type.array_length);
    case TypeKind::struct_: {
        if (struct_types_.count(type.name_id) != 0U) {
            return struct_type(type.name_id);
        }
        const ir::TirStruct* record = struct_record(type.name_id);
        if (record != nullptr && record->size_bytes != 0U) {
            return byte_array_type(record->size_bytes);
        }
        return nullptr;
    }
    default:
        // Unit, never, tuples, unions, generic parameters, and error kinds never
        // reach value position in 0.1; materializing them is rejected by callers.
        return nullptr;
    }
}

[[nodiscard]] auto TypeLowerer::return_type(const ir::TirType& type) noexcept -> llvm::Type* {
    if (type.kind == sema::TypeKind::unit || type.kind == sema::TypeKind::never) {
        return llvm::Type::getVoidTy(context_);
    }
    return value_type(type);
}

// CEP:WHAT: Proven ABI alignment of a TIR type for justified load and store metadata.
// CEP:WHY: Attaching alignment equal to the frontend layout model's ABI alignment is justified provenance (TTH-005 section 21.4).
// CEP:STATUS: complete
// CEP:FAILURE: returns 1 when no proven alignment exists.
// CEP:ASSUMES: struct records carry their computed alignment.
// CEP:COST: O(1) per scalar; O(struct table) per aggregate.
// CEP:EVIDENCE: alignment cases of tests/unit/codegen/codegen_test.cpp.
[[nodiscard]] auto TypeLowerer::value_alignment(const ir::TirType& type) noexcept -> std::uint32_t {
    if (type.kind == sema::TypeKind::struct_) {
        const ir::TirStruct* record = struct_record(type.name_id);
        return record != nullptr && record->alignment != 0U ? record->alignment : 1U;
    }
    return ir::scalar_align_bytes(type.kind);
}

// ---------------------------------------------------------------------------
// Module assembly.
// ---------------------------------------------------------------------------

// CEP:WHAT: Assembles the llvm::Module from TIR: extern declarations, functions with block-ordered instructions, the result-cell phi protocol, and the deterministic extern callee table.
// CEP:WHY: Emission order follows TIR order so identical TIR yields identical IR; the join-cell contract of tir.hpp lowers into phi nodes at merge blocks.
// CEP:STATUS: complete
// CEP:FAILURE: reports lower_unsupported_construct through the emitter sink; returns false on any unsupported construct.
// CEP:ASSUMES: callee_id 0 on call_extern is tether_panic; externs are numbered from 1 in declaration order; call_direct indexes TirModule::functions.
// CEP:COST: O(instructions).
// CEP:EVIDENCE: every case of tests/unit/codegen/codegen_test.cpp.
// CEP:ID: CODEGEN-010
class ModuleBuilder {
public:
    ModuleBuilder(llvm::LLVMContext& context, core::DiagSink& sink, std::uint32_t& errors,
                  void* resolver_context, tether::ir::NameTextResolver resolver,
                  const ir::TirModule& module, std::string_view module_name) noexcept
        : context_(context), sink_(&sink), errors_(errors), module_(module),
          names_(resolver_context, resolver),
          lowerer_(context, module, names_),
          llvm_module_(std::make_unique<llvm::Module>(std::string(module_name), context)),
          builder_(context) {}

    [[nodiscard]] auto build() noexcept -> bool;
    [[nodiscard]] auto take_module() noexcept -> std::unique_ptr<llvm::Module> {
        return std::move(llvm_module_);
    }

private:
    auto declare_panic_and_externs() noexcept -> void;
    [[nodiscard]] auto emit_function(const ir::TirFunction& function, std::uint32_t index) noexcept -> bool;
    [[nodiscard]] auto emit_instruction(const ir::TirInstruction& instruction) noexcept -> bool;
    [[nodiscard]] auto resolve_cells() noexcept -> bool;
    auto emit_diag(core::DiagId id) noexcept -> void;

    [[nodiscard]] auto value_for(std::uint32_t id) noexcept -> llvm::Value*;
    auto define_value(std::uint32_t id, llvm::Value* value) noexcept -> void;
    [[nodiscard]] auto type_of(const ir::TirType& type) noexcept -> llvm::Type*;
    [[nodiscard]] auto overflow_intrinsic(sema::TypeKind kind, ir::TirOpcode opcode) const noexcept
        -> llvm::Intrinsic::ID;
    [[nodiscard]] auto is_signed_kind(sema::TypeKind kind) const noexcept -> bool;

    llvm::LLVMContext& context_;
    core::DiagSink* sink_ = nullptr;
    std::uint32_t& errors_;
    const ir::TirModule& module_;
    NameText names_;
    TypeLowerer lowerer_;
    std::unique_ptr<llvm::Module> llvm_module_;
    llvm::IRBuilder<> builder_;
    llvm::Function* panic_fn_ = nullptr;
    std::vector<llvm::Function*> extern_table_{};
    std::vector<llvm::Function*> function_table_{};
    std::map<std::uint32_t, llvm::Value*> values_{};
    std::map<std::uint32_t, llvm::BasicBlock*> blocks_{};
    // Result-cell protocol state (k_flag_result_cell / k_flag_result_store):
    // the flagged allocas, their per-edge stores, and their merge loads,
    // recorded during instruction emission for phi conversion.
    std::map<std::uint32_t, llvm::AllocaInst*> cell_allocas_{};
    std::vector<std::pair<llvm::StoreInst*, std::uint32_t>> cell_stores_{};
    std::vector<std::pair<llvm::LoadInst*, std::uint32_t>> cell_loads_{};
    bool ok_ = true;
};

auto ModuleBuilder::emit_diag(core::DiagId id) noexcept -> void {
    core::Diagnostic diagnostic{};
    diagnostic.id = id;
    diagnostic.stage = core::Stage::llvm;
    sink_->emit(diagnostic);
    errors_ += 1U;
}

auto ModuleBuilder::define_value(std::uint32_t id, llvm::Value* value) noexcept -> void {
    if (id != 0U && value != nullptr) {
        values_.insert_or_assign(id, value);
    }
}

[[nodiscard]] auto ModuleBuilder::value_for(std::uint32_t id) noexcept -> llvm::Value* {
    const auto found = values_.find(id);
    return found != values_.end() ? found->second : nullptr;
}

[[nodiscard]] auto ModuleBuilder::type_of(const ir::TirType& type) noexcept -> llvm::Type* {
    return lowerer_.value_type(type);
}

[[nodiscard]] auto ModuleBuilder::is_signed_kind(sema::TypeKind kind) const noexcept -> bool {
    return sema::is_signed_integer(kind);
}

// CEP:WHAT: Selects the LLVM overflow intrinsic matching a checked_* opcode and operand signedness.
// CEP:WHY: The checked-arithmetic protocol produces result plus trap flag; LLVM overflow intrinsics carry both.
// CEP:STATUS: complete
// CEP:FAILURE: returns 0 for opcodes that never produce a flag.
// CEP:ASSUMES: none.
// CEP:COST: O(1).
// CEP:EVIDENCE: checked-arithmetic cases of tests/unit/codegen/codegen_test.cpp.
[[nodiscard]] auto ModuleBuilder::overflow_intrinsic(sema::TypeKind kind, ir::TirOpcode opcode) const noexcept
    -> llvm::Intrinsic::ID {
    const bool signed_arith = is_signed_kind(kind);
    switch (opcode) {
    case ir::TirOpcode::checked_add:
        return signed_arith ? llvm::Intrinsic::sadd_with_overflow : llvm::Intrinsic::uadd_with_overflow;
    case ir::TirOpcode::checked_sub:
        return signed_arith ? llvm::Intrinsic::ssub_with_overflow : llvm::Intrinsic::usub_with_overflow;
    case ir::TirOpcode::checked_mul:
        return signed_arith ? llvm::Intrinsic::smul_with_overflow : llvm::Intrinsic::umul_with_overflow;
    default:
        return llvm::Intrinsic::not_intrinsic;
    }
}

auto ModuleBuilder::declare_panic_and_externs() noexcept -> void {
    llvm::Type* i32 = llvm::IntegerType::get(context_, 32U);
    llvm::FunctionType* panic_type = llvm::FunctionType::get(llvm::Type::getVoidTy(context_), {i32}, false);
    panic_fn_ = llvm::Function::Create(panic_type, llvm::Function::ExternalLinkage,
                                       "tether_panic", llvm_module_.get());
    // Externs are numbered from 1 in declaration order; callee_id 0 is tether_panic.
    std::uint32_t extern_index = 0U;
    for (std::uint32_t index = 0; index < module_.function_count; ++index) {
        const ir::TirFunction* function = module_.functions[index];
        if (function == nullptr || !function->is_extern) {
            continue;
        }
        ++extern_index;
        llvm::SmallVector<llvm::Type*, 8> params;
        for (std::uint32_t param = 0; param < function->param_count; ++param) {
            const ir::TirParam* p = function->params[param];
            if (p == nullptr) {
                ok_ = false;
                return;
            }
            llvm::Type* lowered = type_of(p->value.type);
            if (lowered == nullptr) {
                ok_ = false;
                emit_diag(core::DiagId::lower_unsupported_construct);
                return;
            }
            params.push_back(lowered);
        }
        llvm::Type* ret = lowerer_.return_type(function->return_type);
        if (ret == nullptr) {
            ok_ = false;
            emit_diag(core::DiagId::lower_unsupported_construct);
            return;
        }
        llvm::FunctionType* fn_type = llvm::FunctionType::get(ret, params, false);
        llvm::Function* fn = llvm::Function::Create(fn_type, llvm::Function::ExternalLinkage,
                                                    names_.symbol(function->name_id, "_tfn"),
                                                    llvm_module_.get());
        extern_table_.resize(extern_index + 1U, nullptr);
        extern_table_[extern_index] = fn;
    }
}

// CEP:WHAT: Builds the whole module: register struct layouts, declare externs, emit every function, keep the function table aligned with module order.
// CEP:WHY: The emitter returns a verified module only after every TIR function lowered deterministically.
// CEP:STATUS: complete
// CEP:FAILURE: returns false on any unsupported construct with a diagnostic emitted.
// CEP:ASSUMES: the TIR contract holds.
// CEP:COST: O(instructions).
// CEP:EVIDENCE: all cases of tests/unit/codegen/codegen_test.cpp.
// CEP:ID: CODEGEN-016
[[nodiscard]] auto ModuleBuilder::build() noexcept -> bool {
    if (!lowerer_.register_module_structs()) {
        emit_diag(core::DiagId::lower_unsupported_construct);
        return false;
    }
    declare_panic_and_externs();
    if (!ok_) {
        return false;
    }
    function_table_.assign(module_.function_count, nullptr);
    for (std::uint32_t index = 0; index < module_.function_count; ++index) {
        const ir::TirFunction* function = module_.functions[index];
        if (function == nullptr) {
            continue;
        }
        if (!emit_function(*function, index)) {
            return false;
        }
    }
    return ok_;
}

// CEP:WHAT: Emits one function: blocks in TIR order, instructions in TIR order, entry-hoisted semantics preserved.
// CEP:WHY: Deterministic emission requires a fixed walk order identical to the TIR construction order.
// CEP:STATUS: complete
// CEP:FAILURE: emits lower_unsupported_construct on unresolvable types or unknown opcodes.
// CEP:ASSUMES: block ids are dense from 0; value ids are unique per function.
// CEP:COST: O(instructions).
// CEP:EVIDENCE: function emission cases of tests/unit/codegen/codegen_test.cpp.
// CEP:ID: CODEGEN-011
[[nodiscard]] auto ModuleBuilder::emit_function(const ir::TirFunction& function, std::uint32_t index) noexcept -> bool {
    llvm::SmallVector<llvm::Type*, 8> params;
    for (std::uint32_t param = 0; param < function.param_count; ++param) {
        const ir::TirParam* p = function.params[param];
        if (p == nullptr) {
            return false;
        }
        llvm::Type* lowered = type_of(p->value.type);
        if (lowered == nullptr) {
            emit_diag(core::DiagId::lower_unsupported_construct);
            return false;
        }
        params.push_back(lowered);
    }
    llvm::Type* ret = lowerer_.return_type(function.return_type);
    if (ret == nullptr) {
        emit_diag(core::DiagId::lower_unsupported_construct);
        return false;
    }
    llvm::FunctionType* fn_type = llvm::FunctionType::get(ret, params, false);
    const auto linkage = function.is_extern || function.is_exported
        ? llvm::Function::ExternalLinkage : llvm::Function::InternalLinkage;
    llvm::Function* fn = llvm::Function::Create(fn_type, linkage,
                                                names_.symbol(function.name_id, "_tfn"),
                                                llvm_module_.get());
    if (index < function_table_.size()) {
        function_table_[index] = fn;
    }
    if (function.is_extern) {
        // Extern declarations carry an empty entry block per the TIR contract.
        return true;
    }

    // Bind each TIR parameter value id onto its LLVM argument so body
    // references and mut-parameter entry stores resolve through the shared
    // value environment (TIR params are fresh values, not instructions).
    for (std::uint32_t param = 0; param < function.param_count; ++param) {
        const ir::TirParam* p = function.params[param];
        if (p != nullptr) {
            define_value(p->value.id, fn->getArg(static_cast<unsigned>(param)));
        }
    }

    // Create blocks in TIR order first so branch targets resolve.
    for (std::uint32_t block_index = 0; block_index < function.block_count; ++block_index) {
        const ir::TirBlock* block = function.blocks[block_index];
        if (block == nullptr) {
            return false;
        }
        llvm::BasicBlock* bb = llvm::BasicBlock::Create(context_,
                                                        "b" + std::to_string(block_index), fn);
        blocks_.insert_or_assign(block->id, bb);
    }
    // Lower instructions block by block.
    for (std::uint32_t block_index = 0; block_index < function.block_count; ++block_index) {
        const ir::TirBlock* block = function.blocks[block_index];
        builder_.SetInsertPoint(blocks_[block->id]);
        for (std::uint32_t insn = 0; insn < block->instruction_count; ++insn) {
            const ir::TirInstruction* instruction = block->instructions[insn];
            if (instruction == nullptr) {
                continue;
            }
            if (!emit_instruction(*instruction)) {
                return false;
            }
        }
    }
    if (!resolve_cells()) {
        return false;
    }
    values_.clear();
    blocks_.clear();
    cell_allocas_.clear();
    cell_stores_.clear();
    cell_loads_.clear();
    return true;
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
        llvm::Type* int_type = result_type != nullptr ? result_type : llvm::IntegerType::get(context_, 64U);
        produced = llvm::ConstantInt::get(int_type, instruction.const_bits, true);
        break;
    }
    case TirOpcode::const_float: {
        // const_bits carries the IEEE-754 binary64 bit pattern (TIR contract).
        llvm::APInt bits(64U, instruction.const_bits);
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
        produced = llvm::ConstantInt::get(llvm::IntegerType::get(context_, 32U),
                                          static_cast<std::uint64_t>(instruction.const_bits));
        break;
    case TirOpcode::alloca_stack: {
        llvm::Type* pointee = type_of(instruction.result.type);
        if (pointee == nullptr || !pointee->isSized()) {
            // Byte-sized storage from the const_bits size keeps opaque aggregates addressable.
            pointee = llvm::ArrayType::get(llvm::IntegerType::get(context_, 8U),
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
        llvm::SmallVector<llvm::Value*, 8> args;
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
        llvm::SmallVector<llvm::Value*, 8> args;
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
        if (bin_op == 1U) {
            op = llvm::AtomicRMWInst::BinOp::Add;
        } else if (bin_op == 2U) {
            op = llvm::AtomicRMWInst::BinOp::Sub;
        } else if (bin_op == 3U) {
            op = llvm::AtomicRMWInst::BinOp::And;
        } else if (bin_op == 4U) {
            op = llvm::AtomicRMWInst::BinOp::Or;
        } else if (bin_op == 5U) {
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

// CEP:WHAT: Converts flagged result cells and their per-edge stores into phi nodes at merge blocks.
// CEP:WHY: The TIR join protocol (k_flag_result_cell plus one k_flag_result_store per incoming edge plus a single load) lowers into one phi per cell; user mut bindings are never flagged and always keep their alloca form, so no shape heuristic runs over the emitted IR.
// CEP:STATUS: complete
// CEP:FAILURE: leaves the cell as alloca/store/load when an edge store is missing or a cell carries more than one load, keeping IR valid rather than fabricating a phi.
// CEP:ASSUMES: cell allocas, stores, and loads were recorded during instruction emission; recorded pointers stay live until this pass runs.
// CEP:COST: O(cells x (edges + stores)).
// CEP:EVIDENCE: if/else phi case of tests/unit/codegen/codegen_test.cpp; mut-binding cells of the driver smoke programs keep their alloca/store/load shape.
// CEP:ID: CODEGEN-013
[[nodiscard]] auto ModuleBuilder::resolve_cells() noexcept -> bool {
    // A cell converts only when it has exactly one recorded merge load.
    std::map<std::uint32_t, std::size_t> loads_per_cell{};
    for (const auto& [load, cell_id] : cell_loads_) {
        loads_per_cell[cell_id] += 1U;
    }
    for (const auto& [load, cell_id] : cell_loads_) {
        const auto cell_entry = cell_allocas_.find(cell_id);
        if (load == nullptr || cell_entry == cell_allocas_.end() || cell_entry->second == nullptr) {
            continue;
        }
        if (loads_per_cell[cell_id] != 1U) {
            continue;
        }
        llvm::BasicBlock* merge = load->getParent();
        if (merge == nullptr) {
            continue;
        }
        // Last recorded store per predecessor edge targeting this cell.
        std::map<llvm::BasicBlock*, llvm::StoreInst*> stored_on_edge{};
        for (const auto& [store, store_cell] : cell_stores_) {
            if (store_cell == cell_id && store != nullptr && store->getParent() != nullptr) {
                stored_on_edge[store->getParent()] = store;
            }
        }
        llvm::SmallVector<std::pair<llvm::BasicBlock*, llvm::Value*>, 4> incoming{};
        bool complete = true;
        for (llvm::BasicBlock* predecessor : llvm::predecessors(merge)) {
            const auto found = stored_on_edge.find(predecessor);
            if (found == stored_on_edge.end() || found->second == nullptr) {
                complete = false;
                break;
            }
            incoming.emplace_back(predecessor, found->second->getValueOperand());
        }
        if (!complete || incoming.empty()) {
            continue;
        }
        llvm::PHINode* phi = llvm::PHINode::Create(
            load->getType(), static_cast<unsigned>(incoming.size()), "join", merge->begin());
        for (const auto& [predecessor, value] : incoming) {
            phi->addIncoming(value, predecessor);
        }
        load->replaceAllUsesWith(phi);
        load->eraseFromParent();
        llvm::SmallVector<llvm::StoreInst*, 4> doomed{};
        for (const auto& [store, store_cell] : cell_stores_) {
            if (store_cell == cell_id && store != nullptr) {
                doomed.push_back(store);
            }
        }
        for (llvm::StoreInst* store : doomed) {
            store->eraseFromParent();
        }
        if (cell_entry->second->use_empty()) {
            cell_entry->second->eraseFromParent();
        }
    }
    return true;
}

}  // namespace


// CEP:WHAT: Initializes the native target for object emission once per process.
// CEP:WHY: TargetMachine construction requires registered target information; initialization is idempotent.
// CEP:STATUS: complete
// CEP:FAILURE: returns true; target registration failure surfaces at TargetMachine construction.
// CEP:ASSUMES: single-threaded initialization.
// CEP:COST: one-time.
// CEP:EVIDENCE: object emission case of tests/unit/codegen/codegen_test.cpp.
auto initialize_native_targets() noexcept -> bool {
    static const bool initialized = []() noexcept {
        llvm::InitializeNativeTarget();
        llvm::InitializeNativeTargetAsmPrinter();
        llvm::InitializeNativeTargetAsmParser();
        return true;
    }();
    return initialized;
}

// ---------------------------------------------------------------------------
// LlvmEmitter public API.
// ---------------------------------------------------------------------------

// CEP:WHAT: Constructs the emitter: one LLVM context and one deterministic target machine per emitter instance.
// CEP:WHY: The context owns all type and constant pools for the module; the target machine pins the triple and data layout deterministically.
// CEP:STATUS: complete
// CEP:FAILURE: reports llvm_verification_failed-stage capacity failures through the sink when the target cannot initialize.
// CEP:ASSUMES: the native target was initialized (initialize_native_targets is idempotent).
// CEP:COST: one-time construction.
// CEP:EVIDENCE: emitter construction cases of tests/unit/codegen/codegen_test.cpp.
// CEP:ID: CODEGEN-014
LlvmEmitter::LlvmEmitter(tether::core::DiagSink& sink, OptimizationLevel level) noexcept
    : sink_(&sink), level_(level) {
    static_cast<void>(initialize_native_targets());
    context_ = std::make_unique<llvm::LLVMContext>();
    const std::string triple = llvm::sys::getDefaultTargetTriple();
    const llvm::Triple parsed_triple(triple);
    std::string lookup_error;
    const llvm::Target* target = llvm::TargetRegistry::lookupTarget(parsed_triple, lookup_error);
    if (target == nullptr) {
        core::Diagnostic diagnostic{};
        diagnostic.id = core::DiagId::driver_capacity_exceeded;
        diagnostic.stage = core::Stage::llvm;
        sink_->emit(diagnostic);
        errors_ += 1U;
        return;
    }
    llvm::TargetOptions options;
    target_machine_.reset(target->createTargetMachine(
        parsed_triple, "generic", "", options, std::optional<llvm::Reloc::Model>(),
        std::optional<llvm::CodeModel::Model>(), llvm::CodeGenOptLevel::Default));
    if (target_machine_ == nullptr) {
        core::Diagnostic diagnostic{};
        diagnostic.id = core::DiagId::driver_capacity_exceeded;
        diagnostic.stage = core::Stage::llvm;
        sink_->emit(diagnostic);
        errors_ += 1U;
    }
}

LlvmEmitter::~LlvmEmitter() = default;

auto LlvmEmitter::set_name_text_resolver(void* resolver_context,
                                         tether::ir::NameTextResolver resolver) noexcept -> void {
    resolver_context_ = resolver_context;
    resolver_ = resolver;
}

// CEP:WHAT: Constructs the llvm::Module from TIR, runs the requested new-PM optimization pipeline, and verifies it when verify_ir is set.
// CEP:WHY: The driver chains this after TIR construction; verification rejects malformed IR before any emission path runs.
// CEP:STATUS: complete
// CEP:FAILURE: returns null and emits lower_unsupported_construct or llvm_verification_failed; the returned module borrows the emitter context and must not outlive the emitter.
// CEP:ASSUMES: the TIR contract of include/tether/ir/tir.hpp holds for every instruction.
// CEP:COST: O(instructions) plus LLVM pipeline time at the requested level.
// CEP:EVIDENCE: all cases of tests/unit/codegen/codegen_test.cpp.
// CEP:ID: CODEGEN-015
[[nodiscard]] auto LlvmEmitter::emit_module(const tether::ir::TirModule& module,
                                            std::string_view module_name,
                                            bool verify_ir) noexcept
    -> std::unique_ptr<llvm::Module> {
    ModuleBuilder builder(*context_, *sink_, errors_, resolver_context_, resolver_, module, module_name);
    if (!builder.build()) {
        return nullptr;
    }
    std::unique_ptr<llvm::Module> llvm_module = builder.take_module();
    llvm_module->setDataLayout(target_machine_->createDataLayout());
    llvm_module->setTargetTriple(llvm::Triple(llvm::sys::getDefaultTargetTriple()));
    if (verify_ir) {
        if (llvm::verifyModule(*llvm_module, &llvm::errs())) {
            core::Diagnostic diagnostic{};
            diagnostic.id = core::DiagId::llvm_verification_failed;
            diagnostic.stage = core::Stage::llvm;
            sink_->emit(diagnostic);
            errors_ += 1U;
            return nullptr;
        }
    }
    if (level_ != OptimizationLevel::o0) {
        llvm::OptimizationLevel pipeline_level = llvm::OptimizationLevel::O1;
        if (level_ == OptimizationLevel::o2) {
            pipeline_level = llvm::OptimizationLevel::O2;
        } else if (level_ == OptimizationLevel::o3) {
            pipeline_level = llvm::OptimizationLevel::O3;
        } else if (level_ == OptimizationLevel::s || level_ == OptimizationLevel::z) {
            // LLVM 23 exposes O0..O3 on llvm::OptimizationLevel; the size-oriented
            // Tether levels map onto O2, which is the closest supported pipeline.
            pipeline_level = llvm::OptimizationLevel::O2;
        }
        llvm::PassBuilder pass_builder(target_machine_.get());
        llvm::LoopAnalysisManager loop_analyses;
        llvm::FunctionAnalysisManager function_analyses;
        llvm::CGSCCAnalysisManager cgscc_analyses;
        llvm::ModuleAnalysisManager module_analyses;
        pass_builder.registerModuleAnalyses(module_analyses);
        pass_builder.registerCGSCCAnalyses(cgscc_analyses);
        pass_builder.registerFunctionAnalyses(function_analyses);
        pass_builder.registerLoopAnalyses(loop_analyses);
        pass_builder.crossRegisterProxies(loop_analyses, function_analyses,
                                          cgscc_analyses, module_analyses);
        llvm::ModulePassManager pass_manager =
            pass_builder.buildPerModuleDefaultPipeline(pipeline_level);
        pass_manager.run(*llvm_module, module_analyses);
    }
    return llvm_module;
}

// CEP:WHAT: Renders the module as deterministic textual LLVM IR.
// CEP:WHY: Text IR is the golden-test artifact and the default --emit=ir output.
// CEP:STATUS: complete
// CEP:FAILURE: returns null on stream failure.
// CEP:ASSUMES: the module belongs to this emitter's context.
// CEP:COST: O(IR size).
// CEP:EVIDENCE: determinism cases of tests/unit/codegen/codegen_test.cpp.
[[nodiscard]] auto LlvmEmitter::emit_text(const llvm::Module& llvm_module) const noexcept
    -> std::unique_ptr<std::string> {
    std::string buffer;
    llvm::raw_string_ostream stream(buffer);
    llvm_module.print(stream, nullptr);
    stream.flush();
    return std::make_unique<std::string>(std::move(buffer));
}

// CEP:WHAT: Emits the module as a target object file through the deterministic target machine.
// CEP:WHY: --emit=obj produces linkable objects; the file path and bytes are deterministic for identical IR.
// CEP:STATUS: complete
// CEP:FAILURE: returns false on target, stream, or pass-manager failure.
// CEP:ASSUMES: the output path is writable.
// CEP:COST: O(codegen size).
// CEP:EVIDENCE: object emission case of tests/unit/codegen/codegen_test.cpp.
[[nodiscard]] auto LlvmEmitter::emit_object(const llvm::Module& llvm_module,
                                            const std::string& output_path) const noexcept -> bool {
    std::error_code error;
    llvm::raw_fd_ostream dest(output_path, error, llvm::sys::fs::OF_None);
    if (error) {
        return false;
    }
    llvm::legacy::PassManager pass;
    if (target_machine_->addPassesToEmitFile(pass, dest, nullptr,
                                             llvm::CodeGenFileType::ObjectFile)) {
        return false;
    }
    pass.run(const_cast<llvm::Module&>(llvm_module));
    dest.flush();
    return true;
}

[[nodiscard]] auto LlvmEmitter::error_count() const noexcept -> std::uint32_t {
    return errors_;
}

}

// CEP:ID: CODEGEN-000
