// CEP:FILE: cold/codegen/llvm_emit_module.cpp
// CEP:WHAT: LlvmEmitter implementation: TIR-to-LLVM-23 module construction with TIR type lowering, the extern callee table, join-cell phis, deterministic verification, new-PM optimization, and object-file emission.
// CEP:WHY: LLVM owns optimization; Tether emits valid LLVM IR honoring the frozen TIR contract of include/tether/ir/tir.hpp and configures the pipeline without competing passes (TTH-005 section 32, TTH-003 section 17).
// CEP:CLASS: CEP-1
// CEP:STATUS: complete
// CEP:FAILURE: returns a null module on unsupported constructs, broken TIR, or verifier rejection and emits lower_unsupported_construct / llvm_verification_failed / driver_capacity_exceeded through the sink; emit_object returns false on target or file failure.
// CEP:ASSUMES: LLVM 23.1.x static libraries; the native target initializes once per process; the TIR contract holds (checked_* carry result+aux, ret values ride args, alloca sizes ride const_bits, result-cell allocas carry k_flag_result_cell with one store per incoming edge).
// CEP:COST: proportional to TIR size; optimization time is owned by LLVM at the requested level.
// CEP:EVIDENCE: tests/unit/codegen/codegen_test.cpp asserts emitted IR text; tests/conformance asserts exit codes.
// CEP:DETERMINISM: identical TirModule plus identical resolver text yields byte-identical textual IR: module name from the caller, symbol names from the resolver or _tfn/_tst fallbacks, blocks named b<index>, no addresses or timestamps printed.

#include "tether/codegen/llvm_emit_internal.hpp"

#include "llvm/ADT/SmallVector.h"
#include "llvm/IR/CFG.h"
#include "llvm/IR/DataLayout.h"
#include "llvm/IR/DerivedTypes.h"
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

namespace tether::codegen {

namespace {

// Inline element capacities for the SmallVector buffers of type and module
// lowering, sized for the widest observed TIR shapes without heap traffic.
constexpr unsigned k_struct_fields_inline = 16U;
constexpr unsigned k_param_types_inline = 8U;
constexpr unsigned k_join_edge_inline = 4U;

// Scalar bit widths materialized by the type lowerer and the extern table.
constexpr unsigned k_eight_bit_width = 8U;
constexpr unsigned k_sixteen_bit_width = 16U;
constexpr unsigned k_thirty_two_bit_width = 32U;
constexpr unsigned k_sixty_four_bit_width = 64U;

}  // namespace

// ---------------------------------------------------------------------------
// Type lowering.
// ---------------------------------------------------------------------------

// CEP:WHAT: Declares one llvm::StructType per module struct in TIR order with complete field types.
// CEP:WHY: Struct layouts must exist before any function body lowers; declaration order keeps names stable.
// CEP:STATUS: complete
// CEP:FAILURE: returns false when a field type fails to lower; callers emit lower_unsupported_construct.
// CEP:ASSUMES: module struct entries carry complete field types, size, and alignment.
// CEP:COST: O(struct fields).
// CEP:EVIDENCE: codegen_test struct natural and packed layout cases.
// CEP:ID: CODEGEN-018
auto TypeLowerer::register_module_structs() noexcept -> bool {
    for (std::uint32_t index = 0; index < module_.struct_count; ++index) {
        const ir::TirStruct* record = module_.structs[index];
        if (record == nullptr) {
            continue;
        }
        const std::string name = names_.symbol(record->name_id, "_tst");
        llvm::SmallVector<llvm::Type*, k_struct_fields_inline> fields;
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

// CEP:WHAT: Returns the lowered struct type for a name id, declaring an opaque struct on first sight.
// CEP:WHY: Symbol names stay stable even for structs that never receive a module-level layout.
// CEP:STATUS: complete
// CEP:FAILURE: none; opaque structs are rejected later when materialized without a size.
// CEP:ASSUMES: struct_types_ memoizes one entry per name id.
// CEP:COST: O(1) amortized per query.
// CEP:EVIDENCE: codegen_test struct layout cases.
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
    return llvm::ArrayType::get(llvm::IntegerType::get(context_, k_eight_bit_width), size);
}

// CEP:WHAT: Finds the module struct record for a name id by linear scan in declaration order.
// CEP:WHY: Alignment and size queries need the TIR record when the memoized LLVM type is not enough.
// CEP:STATUS: complete
// CEP:FAILURE: returns nullptr for unknown name ids; callers fall back to conservative alignment.
// CEP:ASSUMES: module struct entries carry unique name ids.
// CEP:COST: O(struct table) per query.
// CEP:EVIDENCE: codegen_test alignment cases.
[[nodiscard]] auto TypeLowerer::struct_record(std::uint32_t name_id) const noexcept -> const ir::TirStruct* {
    for (std::uint32_t index = 0; index < module_.struct_count; ++index) {
        const ir::TirStruct* record = module_.structs[index];
        if (record != nullptr && record->name_id == name_id) {
            return record;
        }
    }
    return nullptr;
}

// CEP:WHAT: Lowers one TIR type onto its LLVM value type: scalars by width, references onto ptr, aggregates onto declared layouts or byte arrays.
// CEP:WHY: The frontend LP64 model fixes widths; aggregates materialize through the declared struct layouts or byte-sized arrays.
// CEP:STATUS: complete
// CEP:FAILURE: returns nullptr for kinds that never reach value position in 0.1; callers emit lower_unsupported_construct.
// CEP:ASSUMES: array types carry a non-null element and nonzero length; sized struct records carry size_bytes.
// CEP:COST: O(1) per scalar, O(fields) per declared struct, memoized per name id.
// CEP:EVIDENCE: codegen_test scalar, reference, array, and struct cases.
// CEP:ID: CODEGEN-019
[[nodiscard]] auto TypeLowerer::value_type(const ir::TirType& type) noexcept -> llvm::Type* {
    using sema::TypeKind;
    switch (type.kind) {
    case TypeKind::bool_:
        return llvm::IntegerType::get(context_, 1U);
    case TypeKind::char_:
    case TypeKind::enum_:
        return llvm::IntegerType::get(context_, k_thirty_two_bit_width);
    case TypeKind::i8:
    case TypeKind::u8:
        return llvm::IntegerType::get(context_, k_eight_bit_width);
    case TypeKind::i16:
    case TypeKind::u16:
        return llvm::IntegerType::get(context_, k_sixteen_bit_width);
    case TypeKind::i32:
    case TypeKind::u32:
        return llvm::IntegerType::get(context_, k_thirty_two_bit_width);
    case TypeKind::i64:
    case TypeKind::u64:
    case TypeKind::isize:
    case TypeKind::usize:
        return llvm::IntegerType::get(context_, k_sixty_four_bit_width);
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

// CEP:WHAT: Lowers a TIR return type, mapping unit and never onto the LLVM void type.
// CEP:WHY: Procedures without a value must still declare a void LLVM function type.
// CEP:STATUS: complete
// CEP:FAILURE: returns nullptr when the underlying value type cannot be materialized.
// CEP:ASSUMES: unit and never are the only void-returning kinds.
// CEP:COST: O(1).
// CEP:EVIDENCE: codegen_test function signature cases.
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

// CEP:WHAT: Reports one diagnostic through the emitter sink and advances the error counter.
// CEP:WHY: Lowering failures must surface as llvm-stage diagnostics with a nonzero error count.
// CEP:STATUS: complete
// CEP:FAILURE: none; the sink cannot fail.
// CEP:ASSUMES: the sink outlives the builder.
// CEP:COST: O(1).
// CEP:EVIDENCE: failure-path cases of tests/unit/codegen/codegen_test.cpp.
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

// CEP:WHAT: Looks up the LLVM value bound to a TIR value id in the current function environment.
// CEP:WHY: Operand resolution must be deterministic; unknown ids fail at the caller with a diagnostic.
// CEP:STATUS: complete
// CEP:FAILURE: returns nullptr for unknown ids; callers emit lower_unsupported_construct.
// CEP:ASSUMES: values_ holds one binding per id for the function under emission.
// CEP:COST: O(log values) per lookup.
// CEP:EVIDENCE: operand cases of tests/unit/codegen/codegen_test.cpp.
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

// CEP:WHAT: Declares tether_panic and every extern function into the module and fills the extern callee table.
// CEP:WHY: Extern callees must exist before call_extern lowers; the table indexes callee ids in declaration order.
// CEP:STATUS: complete
// CEP:FAILURE: emits lower_unsupported_construct and stops on the first extern parameter or return type that fails to lower.
// CEP:ASSUMES: callee_id 0 on call_extern is tether_panic; externs are numbered from 1 in declaration order.
// CEP:COST: O(extern parameters).
// CEP:EVIDENCE: extern call cases of tests/unit/codegen/codegen_test.cpp.
// CEP:ID: CODEGEN-020
auto ModuleBuilder::declare_panic_and_externs() noexcept -> void {
    llvm::Type* i32 = llvm::IntegerType::get(context_, k_thirty_two_bit_width);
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
        llvm::SmallVector<llvm::Type*, k_param_types_inline> params;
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
    llvm::SmallVector<llvm::Type*, k_param_types_inline> params;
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
        llvm::SmallVector<std::pair<llvm::BasicBlock*, llvm::Value*>,
                          k_join_edge_inline> incoming{};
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
        llvm::SmallVector<llvm::StoreInst*, k_join_edge_inline> doomed{};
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

// CEP:WHAT: Installs the deterministic name-text hook used for function and struct symbol names.
// CEP:WHY: Symbol identity resolves at emission time; unresolved ids get synthetic fallbacks.
// CEP:STATUS: complete
// CEP:FAILURE: none; the hook stores the resolver context and function pointer only.
// CEP:ASSUMES: the resolver remains valid for every later emit_module call and never throws.
// CEP:COST: O(1).
// CEP:EVIDENCE: determinism cases of tests/unit/codegen/codegen_test.cpp.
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
// CEP:ID: CODEGEN-017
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
