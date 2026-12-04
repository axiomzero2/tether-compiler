// CEP:FILE: include/tether/verify/verify.hpp
// CEP:WHAT: The verification engine surface (TTH-006): proof-obligation and trusted-assumption records, generation from a checked program, deterministic manifest writing, verdict loading, and the Profile C discharge gate.
// CEP:WHY: Profiles B and C require obligations generated from contract clauses (requires, ensures, decreases) with one defined meaning; the engine encodes them as bounded SMT-LIB2 queries per CEP-SMT-01 and gates compilation on discharged verdicts.
// CEP:CLASS: CC
// CEP:STATUS: complete
// CEP:FAILURE: generation returns a manifest that records unsupported constructs instead of guessing; writing reports io failure; Profile C gating emits verify_* diagnostics for undischarged or unauthorized items.
// CEP:ASSUMES: the type checker and borrow checker accepted the program; contract payloads are bool-typed (SEMA-114); the name resolver outlives the call.
// CEP:COST: one bounded symbolic walk per contracted function; query files are plain text.
// CEP:EVIDENCE: tests/unit/verify/verify_test.cpp; the conformance profile cases; the verification harness in verification/.

#pragma once

#include <map>
#include <string>
#include <vector>

#include "tether/ast/ast.hpp"
#include "tether/core/diag.hpp"
#include "tether/ir/tir.hpp"
#include "tether/sema/typecheck.hpp"

namespace tether::verify {

// The verification profiles of TTH-006 section 4.2.
enum class Profile : std::uint8_t {
    standard = 0,   // A: contracts checked, no proving.
    verification,   // B: obligations generated and reported.
    verified,       // C: required obligations must be discharged.
};

// Encoding state of CEP-SMT-01 section 2.3 as recorded at generation time.
// Generation never claims a verdict; the harness classifies SAT/UNSAT.
enum class Encoding : std::uint8_t {
    encoded = 0,          // a bounded query was produced.
    translation_failure,  // the payload or body uses an unencodable construct.
};

// One bounded verification query derived from a contract clause.
struct ProofObligation {
    std::string id;             // tether.obl.<function>.<kind>.<ordinal>
    std::string function;       // enclosing function display name.
    std::string kind;           // ensures | call_argument
    std::string payload;        // the clause text of record.
    Encoding encoding = Encoding::encoded;
    std::string limitation;     // nonempty when the bound excludes behavior.
    bool required = false;      // Profile C gating set.
    std::string query_file;     // file name under the obligations directory.
    std::string query_text;     // the SMT-LIB2 query text of record.
};

// One trusted assumption of TTH-006 section 4.4: a precondition the analyzed
// function leans on. The verdicts file must authorize every assumption.
struct TrustedAssumption {
    std::string function;
    std::string kind;    // requires
    std::string payload;
};

struct VerificationManifest {
    std::vector<ProofObligation> obligations;
    std::vector<TrustedAssumption> assumptions;
    std::uint32_t translation_failures = 0;
    std::uint32_t bound_limited = 0;
};

class Engine {
public:
    Engine(core::BumpArena& arena, core::DiagSink& sink) noexcept;

    // Installs the name-text hook used for identifier display in encodings.
    auto set_name_text_resolver(void* context,
                                ir::NameTextResolver resolver) noexcept -> void;

    // Walks every function of the checked program and encodes the contract
    // obligations. Deterministic: obligations sort by function and ordinal.
    [[nodiscard]] auto generate(const sema::CheckedProgram& program) noexcept
        -> VerificationManifest;

    // Writes the obligations directory: manifest.json plus one .smt2 query per
    // encoded obligation. Returns false on io failure.
    [[nodiscard]] static auto write_manifest(const VerificationManifest& manifest,
                                             const std::string& directory) noexcept -> bool;

    // Loads a verdicts file keyed by obligation id. Missing file yields empty.
    [[nodiscard]] static auto load_verdicts(const std::string& path) noexcept
        -> std::map<std::string, std::string>;

    // Reads the authorized_assumptions array of a verdicts file as payload
    // texts; empty when absent.
    [[nodiscard]] static auto load_authorized_assumptions(const std::string& path) noexcept
        -> std::vector<std::string>;

    // Profile C gate: emits verify_missing_verdicts, verify_unproven_obligation,
    // or verify_unauthorized_assumption diagnostics. Returns true when every
    // required obligation is discharged and every assumption is authorized.
    [[nodiscard]] auto gate_profile_c(const VerificationManifest& manifest,
                                      const std::map<std::string, std::string>& verdicts,
                                      const std::vector<std::string>& authorized) noexcept -> bool;

    [[nodiscard]] auto error_count() const noexcept -> std::uint32_t;

private:
    core::BumpArena* arena_ = nullptr;
    core::DiagSink* sink_ = nullptr;
    void* resolver_context_ = nullptr;
    ir::NameTextResolver resolver_ = nullptr;
    std::uint32_t errors_ = 0;
};

}  // namespace tether::verify

// CEP:ID: VERIFY-000
