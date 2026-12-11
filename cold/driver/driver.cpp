// CEP:FILE: cold/driver/driver.cpp
// CEP:WHAT: Compiler driver: option parsing, the lex-parse-check-borrow-lower-emit pipeline, deterministic diagnostic printing, and exit codes.
// CEP:WHY: The driver chains every stage with explicit failure at each boundary; a nonzero error count at any stage blocks the next one (TTH-019 section 3.4 phase contracts).
// CEP:CLASS: CEP-1
// CEP:STATUS: complete
// CEP:FAILURE: returns ExitCode::diagnostics on any diagnostic, usage on bad options, io_error on unreadable input or unwritable output, capacity on arena exhaustion, and internal only for unreachable pipeline inconsistencies.
// CEP:ASSUMES: input files are UTF-8 sources within k_max_source_bytes; the interner vocabulary is seeded by the parser before sema runs.
// CEP:COST: pipeline cost is the sum of stage costs; diagnostics print once, sorted.
// CEP:EVIDENCE: tests/conformance/conformance_main.cpp asserts exit codes end to end; tests/unit assert per-stage behavior.

#include "tether/driver/driver.hpp"

#include <cstdio>
#include <map>
#include <memory>
#include <new>
#include <string>
#include <utility>
#include <vector>

#include "tether/codegen/codegen.hpp"

#include "llvm/IR/Module.h"
#include "tether/core/diag_sink.hpp"
#include "tether/core/limits.hpp"
#include "tether/ir/tir.hpp"
#include "tether/lexer/lexer.hpp"
#include "tether/parser/parser.hpp"
#include "tether/sema/borrow.hpp"
#include "tether/sema/typecheck.hpp"
#include "tether/verify/verify.hpp"

namespace tether::driver {

namespace {

// Length of the accepted "-O<level>" optimization flag form.
constexpr std::size_t k_opt_flag_length = 3U;

// Length of the "--obligations=" option prefix; matches the usage spelling.
constexpr std::size_t k_obligations_prefix_len = 14U;

// Length of the "--obligation-verdicts=" option prefix; matches the spelling.
constexpr std::size_t k_verdicts_prefix_len = 22U;

// Minimum program arena reservation; scales with the total source length.
constexpr std::size_t k_min_program_arena_bytes = 1U << 24U;

// CEP:WHAT: Bridges interned identifier ids to text through the parser-owned interner.
// CEP:WHY: TIR construction and emission need stable symbol names; the interner is the single text authority.
// CEP:STATUS: complete
// CEP:FAILURE: returns false for ids beyond the interner count; the caller falls back to synthetic names.
// CEP:ASSUMES: the interner outlives the resolver hook.
// CEP:COST: O(1).
// CEP:EVIDENCE: conformance emission cases.
auto interner_text_resolver(void* context, std::uint32_t id, std::string_view* text) noexcept -> bool {
    auto* interner = static_cast<tether::lexer::Interner*>(context);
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

// CEP:WHAT: Prints the sorted diagnostic record set prefixed by the owning file's path.
// CEP:WHY: Diagnostics must reach stderr exactly once, deterministically ordered, with per-file source attribution (TTH-002 sections 3.3 and 15.3).
// CEP:STATUS: complete
// CEP:FAILURE: none beyond stream failure, which the exit code path ignores by design.
// CEP:ASSUMES: the sink retained the records (bounded by kMaxStoredDiagnostics); diagnostic file ids index the paths table, with <source> as the fallback for in-memory runs.
// CEP:COST: O(diagnostics).
// CEP:EVIDENCE: conformance diagnostic cases.
auto print_diagnostics(const core::CountingSink& sink, const std::vector<std::string>& paths) noexcept -> void {
    for (const core::Diagnostic& diagnostic : sink.diagnostics()) {
        const std::uint32_t file = diagnostic.range.begin.file;
        const char* name = file < paths.size() && !paths[file].empty() ? paths[file].c_str() : "<source>";
        const std::string formatted = core::format_diagnostic(diagnostic);
        std::fprintf(stderr, "%s:%llu:%llu: %s\n",
                     name,
                     static_cast<unsigned long long>(diagnostic.range.begin.line),
                     static_cast<unsigned long long>(diagnostic.range.begin.column),
                     formatted.c_str());
    }
}

// One loaded compilation unit: its input path (for diagnostics and the
// obligations default) and its bytes.
struct SourceBuffer {
    std::string path;
    std::string text;
};

// CEP:WHAT: Runs the full pipeline over the program's compilation units with one shared arena, one shared interner, and one diagnostic sink.
// CEP:WHY: Every entry point (file run, in-memory run, tests) shares exactly one deterministic stage order; multi-file programs parse with file ids and resolve cross-file through one interner space (TTH-002 sections 2.3 and 3.3).
// CEP:STATUS: complete
// CEP:FAILURE: returns the mapped exit code; stops after the requested stage with a stage summary on stdout.
// CEP:ASSUMES: source bytes are valid UTF-8 within limits; the caller owns the sink lifetime.
// CEP:COST: sum of stage costs; one arena sized from the total source length.
// CEP:EVIDENCE: conformance suite end to end including the multi-file rows.
// CEP:ID: DRIVER-100
auto run_program_pipeline(const std::vector<SourceBuffer>& sources, const Options& options,
                          core::DiagSink& diagnostics) noexcept -> ExitCode {
    std::size_t arena_bytes = k_min_program_arena_bytes;
    for (const SourceBuffer& source : sources) {
        arena_bytes += source.text.size() * 96U;
    }
    const std::unique_ptr<std::byte[]> storage(new (std::nothrow) std::byte[arena_bytes]);
    if (storage == nullptr) {
        return ExitCode::capacity;
    }
    core::BumpArena arena{};
    arena.reserve(std::span<std::byte>(storage.get(), arena_bytes));

    lexer::Interner interner{};
    if (!interner.reserve(arena, core::k_max_interner_entries)) {
        return ExitCode::capacity;
    }
    std::vector<parser::Parser> parsers{};
    parsers.reserve(sources.size());
    std::vector<ast::Module*> modules{};
    modules.reserve(sources.size());
    for (std::size_t index = 0; index < sources.size(); index += 1U) {
        parsers.emplace_back(sources[index].text, arena, diagnostics,
                             static_cast<std::uint32_t>(index), &interner);
        ast::Module* module = parsers.back().parse_unit();
        if (module == nullptr) {
            return ExitCode::internal;
        }
        modules.push_back(module);
    }
    if (diagnostics.error_count() != 0U) {
        return ExitCode::diagnostics;
    }
    if (options.stop_after == Stage::parse) {
        std::printf("stage parse ok\n");
        return ExitCode::success;
    }

    sema::TypeChecker checker(arena, diagnostics);
    const bool checked = checker.check(std::span<ast::Module* const>{modules.data(), modules.size()});
    if (!checked || diagnostics.error_count() != 0U) {
        return ExitCode::diagnostics;
    }
    if (options.stop_after == Stage::typecheck) {
        std::printf("stage typecheck ok\n");
        return ExitCode::success;
    }

    sema::BorrowChecker borrow_checker(arena, diagnostics);
    const bool borrowed = borrow_checker.check(checker.result());
    if (!borrowed || diagnostics.error_count() != 0U) {
        return ExitCode::diagnostics;
    }
    if (options.stop_after == Stage::borrowcheck) {
        std::printf("stage borrowcheck ok\n");
        return ExitCode::success;
    }

    // The verification engine (TTH-006): profiles B and C generate the
    // obligations of the checked program; profile C additionally gates on
    // discharged verdicts and authorized assumptions (TTH-RULE-004).
    if (options.profile != verify::Profile::standard
        || options.emit_mode == codegen::EmitMode::obligations) {
        verify::Engine engine(arena, diagnostics);
        engine.set_name_text_resolver(&interner, interner_text_resolver);
        const verify::VerificationManifest manifest = engine.generate(checker.result());
        if (diagnostics.error_count() != 0U) {
            return ExitCode::diagnostics;
        }
        const std::string obligations_dir = options.obligations_dir.empty()
            ? sources.front().path + ".obligations" : options.obligations_dir;
        if (!verify::Engine::write_manifest(manifest, obligations_dir)) {
            return ExitCode::io_error;
        }
        if (options.profile == verify::Profile::verified) {
            const std::map<std::string, std::string> verdicts =
                verify::Engine::load_verdicts(options.verdicts_path);
            const std::vector<std::string> authorized =
                verify::Engine::load_authorized_assumptions(options.verdicts_path);
            if (!engine.gate_profile_c(manifest, verdicts, authorized)) {
                return ExitCode::diagnostics;
            }
        }
        if (options.stop_after == Stage::verify) {
            std::printf("stage verify ok\n");
            return ExitCode::success;
        }
        if (options.emit_mode == codegen::EmitMode::obligations) {
            std::printf("obligations written\n");
            return ExitCode::success;
        }
    }

    ir::TirBuilder tir_builder(arena, diagnostics);
    tir_builder.set_name_text_resolver(&interner, interner_text_resolver);
    const bool lowered = tir_builder.build(checker.result());
    if (!lowered || diagnostics.error_count() != 0U) {
        return ExitCode::diagnostics;
    }
    if (options.stop_after == Stage::tir) {
        std::printf("stage tir ok\n");
        return ExitCode::success;
    }

    codegen::LlvmEmitter emitter(diagnostics, options.optimization);
    emitter.set_name_text_resolver(&interner, interner_text_resolver);
    std::unique_ptr<llvm::Module> llvm_module =
        emitter.emit_module(tir_builder.result(), "tether_module", options.verify_ir);
    if (llvm_module == nullptr || diagnostics.error_count() != 0U) {
        return ExitCode::diagnostics;
    }
    if (options.emit_mode == codegen::EmitMode::llvm_ir_text) {
        std::unique_ptr<std::string> text = emitter.emit_text(*llvm_module);
        if (text == nullptr) {
            return ExitCode::io_error;
        }
        std::FILE* out = std::fopen(options.output_path.c_str(), "w");
        if (out == nullptr) {
            return ExitCode::io_error;
        }
        const std::size_t written = std::fwrite(text->data(), 1U, text->size(), out);
        std::fclose(out);
        if (written != text->size()) {
            return ExitCode::io_error;
        }
        return ExitCode::success;
    }
    if (options.emit_mode == codegen::EmitMode::object_file) {
        if (!emitter.emit_object(*llvm_module, options.output_path)) {
            return ExitCode::io_error;
        }
        return ExitCode::success;
    }
    // Executables and libraries are outside the 0.1 driver contract.
    return ExitCode::usage;
}

}  // namespace

// CEP:WHAT: Parses command-line options into the pipeline configuration; every non-option argument becomes one input file of the program.
// CEP:WHY: One deterministic option grammar keeps CLI behavior testable (TTH-013 build configuration explicitness); multi-file programs are plain input lists (TTH-002 section 2.3).
// CEP:STATUS: complete
// CEP:FAILURE: returns usage for unknown options, missing arguments, or unsupported emit modes.
// CEP:ASSUMES: argument count and values come from the process command line.
// CEP:COST: O(arguments).
// CEP:EVIDENCE: conformance usage cases.
// CEP:ID: DRIVER-101
[[nodiscard]] auto Invocation::parse(std::span<const char* const> arguments) noexcept
    -> std::expected<Options, ExitCode> {
    Options options{};
    for (std::size_t index = 0; index < arguments.size(); index += 1U) {
        const std::string_view argument = arguments[index];
        if (argument == "--version" || argument == "-V") {
            std::fputs(version_banner().data(), stdout);
            std::fputc('\n', stdout);
            return std::unexpected(ExitCode::success);
        }
        if (argument == "-o") {
            if (index + 1U >= arguments.size()) {
                return std::unexpected(ExitCode::usage);
            }
            index += 1U;
            options.output_path = std::string(arguments[index]);
            continue;
        }
        if (argument.rfind("--emit=", 0U) == 0U) {
            const std::string_view mode = argument.substr(7U);
            if (mode == "ir") {
                options.emit_mode = codegen::EmitMode::llvm_ir_text;
            } else if (mode == "obj") {
                options.emit_mode = codegen::EmitMode::object_file;
            } else if (mode == "obligations") {
                options.emit_mode = codegen::EmitMode::obligations;
            } else {
                return std::unexpected(ExitCode::usage);
            }
            continue;
        }
        if (argument.rfind("--profile=", 0U) == 0U) {
            const std::string_view profile = argument.substr(10U);
            if (profile == "A") {
                options.profile = verify::Profile::standard;
            } else if (profile == "B") {
                options.profile = verify::Profile::verification;
            } else if (profile == "C") {
                options.profile = verify::Profile::verified;
            } else {
                return std::unexpected(ExitCode::usage);
            }
            continue;
        }
        if (argument.rfind("--obligations=", 0U) == 0U) {
            options.obligations_dir = std::string(argument.substr(k_obligations_prefix_len));
            continue;
        }
        if (argument.rfind("--obligation-verdicts=", 0U) == 0U) {
            options.verdicts_path = std::string(argument.substr(k_verdicts_prefix_len));
            continue;
        }
        if (argument.rfind("--stop-after=", 0U) == 0U) {
            const std::string_view stage = argument.substr(13U);
            if (stage == "lex") {
                options.stop_after = Stage::lex;
            } else if (stage == "parse") {
                options.stop_after = Stage::parse;
            } else if (stage == "typecheck") {
                options.stop_after = Stage::typecheck;
            } else if (stage == "borrowcheck") {
                options.stop_after = Stage::borrowcheck;
            } else if (stage == "verify") {
                options.stop_after = Stage::verify;
            } else if (stage == "tir") {
                options.stop_after = Stage::tir;
            } else if (stage == "codegen") {
                options.stop_after = Stage::codegen;
            } else {
                return std::unexpected(ExitCode::usage);
            }
            continue;
        }
        if (argument == "--no-verify") {
            options.verify_ir = false;
            continue;
        }
        if (argument.size() == k_opt_flag_length && argument[0U] == '-' && argument[1U] == 'O') {
            const char level = argument[2U];
            if (level == '0') {
                options.optimization = codegen::OptimizationLevel::o0;
            } else if (level == '1') {
                options.optimization = codegen::OptimizationLevel::o1;
            } else if (level == '2') {
                options.optimization = codegen::OptimizationLevel::o2;
            } else if (level == '3') {
                options.optimization = codegen::OptimizationLevel::o3;
            } else if (level == 's') {
                options.optimization = codegen::OptimizationLevel::s;
            } else if (level == 'z') {
                options.optimization = codegen::OptimizationLevel::z;
            } else {
                return std::unexpected(ExitCode::usage);
            }
            continue;
        }
        if (!argument.empty() && argument[0U] == '-') {
            return std::unexpected(ExitCode::usage);
        }
        if (options.input_paths.size() >= core::k_max_input_files) {
            return std::unexpected(ExitCode::usage);
        }
        options.input_paths.emplace_back(argument);
    }
    if (options.input_paths.empty()) {
        return std::unexpected(ExitCode::usage);
    }
    if (options.output_path.empty()) {
        options.output_path = "a.o";
    }
    return options;
}

// CEP:ID: DRIVER-105
// CEP:WHAT: Loads every input file into memory in input order; file ids are the resulting positions.
// CEP:WHY: Multi-file programs load once, up front, so the pipeline sees a complete program and every diagnostic carries the right file identity.
// CEP:STATUS: complete
// CEP:FAILURE: returns unexpected(io_error) for unreadable input and unexpected(capacity) for files beyond k_max_source_bytes.
// CEP:ASSUMES: input paths name regular files within k_max_input_files.
// CEP:COST: O(total file size).
// CEP:EVIDENCE: conformance file cases including the multi-file rows.
[[nodiscard]] auto load_sources(const Options& options) noexcept
    -> std::expected<std::vector<SourceBuffer>, ExitCode> {
    std::vector<SourceBuffer> sources{};
    sources.reserve(options.input_paths.size());
    for (const std::string& path : options.input_paths) {
        std::FILE* input = std::fopen(path.c_str(), "rb");
        if (input == nullptr) {
            return std::unexpected(ExitCode::io_error);
        }
        if (std::fseek(input, 0, SEEK_END) != 0) {
            std::fclose(input);
            return std::unexpected(ExitCode::io_error);
        }
        const long size = std::ftell(input);
        if (size < 0 || static_cast<std::size_t>(size) > core::k_max_source_bytes) {
            std::fclose(input);
            return size < 0 ? std::unexpected(ExitCode::io_error) : std::unexpected(ExitCode::capacity);
        }
        std::rewind(input);
        SourceBuffer buffer{};
        buffer.path = path;
        buffer.text.resize(static_cast<std::size_t>(size), '\0');
        const std::size_t read = size != 0 ? std::fread(buffer.text.data(), 1U, buffer.text.size(), input) : 0U;
        std::fclose(input);
        if (read != buffer.text.size()) {
            return std::unexpected(ExitCode::io_error);
        }
        sources.push_back(std::move(buffer));
    }
    return sources;
}

// CEP:WHAT: Runs the pipeline over the input files and prints sorted diagnostics with their file paths.
// CEP:WHY: The CLI entry needs file I/O with explicit io_error mapping and per-file diagnostic attribution.
// CEP:STATUS: complete
// CEP:FAILURE: returns io_error or capacity for load failures; diagnostics map through run_program_pipeline.
// CEP:ASSUMES: the input paths name regular files.
// CEP:COST: O(total file size) plus pipeline cost.
// CEP:EVIDENCE: conformance file cases.
// CEP:ID: DRIVER-102
[[nodiscard]] auto Invocation::run(const Options& options) noexcept -> ExitCode {
    const std::expected<std::vector<SourceBuffer>, ExitCode> loaded = load_sources(options);
    if (!loaded.has_value()) {
        return loaded.error();
    }
    core::CountingSink sink{};
    const ExitCode code = run_program_pipeline(loaded.value(), options, sink);
    if (code == ExitCode::diagnostics) {
        print_diagnostics(sink, options.input_paths);
    }
    return code;
}

// CEP:WHAT: Reads the input files and runs the program pipeline with the caller-supplied diagnostic sink.
// CEP:WHY: programmatic callers own diagnostic routing; only the CLI entry prints to stderr.
// CEP:STATUS: complete
// CEP:FAILURE: io_error on unreadable input; capacity when a file exceeds k_max_source_bytes.
// CEP:ASSUMES: the input paths name regular files; the caller's sink outlives the call.
// CEP:COST: O(total file size) plus pipeline cost.
// CEP:EVIDENCE: the conformance file cases pin the shared pipeline and exit codes.
// CEP:ID: DRIVER-103
[[nodiscard]] auto Invocation::run(const Options& options, core::DiagSink& diagnostics) noexcept -> ExitCode {
    const std::expected<std::vector<SourceBuffer>, ExitCode> loaded = load_sources(options);
    if (!loaded.has_value()) {
        return loaded.error();
    }
    return run_program_pipeline(loaded.value(), options, diagnostics);
}

// CEP:WHAT: Runs the pipeline over in-memory source with diagnostics routed to the given sink.
// CEP:WHY: Tests assert on sink contents; the file entry routes them to stderr instead.
// CEP:STATUS: complete
// CEP:FAILURE: stage failures return diagnostics without partial artifacts.
// CEP:ASSUMES: the source view outlives the call.
// CEP:COST: pipeline cost.
// CEP:EVIDENCE: conformance in-memory cases.
[[nodiscard]] auto Invocation::run_source(std::string_view source, const Options& options,
                                          core::DiagSink& diagnostics) noexcept -> ExitCode {
    SourceBuffer buffer{};
    buffer.path = options.input_paths.empty() ? std::string{} : options.input_paths.front();
    buffer.text = std::string(source);
    const std::vector<SourceBuffer> sources{std::move(buffer)};
    return run_program_pipeline(sources, options, diagnostics);
}

// CEP:ID: DRIVER-106
// CEP:WHAT: In-memory entry that owns a sink and prints diagnostics like the file path does.
// CEP:WHY: gives the CLI-shaped diagnostic printing to sources that never touch the filesystem.
// CEP:STATUS: complete
// CEP:FAILURE: stage failures return diagnostics after printing the sorted sink records.
// CEP:ASSUMES: the source view outlives the call.
// CEP:COST: pipeline cost plus one diagnostic print pass.
// CEP:EVIDENCE: the conformance in-memory cases pin the shared pipeline and exit codes.
[[nodiscard]] auto Invocation::run_source(std::string_view source, const Options& options) noexcept -> ExitCode {
    core::CountingSink sink{};
    SourceBuffer buffer{};
    buffer.path = options.input_paths.empty() ? std::string{} : options.input_paths.front();
    buffer.text = std::string(source);
    const std::vector<SourceBuffer> sources{std::move(buffer)};
    const ExitCode code = run_program_pipeline(sources, options, sink);
    if (code == ExitCode::diagnostics) {
        print_diagnostics(sink, options.input_paths);
    }
    return code;
}

// CEP:WHAT: The version banner states the compiler version and the pinned LLVM release.
// CEP:STATUS: complete
// CEP:FAILURE: none.
// CEP:ASSUMES: none.
// CEP:COST: constant.
// CEP:EVIDENCE: conformance version case.
[[nodiscard]] auto Invocation::version_banner() noexcept -> std::string_view {
    return "tetherc 0.1.0 (LLVM 23.1.7)";
}

}

// CEP:ID: DRIVER-000
