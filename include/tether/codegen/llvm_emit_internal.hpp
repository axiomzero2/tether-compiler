// CEP:FILE: include/tether/codegen/llvm_emit_internal.hpp
// CEP:WHAT: Internal emission machinery shared by the codegen translation units: the NameText resolver bridge, the atomic-ordering mapping, the TypeLowerer class over TIR types, and the ModuleBuilder class that assembles the llvm::Module.
// CEP:WHY: The emitter is split across llvm_emit.cpp (instruction lowering and the atomic-ordering mapping) and llvm_emit_module.cpp (type lowering, module assembly, join-cell phis, and the public LlvmEmitter API); they share one state object and one deterministic helper surface, so the class definitions live in one internal contract the way the type-checker units share typecheck_internal.hpp.
// CEP:CLASS: CC
// CEP:STATUS: complete
// CEP:FAILURE: none; the header declares contracts only; failures surface as lower_unsupported_construct diagnostics through the emitter sink and false returns from the build steps.
// CEP:ASSUMES: LLVM 23.1.x headers; the TIR contract of include/tether/ir/tir.hpp holds; one ModuleBuilder per emit_module call.
// CEP:COST: constant per construct; the builders memoize struct types per name id.
// CEP:EVIDENCE: tests/unit/codegen/codegen_test.cpp asserts the emitted IR of both units end to end.

#pragma once

#include <cstdint>
#include <map>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

#include "llvm/IR/BasicBlock.h"
#include "llvm/IR/Constants.h"
#include "llvm/IR/Function.h"
#include "llvm/IR/IRBuilder.h"
#include "llvm/IR/Instructions.h"
#include "llvm/IR/Intrinsics.h"
#include "llvm/IR/LLVMContext.h"
#include "llvm/IR/Module.h"
#include "llvm/IR/Type.h"

#include "tether/codegen/codegen.hpp"
#include "tether/core/diag.hpp"
#include "tether/ir/tir.hpp"

namespace tether::codegen {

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

// Tether atomic ordering byte (monotonic=0 .. seqcst=4) onto LLVM orderings;
// defined in llvm_emit.cpp beside the atomic instruction lowering.
[[nodiscard]] auto atomic_ordering_of(std::uint8_t encoded) noexcept -> llvm::AtomicOrdering;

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

}
