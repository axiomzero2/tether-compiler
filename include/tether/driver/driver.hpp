// CEP:FILE: include/tether/driver/driver.hpp
// CEP:WHAT: Compiler driver: option parsing, pipeline orchestration, and exit codes.
// CEP:WHY: The driver chains lexing, parsing, checking, borrow analysis, TIR construction, and LLVM emission with deterministic ordering and explicit failure.
// CEP:CLASS: CC
// CEP:STATUS: complete
// CEP:FAILURE: returns nonzero exit codes on diagnostics or I/O failure; never throws across the pipeline boundary.
// CEP:ASSUMES: invoked as a command-line process; input files are trusted repository sources or user programs.
// CEP:COST: pipeline cost is the sum of stage costs; diagnostics are printed once, sorted.
// CEP:EVIDENCE: integration tests tests/conformance/; golden tests tests/golden/.

#pragma once

#include <expected>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "tether/codegen/codegen.hpp"
#include "tether/core/diag.hpp"
#include "tether/verify/verify.hpp"

namespace tether::driver {

enum class Stage : std::uint8_t {
    lex = 0,
    parse,
    typecheck,
    borrowcheck,
    verify,
    tir,
    codegen,
};

enum class ExitCode : std::uint8_t {
    success = 0,
    diagnostics = 1,
    usage = 2,
    io_error = 3,
    capacity = 4,
    internal = 5,
};

struct Options {
    // The program's compilation units in input order; file ids are the
    // positions of this vector (TTH-002 sections 2.3 and 3.3).
    std::vector<std::string> input_paths;
    std::string output_path;
    std::string obligations_dir;
    std::string verdicts_path;
    codegen::EmitMode emit_mode = codegen::EmitMode::llvm_ir_text;
    codegen::OptimizationLevel optimization = codegen::OptimizationLevel::o0;
    Stage stop_after = Stage::codegen;
    verify::Profile profile = verify::Profile::standard;
    bool verify_ir = true;
};

struct Invocation {
    [[nodiscard]] static auto parse(std::span<const char* const> arguments) noexcept
        -> std::expected<Options, ExitCode>;

    [[nodiscard]] static auto run(const Options& options) noexcept -> ExitCode;

    // Compiles in-memory source text; identical pipeline and exit codes as run.
    // The diagnostics overload routes every diagnostic to the given sink
    // instead of printing the sorted list to stderr.
    [[nodiscard]] static auto run(const Options& options,
                                  core::DiagSink& diagnostics) noexcept -> ExitCode;
    [[nodiscard]] static auto run_source(std::string_view source,
                                         const Options& options) noexcept -> ExitCode;
    [[nodiscard]] static auto run_source(std::string_view source, const Options& options,
                                         core::DiagSink& diagnostics) noexcept -> ExitCode;

    [[nodiscard]] static auto version_banner() noexcept -> std::string_view;
};

}

// CEP:ID: DRIVER-012
