// CEP:FILE: include/tether/codegen/codegen.hpp
// CEP:WHAT: TIR-to-LLVM-23-IR emission and deterministic pipeline configuration.
// CEP:WHY: LLVM owns optimization; Tether emits valid LLVM IR and configures the pass pipeline without competing passes (TTH-005 backend boundary).
// CEP:CLASS: CC
// CEP:STATUS: complete
// CEP:FAILURE: returns a null module on emission failure and emits llvm_verification_failed when the IR verifier rejects the result.
// CEP:ASSUMES: linked against the pinned LLVM 23.1.x libraries; target machine is created from a deterministic triple.
// CEP:COST: proportional to TIR size; optimization time is owned by LLVM at the requested level.
// CEP:EVIDENCE: tests/golden IR comparisons; tests/unit/codegen/.

#pragma once

#include <memory>
#include <string>
#include <string_view>

#include "tether/core/diag.hpp"
#include "tether/ir/tir.hpp"

namespace llvm {
class LLVMContext;
class Module;
class TargetMachine;
}

namespace tether::codegen {

enum class OptimizationLevel : std::uint8_t { o0 = 0, o1, o2, o3, s, z };

enum class EmitMode : std::uint8_t {
    llvm_ir_text = 0,
    object_file,
    static_library,
    executable,
    obligations,
};

class LlvmEmitter {
public:
    LlvmEmitter(tether::core::DiagSink& sink, OptimizationLevel level) noexcept;
    ~LlvmEmitter();

    LlvmEmitter(const LlvmEmitter&) = delete;
    LlvmEmitter& operator=(const LlvmEmitter&) = delete;
    LlvmEmitter(LlvmEmitter&&) = delete;
    LlvmEmitter& operator=(LlvmEmitter&&) = delete;

    // Constructs the llvm::Module from TIR, runs the requested new-PM
    // optimization pipeline, and verifies it when verify_ir is set. The
    // returned module borrows the emitter's LLVM context and must not
    // outlive the emitter.
    [[nodiscard]] auto emit_module(const tether::ir::TirModule& module,
                                   std::string_view module_name,
                                   bool verify_ir = true) noexcept
        -> std::unique_ptr<llvm::Module>;

    // Installs the name-text hook used for function and struct names; ids that
    // do not resolve fall back to deterministic synthetic names (_tfn<id>).
    auto set_name_text_resolver(void* resolver_context,
                                tether::ir::NameTextResolver resolver) noexcept -> void;

    [[nodiscard]] auto emit_text(const llvm::Module& llvm_module) const noexcept
        -> std::unique_ptr<std::string>;

    [[nodiscard]] auto emit_object(const llvm::Module& llvm_module,
                                   const std::string& output_path) const noexcept -> bool;

    [[nodiscard]] auto error_count() const noexcept -> std::uint32_t;

private:
    tether::core::DiagSink* sink_ = nullptr;
    OptimizationLevel level_ = OptimizationLevel::o0;
    std::unique_ptr<llvm::LLVMContext> context_;
    std::unique_ptr<llvm::TargetMachine> target_machine_;
    void* resolver_context_ = nullptr;
    tether::ir::NameTextResolver resolver_ = nullptr;
    std::uint32_t errors_ = 0;
};

[[nodiscard]] auto initialize_native_targets() noexcept -> bool;

}

// CEP:ID: CODEGEN-011
