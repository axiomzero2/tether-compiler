// CEP:FILE: tests/unit/verify/verify_test.cpp
// CEP:WHAT: Driver of the verification engine unit suite (TTH-006): contract payload typechecking, obligation generation over in-memory modules, bounded-walk limitations, call-payload translation failures, the decreases row, deterministic manifest writing, verdict loading, and the Profile C discharge gate.
// CEP:WHY: Profiles B and C gate compilation on generated obligations, so every engine behavior named in TTH-006 and CEP-SMT-01 must be pinned by a named case: the manifest record shape, the bounded query encoding of the reference fixture, the limitation protocol, and the gate's three diagnostics.
// CEP:CLASS: CC
// CEP:STATUS: complete
// CEP:FAILURE: a failed assertion aborts the binary through the standard assert path (-UNDEBUG); no silent substitutions exist.
// CEP:ASSUMES: cases compile small in-memory sources through the real Parser and TypeChecker exactly like the driver front end, then run verify::Engine over the checked program; the engine consumes the parser-owned interner for display names; temp artifacts live under /tmp and are removed by the case that made them.
// CEP:COST: milliseconds per case; each case owns a fresh session (arena, sink, parser, checker) and, for the artifact cases, one uniquely named directory tree.
// CEP:EVIDENCE: main() exits zero only when every assertion of this program holds.

#include <cassert>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <map>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "../test_case.hpp"

#include "tether/core/arena.hpp"
#include "tether/core/diag.hpp"
#include "tether/core/diag_sink.hpp"
#include "tether/lexer/lexer.hpp"
#include "tether/parser/parser.hpp"
#include "tether/sema/typecheck.hpp"
#include "tether/verify/verify.hpp"

namespace tether::verify_test {

namespace ast = tether::ast;
namespace core = tether::core;
namespace lexer = tether::lexer;
namespace parser = tether::parser;
namespace sema = tether::sema;
namespace verify = tether::verify;

using DiagId = core::DiagId;

// --- Constants (no bare numeric literals beyond zero and one in case bodies). ---

constexpr std::size_t kSessionArenaBytes = 1U << 23U;

// The reference fixture of TTH-006: parameters, one requires, one ensures
// binding result, and a checked add whose overflow path diverges.
constexpr std::string_view kBumpSource =
    "fn bump(small: u32, delta: u32) -> u32 effects { panic }\n"
    "requires small <= 2147483647_u32;\n"
    "ensures result >= small;\n"
    "{\n"
    "    let bumped: u32 = small + delta;\n"
    "    return bumped;\n"
    "}\n";

constexpr std::string_view kNotBoolSource =
    "fn bump(small: u32, delta: u32) -> u32 effects { panic }\n"
    "requires small + delta;\n"
    "ensures result >= small;\n"
    "{\n"
    "    let bumped: u32 = small + delta;\n"
    "    return bumped;\n"
    "}\n";

constexpr std::string_view kLoopSource =
    "fn clamp(small: u32) -> u32 effects { panic }\n"
    "requires small <= 2147483647_u32;\n"
    "ensures result >= 0_u32;\n"
    "{\n"
    "    let mut total: u32 = small;\n"
    "    while (total < 100_u32) {\n"
    "        total = total + 1_u32;\n"
    "    }\n"
    "    return total;\n"
    "}\n";

constexpr std::string_view kCallPayloadSource =
    "fn flag(small: u32) -> bool effects { panic }\n"
    "{\n"
    "    return true;\n"
    "}\n"
    "\n"
    "fn probe(small: u32) -> u32 effects { panic }\n"
    "requires small <= 2147483647_u32;\n"
    "ensures flag(result);\n"
    "{\n"
    "    return small;\n"
    "}\n";

constexpr std::string_view kDecreasesSource =
    "fn descend(top: u32) -> u32 effects { panic }\n"
    "requires top <= 2147483647_u32;\n"
    "decreases top > 0_u32;\n"
    "{\n"
    "    return top;\n"
    "}\n";

constexpr std::string_view kBumpObligationId = "tether.obl.bump.ensures.1";
constexpr std::string_view kBumpRequiresPayload = "small <= 2147483647_u32";
constexpr std::string_view kDescendObligationId = "tether.obl.descend.decreases.1";

constexpr std::string_view kDemoObligationId = "tether.obl.demo.ensures.1";
constexpr std::string_view kDemoPayload = "small <= 2147483647_u32";
constexpr std::string_view kDemoQueryFile = "demo.ensures.1.smt2";
constexpr std::string_view kDemoQueryText = "(check-sat)\n";

// --- Session fixture and helpers. ---

struct Session {
    std::vector<std::byte> storage{};
    core::BumpArena arena{};
    core::CountingSink sink{};
    std::optional<parser::Parser> parser{};
    std::optional<sema::TypeChecker> checker{};
};

// CEP:WHAT: Name-resolution hook mapping an engine or checker name id to text owned by the parser's interner.
// CEP:WHY: The verification engine spells parameters, payloads, and function names through the same resolver the driver installs.
// CEP:STATUS: complete
// CEP:FAILURE: returns false for a null interner, a bad id, or empty text, leaving the slot unset.
// CEP:ASSUMES: the context pointer is the parser's lexer::Interner and ids run 1..size.
// CEP:COST: O(1) per lookup.
// CEP:EVIDENCE: wired by generate_manifest for every case of this program.
// CEP:ID: TEST-120
auto resolve_interner_text(void* context, std::uint32_t id, std::string_view* text) noexcept -> bool {
    auto* interner = static_cast<lexer::Interner*>(context);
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

// CEP:WHAT: prepares one test session with a fresh arena reservation.
// CEP:WHY: every case needs an isolated, deterministic memory setup matching the parser construction contract.
// CEP:STATUS: complete
// CEP:FAILURE: none; the reservation only installs the storage span.
// CEP:ASSUMES: the session storage vector is empty or resizable before the call.
// CEP:COST: one arena reservation per session.
// CEP:EVIDENCE: used by every gate case of this program.
// CEP:ID: TEST-121
auto open_session(Session& session) -> void {
    session.storage.assign(kSessionArenaBytes, std::byte{0});
    session.arena.reserve(std::span<std::byte>{session.storage.data(), session.storage.size()});
}

// CEP:WHAT: Runs parse and typecheck over the case source and returns the checked program without verdict assertions.
// CEP:WHY: accept and reject cases share one front end; each case asserts the sink state it pins.
// CEP:STATUS: complete
// CEP:FAILURE: a null module or a parse diagnostic aborts through the assert contract after printing what was seen.
// CEP:ASSUMES: the parser and checker outlive the returned program through the owned optional members.
// CEP:COST: one front-end pass over a small source.
// CEP:EVIDENCE: used by every case of this program.
// CEP:ID: TEST-122
auto run_front_end(Session& session, std::string_view source) -> const sema::CheckedProgram& {
    open_session(session);
    session.parser.emplace(source, session.arena, session.sink);
    ast::Module* module = session.parser->parse_unit();
    assert(module != nullptr);
    if (session.sink.error_count() != 0U) {
        for (const core::Diagnostic& diagnostic : session.sink.diagnostics()) {
            std::printf("      parse diag id=%u\n", static_cast<unsigned>(diagnostic.id));
        }
    }
    assert(session.sink.error_count() == 0U);
    session.checker.emplace(session.arena, session.sink);
    static_cast<void>(session.checker->check(*module));
    return session.checker->result();
}

// CEP:WHAT: Reports whether the session sink holds at least one diagnostic with the given id.
// CEP:WHY: cases assert rule identities, not diagnostic ordering.
// CEP:STATUS: complete
// CEP:FAILURE: a wrong answer surfaces as a failed assert in the calling case.
// CEP:ASSUMES: the sink keeps every diagnostic of the run in its records.
// CEP:COST: O(diagnostics) scan per call.
// CEP:EVIDENCE: used by the rejection and gate cases of this program.
// CEP:ID: TEST-123
auto seen_diagnostic(const Session& session, DiagId id) -> bool {
    for (const core::Diagnostic& record : session.sink.diagnostics()) {
        if (record.id == id) {
            return true;
        }
    }
    return false;
}

// CEP:WHAT: asserts the sink holds no diagnostic at all, printing everything seen first.
// CEP:WHY: accept cases must prove the front end is clean, and a bare assert would hide the reason.
// CEP:STATUS: complete
// CEP:FAILURE: a failing assert aborts the binary after listing the unexpected diagnostics.
// CEP:ASSUMES: the sink records diagnostics in emission order.
// CEP:COST: one scan plus one printf per diagnostic.
// CEP:EVIDENCE: the accept cases of this program.
// CEP:ID: TEST-124
auto assert_clean(Session& session) -> void {
    if (!session.sink.diagnostics().empty()) {
        for (const core::Diagnostic& diagnostic : session.sink.diagnostics()) {
            std::printf("      unexpected diag id=%u\n", static_cast<unsigned>(diagnostic.id));
        }
    }
    assert(session.sink.diagnostics().empty());
}

// CEP:WHAT: Runs the full generation path: front end, engine construction with the interner resolver, and generate().
// CEP:WHY: generation cases must observe the manifest exactly as the driver produces it between checking and lowering.
// CEP:STATUS: complete
// CEP:FAILURE: a failed front-end assert aborts before generation; the manifest is returned regardless of sink state.
// CEP:ASSUMES: the session outlives the call so the parser interner backs every display name.
// CEP:COST: one front-end pass plus one bounded walk per contracted function.
// CEP:EVIDENCE: used by the generation cases of this program.
// CEP:ID: TEST-125
auto generate_manifest(Session& session, std::string_view source) -> verify::VerificationManifest {
    const sema::CheckedProgram& program = run_front_end(session, source);
    verify::Engine engine(session.arena, session.sink);
    engine.set_name_text_resolver(&session.parser->interner(), resolve_interner_text);
    return engine.generate(program);
}

// CEP:WHAT: Creates a uniquely named directory path under /tmp, removing any leftover tree first.
// CEP:WHY: artifact cases need isolated roots that tolerate a previous aborted run without stale files.
// CEP:STATUS: complete
// CEP:FAILURE: none; removal failures are ignored because a stale tree only risks extra files, and write_manifest recreates the root.
// CEP:ASSUMES: /tmp is writable; the counter makes paths unique within one process run.
// CEP:COST: one remove_all attempt per call.
// CEP:EVIDENCE: the write_manifest case of this program.
// CEP:ID: TEST-126
auto temp_directory(const std::string& leaf) -> std::string {
    static std::uint32_t counter = 0U;
    counter += 1U;
    const std::string path = "/tmp/tether_verify_test_" + std::to_string(counter) + "_" + leaf;
    std::error_code ignored{};
    static_cast<void>(std::filesystem::remove_all(path, ignored));
    return path;
}

// CEP:WHAT: Removes one directory tree, ignoring failures.
// CEP:WHY: cases must clean up their /tmp artifacts even when an assert path never ran.
// CEP:STATUS: complete
// CEP:FAILURE: none; a failed removal leaves an empty directory under /tmp at worst.
// CEP:ASSUMES: the path was created by temp_directory of the same run or is already gone.
// CEP:COST: one remove_all attempt per call.
// CEP:EVIDENCE: the artifact cases of this program.
// CEP:ID: TEST-127
auto drop_directory(const std::string& path) -> void {
    std::error_code ignored{};
    static_cast<void>(std::filesystem::remove_all(path, ignored));
}

// CEP:WHAT: Writes one text file completely.
// CEP:WHY: verdict files are inputs to load_verdicts and must land whole before the engine reads them.
// CEP:STATUS: complete
// CEP:FAILURE: a failed fopen, a short write, or a failed fclose aborts through the assert contract.
// CEP:ASSUMES: the parent directory exists.
// CEP:COST: O(bytes).
// CEP:EVIDENCE: the verdict round-trip case of this program.
// CEP:ID: TEST-128
auto write_text_file(const std::string& path, const std::string& content) -> void {
    std::FILE* out = std::fopen(path.c_str(), "w");
    assert(out != nullptr);
    const std::size_t written = std::fwrite(content.data(), 1U, content.size(), out);
    const bool closed = std::fclose(out) == 0;
    assert(closed);
    assert(written == content.size());
}

// CEP:WHAT: Reads one whole text file into a string.
// CEP:WHY: manifest and query assertions read the on-disk artifacts the engine wrote, not in-memory copies.
// CEP:STATUS: complete
// CEP:FAILURE: a missing file, a failed seek, or a short read aborts through the assert contract.
// CEP:ASSUMES: the file is a regular readable file.
// CEP:COST: O(bytes).
// CEP:EVIDENCE: the write_manifest case of this program.
// CEP:ID: TEST-129
auto read_text_file(const std::string& path) -> std::string {
    std::FILE* in = std::fopen(path.c_str(), "rb");
    assert(in != nullptr);
    assert(std::fseek(in, 0, SEEK_END) == 0);
    const long size = std::ftell(in);
    assert(size >= 0);
    std::rewind(in);
    std::string text(static_cast<std::size_t>(size), '\0');
    if (!text.empty()) {
        assert(std::fread(text.data(), 1U, text.size(), in) == text.size());
    }
    const bool closed = std::fclose(in) == 0;
    assert(closed);
    return text;
}

// CEP:WHAT: Builds the hand-constructed demo manifest: one required encoded obligation and one requires assumption.
// CEP:WHY: the artifact and gate cases pin the write, load, and gate contracts on a manifest whose records are known exactly.
// CEP:STATUS: complete
// CEP:FAILURE: none; the records carry the constants of this program.
// CEP:ASSUMES: ProofObligation and TrustedAssumption are plain record types.
// CEP:COST: constant.
// CEP:EVIDENCE: used by every gate case of this program.
// CEP:ID: TEST-130
auto demo_manifest() -> verify::VerificationManifest {
    verify::VerificationManifest manifest;
    verify::ProofObligation obligation;
    obligation.id = std::string(kDemoObligationId);
    obligation.function = "demo";
    obligation.kind = "ensures";
    obligation.payload = "result >= 1_u32";
    obligation.encoding = verify::Encoding::encoded;
    obligation.required = true;
    obligation.query_file = std::string(kDemoQueryFile);
    obligation.query_text = std::string(kDemoQueryText);
    manifest.obligations.push_back(std::move(obligation));
    verify::TrustedAssumption assumption;
    assumption.function = "demo";
    assumption.kind = "requires";
    assumption.payload = std::string(kDemoPayload);
    manifest.assumptions.push_back(std::move(assumption));
    return manifest;
}

// CEP:WHAT: proves SEMA-114's rejection arm: a requires payload of non-bool type emits verify_contract_not_bool.
// CEP:WHY: contracts must carry one defined meaning whether or not proof is enabled; a u32 payload has no truth value.
// CEP:STATUS: complete
// CEP:FAILURE: the case fails when the diagnostic is absent or the front end stayed clean.
// CEP:ASSUMES: the sum small + delta types as u32.
// CEP:COST: one front-end pass.
// CEP:EVIDENCE: verify_contract_not_bool (9012).
// CEP:ID: TEST-200
auto check_requires_payload_not_bool_rejected() -> void {
    Session session{};
    static_cast<void>(run_front_end(session, kNotBoolSource));
    assert(session.sink.error_count() >= 1U);
    assert(seen_diagnostic(session, DiagId::verify_contract_not_bool));
}

// CEP:WHAT: proves SEMA-114's binding arm: an ensures payload referencing the seeded result name typechecks cleanly.
// CEP:WHY: the postcondition name binds to the return type so the engine can encode result against each return path.
// CEP:STATUS: complete
// CEP:FAILURE: the case fails on any diagnostic, printing what was seen.
// CEP:ASSUMES: result is unshadowed in the payload scope.
// CEP:COST: one front-end pass.
// CEP:EVIDENCE: the reference bump fixture of TTH-006.
// CEP:ID: TEST-201
auto check_ensures_result_binding_typechecks() -> void {
    Session session{};
    static_cast<void>(run_front_end(session, kBumpSource));
    assert_clean(session);
}

// CEP:WHAT: proves generation on the reference fixture: one required encoded ensures obligation plus one requires assumption.
// CEP:WHY: the manifest record set is the Profile B artifact contract; id, kind, payload, required, and encoding must match the documented scheme.
// CEP:STATUS: complete
// CEP:FAILURE: any record mismatch or an empty query aborts through the assert contract.
// CEP:ASSUMES: one function, one ensures clause, one requires clause in the fixture.
// CEP:COST: one front-end pass plus one bounded walk.
// CEP:EVIDENCE: tether.obl.bump.ensures.1 with payload "result >= small".
// CEP:ID: TEST-202
auto check_ensures_obligation_and_requires_assumption() -> void {
    Session session{};
    const verify::VerificationManifest manifest = generate_manifest(session, kBumpSource);
    assert(manifest.obligations.size() == 1U);
    const verify::ProofObligation& obligation = manifest.obligations.at(0U);
    assert(obligation.id == kBumpObligationId);
    assert(obligation.function == "bump");
    assert(obligation.kind == "ensures");
    assert(obligation.payload == "result >= small");
    assert(obligation.required);
    assert(obligation.encoding == verify::Encoding::encoded);
    assert(obligation.limitation.empty());
    assert(!obligation.query_text.empty());
    assert(obligation.query_text.find("(check-sat)") != std::string::npos);
    assert(manifest.assumptions.size() == 1U);
    const verify::TrustedAssumption& assumption = manifest.assumptions.at(0U);
    assert(assumption.function == "bump");
    assert(assumption.kind == "requires");
    assert(assumption.payload == kBumpRequiresPayload);
    assert(manifest.translation_failures == 0U);
    assert(manifest.bound_limited == 0U);
}

// CEP:WHAT: pins the bounded query encoding of the reference fixture against the documented CEP-SMT-01 shape.
// CEP:WHY: the query text is the evidence of record for the harness; parameter symbols, the requires path condition, the overflow split, and the violation assertion must appear verbatim.
// CEP:STATUS: complete
// CEP:FAILURE: any missing fragment aborts through the assert contract.
// CEP:ASSUMES: the engine names parameters p_<name>, width-matches u32 to BitVec 32, and splits checked adds off as diverging panic paths.
// CEP:COST: one front-end pass plus one bounded walk.
// CEP:EVIDENCE: the (check-sat) query of tether.obl.bump.ensures.1.
// CEP:ID: TEST-203
auto check_query_encoding_shape() -> void {
    Session session{};
    const verify::VerificationManifest manifest = generate_manifest(session, kBumpSource);
    assert(manifest.obligations.size() == 1U);
    const std::string& query = manifest.obligations.at(0U).query_text;
    assert(query.find("(set-logic ALL)") != std::string::npos);
    assert(query.find("(declare-fun p_small () (_ BitVec 32))") != std::string::npos);
    assert(query.find("(declare-fun p_delta () (_ BitVec 32))") != std::string::npos);
    assert(query.find("(assert (bvule p_small (_ bv2147483647 32)))") != std::string::npos);
    assert(query.find("(assert (not (tether_ovf_add_u32 p_small p_delta)))") != std::string::npos);
    assert(query.find("(assert (not (bvuge (bvadd p_small p_delta) p_small)))") != std::string::npos);
    assert(query.find("(check-sat)") != std::string::npos);
}

// CEP:WHAT: proves the bounded-walk protocol: a while loop keeps the obligation encoded, stamps a nonempty limitation, and counts the function in bound_limited.
// CEP:WHY: generation must record what the bound excludes instead of pretending an unrolled prefix proves the contract (CEP-SMT-01 section 2.2).
// CEP:STATUS: complete
// CEP:FAILURE: a missing limitation, an empty query, or a wrong bound_limited count aborts through the assert contract.
// CEP:ASSUMES: the loop body is outside the encoding subset but the trailing return path stays inside it.
// CEP:COST: one front-end pass plus one bounded walk.
// CEP:EVIDENCE: the clamp fixture with limitation "loops bounded out".
// CEP:ID: TEST-204
auto check_while_loop_bounded_out() -> void {
    Session session{};
    const verify::VerificationManifest manifest = generate_manifest(session, kLoopSource);
    assert(manifest.obligations.size() == 1U);
    const verify::ProofObligation& obligation = manifest.obligations.at(0U);
    assert(obligation.encoding == verify::Encoding::encoded);
    assert(!obligation.limitation.empty());
    assert(obligation.required);
    assert(!obligation.query_file.empty());
    assert(!obligation.query_text.empty());
    assert(manifest.bound_limited == 1U);
    assert(manifest.translation_failures == 0U);
}

// CEP:WHAT: proves the translation-failure protocol: an ensures payload using a call is recorded, never silently dropped.
// CEP:WHY: calls are outside the 0.1 encoding subset; the obligation must carry translation_failure so the Profile C gate can never discharge it.
// CEP:STATUS: complete
// CEP:FAILURE: an encoded status, a nonempty query file, or a zero failure count aborts through the assert contract.
// CEP:ASSUMES: expr_call is unencodable and the body itself stays inside the subset.
// CEP:COST: one front-end pass plus one bounded walk.
// CEP:EVIDENCE: the probe fixture with payload "flag(result)".
// CEP:ID: TEST-205
auto check_call_payload_translation_failure() -> void {
    Session session{};
    const verify::VerificationManifest manifest = generate_manifest(session, kCallPayloadSource);
    assert(manifest.obligations.size() == 1U);
    const verify::ProofObligation& obligation = manifest.obligations.at(0U);
    assert(obligation.encoding == verify::Encoding::translation_failure);
    assert(!obligation.limitation.empty());
    assert(obligation.query_file.empty());
    assert(manifest.translation_failures == 1U);
}

// CEP:WHAT: proves the decreases row: the clause produces a kind "decreases" obligation that is never required and carries no query.
// CEP:WHY: termination obligations are HOL targets in TTH-006, so they must stay outside the Profile C gating set.
// CEP:STATUS: complete
// CEP:FAILURE: a required flag, a query file, or a missing limitation aborts through the assert contract.
// CEP:ASSUMES: the decreases measure types as bool in this fixture because the checker currently requires bool payloads (noted compiler gap).
// CEP:COST: one front-end pass plus one bounded walk.
// CEP:EVIDENCE: tether.obl.descend.decreases.1 with required false.
// CEP:ID: TEST-206
auto check_decreases_obligation_not_required() -> void {
    Session session{};
    const verify::VerificationManifest manifest = generate_manifest(session, kDecreasesSource);
    assert(manifest.obligations.size() == 1U);
    const verify::ProofObligation& obligation = manifest.obligations.at(0U);
    assert(obligation.id == kDescendObligationId);
    assert(obligation.kind == "decreases");
    assert(!obligation.required);
    assert(obligation.query_file.empty());
    assert(!obligation.limitation.empty());
}

// CEP:WHAT: proves the artifact round trip: write_manifest lands manifest.json and the query file, and the verdict file round-trips through load_verdicts and load_authorized_assumptions before the gate passes.
// CEP:WHY: Profile C evidence is exactly these files; the happy path must hold end to end under a unique /tmp root that the case removes afterwards.
// CEP:STATUS: complete
// CEP:FAILURE: any io assert, a wrong loaded record, or a failing gate aborts through the assert contract.
// CEP:ASSUMES: write_manifest creates its own root; the verdict file uses the documented line format.
// CEP:COST: two small file writes plus two file reads plus one gate run.
// CEP:EVIDENCE: manifest.json, demo.ensures.1.smt2, and the proven/authorized verdict file.
// CEP:ID: TEST-207
auto check_write_manifest_and_load_verdicts() -> void {
    const std::string directory = temp_directory("write");
    const verify::VerificationManifest manifest = demo_manifest();
    assert(verify::Engine::write_manifest(manifest, directory));
    const std::string json = read_text_file(directory + "/manifest.json");
    assert(json.find(std::string(kDemoObligationId)) != std::string::npos);
    assert(json.find(std::string(kDemoPayload)) != std::string::npos);
    const std::string query = read_text_file(directory + "/" + std::string(kDemoQueryFile));
    assert(query == kDemoQueryText);
    const std::string verdicts_path = directory + "/verdicts.txt";
    write_text_file(verdicts_path,
                    std::string("proven ") + std::string(kDemoObligationId) + "\n"
                        + std::string("authorized ") + std::string(kDemoPayload) + "\n");
    const std::map<std::string, std::string> verdicts = verify::Engine::load_verdicts(verdicts_path);
    assert(verdicts.size() == 1U);
    assert(verdicts.at(std::string(kDemoObligationId)) == "proven");
    const std::vector<std::string> authorized =
        verify::Engine::load_authorized_assumptions(verdicts_path);
    assert(authorized.size() == 1U);
    assert(authorized.at(0U) == kDemoPayload);
    Session session{};
    open_session(session);
    verify::Engine gate(session.arena, session.sink);
    assert(gate.gate_profile_c(manifest, verdicts, authorized));
    assert(gate.error_count() == 0U);
    assert(session.sink.diagnostics().empty());
    drop_directory(directory);
}

// CEP:WHAT: proves the gate's empty-verdicts arm: an empty verdict map fails with verify_missing_verdicts.
// CEP:WHY: a missing or malformed verdict file must fail the gate loudly instead of counting as silence (TTH-RULE-004).
// CEP:STATUS: complete
// CEP:FAILURE: a passing gate or a missing diagnostic aborts through the assert contract.
// CEP:ASSUMES: the gate returns false before consulting any obligation when the map is empty.
// CEP:COST: one gate run over the demo manifest.
// CEP:EVIDENCE: verify_missing_verdicts (9013).
// CEP:ID: TEST-208
auto check_gate_missing_verdicts_rejected() -> void {
    Session session{};
    open_session(session);
    verify::Engine engine(session.arena, session.sink);
    const verify::VerificationManifest manifest = demo_manifest();
    const std::map<std::string, std::string> verdicts{};
    const std::vector<std::string> authorized{};
    assert(!engine.gate_profile_c(manifest, verdicts, authorized));
    assert(engine.error_count() >= 1U);
    assert(seen_diagnostic(session, DiagId::verify_missing_verdicts));
}

// CEP:WHAT: proves the gate's unproven arm: a required obligation without a proven verdict fails with verify_unproven_obligation.
// CEP:WHY: the gate trusts verdicts only when they say proven for every required id.
// CEP:STATUS: complete
// CEP:FAILURE: a passing gate or a missing diagnostic aborts through the assert contract.
// CEP:ASSUMES: an unproven entry keeps the map nonempty so the missing-verdicts arm does not fire first.
// CEP:COST: one gate run over the demo manifest.
// CEP:EVIDENCE: verify_unproven_obligation (9010).
// CEP:ID: TEST-209
auto check_gate_unproven_obligation_rejected() -> void {
    Session session{};
    open_session(session);
    verify::Engine engine(session.arena, session.sink);
    const verify::VerificationManifest manifest = demo_manifest();
    std::map<std::string, std::string> verdicts{};
    verdicts.emplace(std::string(kDemoObligationId), "unproven");
    const std::vector<std::string> authorized{};
    assert(!engine.gate_profile_c(manifest, verdicts, authorized));
    assert(engine.error_count() >= 1U);
    assert(seen_diagnostic(session, DiagId::verify_unproven_obligation));
}

// CEP:WHAT: proves the gate's authorization arm: a proven obligation with an unauthorized assumption fails with verify_unauthorized_assumption.
// CEP:WHY: trusted requires clauses lean on the verdicts file; a missing authorized line must block Profile C (TTH-006 section 4.4).
// CEP:STATUS: complete
// CEP:FAILURE: a passing gate or a missing diagnostic aborts through the assert contract.
// CEP:ASSUMES: the obligation is proven and encoded so only the assumption check can fail.
// CEP:COST: one gate run over the demo manifest.
// CEP:EVIDENCE: verify_unauthorized_assumption (9014).
// CEP:ID: TEST-210
auto check_gate_unauthorized_assumption_rejected() -> void {
    Session session{};
    open_session(session);
    verify::Engine engine(session.arena, session.sink);
    const verify::VerificationManifest manifest = demo_manifest();
    std::map<std::string, std::string> verdicts{};
    verdicts.emplace(std::string(kDemoObligationId), "proven");
    const std::vector<std::string> authorized{};
    assert(!engine.gate_profile_c(manifest, verdicts, authorized));
    assert(engine.error_count() >= 1U);
    assert(seen_diagnostic(session, DiagId::verify_unauthorized_assumption));
}

}

namespace {

using namespace tether::verify_test;

const tether::test::CheckCase kCheckCases[] = {
    {"requires_payload_not_bool_rejected", check_requires_payload_not_bool_rejected},
    {"ensures_result_binding_typechecks", check_ensures_result_binding_typechecks},
    {"ensures_obligation_and_requires_assumption", check_ensures_obligation_and_requires_assumption},
    {"query_encoding_shape", check_query_encoding_shape},
    {"while_loop_bounded_out", check_while_loop_bounded_out},
    {"call_payload_translation_failure", check_call_payload_translation_failure},
    {"decreases_obligation_not_required", check_decreases_obligation_not_required},
    {"write_manifest_and_load_verdicts", check_write_manifest_and_load_verdicts},
    {"gate_missing_verdicts_rejected", check_gate_missing_verdicts_rejected},
    {"gate_unproven_obligation_rejected", check_gate_unproven_obligation_rejected},
    {"gate_unauthorized_assumption_rejected", check_gate_unauthorized_assumption_rejected},
};

}

// CEP:WHAT: Runs every registered case in table order and prints one pass line plus the total.
// CEP:WHY: The evidence contract is the printed pass count in deterministic table order.
// CEP:STATUS: complete
// CEP:FAILURE: a failed assertion inside a case aborts the program before the summary line prints.
// CEP:ASSUMES: kCheckCases lists every case function of this program exactly once.
// CEP:COST: one printf per case.
// CEP:EVIDENCE: the "passed 11 verify cases" summary line of this binary.
// CEP:ID: TEST-131
auto main() -> int {
    for (const tether::test::CheckCase& entry : kCheckCases) {
        entry.run();
        std::printf("pass %s\n", entry.name);
    }
    std::printf("passed %zu verify cases\n", sizeof(kCheckCases) / sizeof(kCheckCases[0]));
    return 0;
}

// CEP:ID: TEST-140
