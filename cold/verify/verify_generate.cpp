// CEP:FILE: cold/verify/verify_generate.cpp
// CEP:WHAT: Obligation generation of the verification engine: the
// requires-assumption walk and Engine::generate, which turns every contracted
// function of a checked program into deterministic SMT-LIB2 violation queries
// (TTH-006, CEP-SMT-01).
// CEP:WHY: Profile B and C obligations must come from the same payload trees
// the type checker accepted; the generator turns each return path into a
// violation query whose UNSAT within bounds is the only sanctioned evidence
// this engine reports.
// CEP:CLASS: CEP-1
// CEP:STATUS: complete
// CEP:FAILURE: unencodable constructs and bound overruns are recorded on the
// obligation (translation_failure or a limitation note) and never silently
// dropped; a contract payload that cannot be encoded blocks Profile C
// discharge.
// CEP:ASSUMES: the checker accepted the program; contract payloads are
// bool-typed (SEMA-114); match lowering is outside the 0.1 encoding subset.
// CEP:COST: one bounded walk per contracted function: at most 50 steps and 50
// path conditions per path (CEP-SMT-01 section 2.2 budgets).
// CEP:EVIDENCE: tests/unit/verify/verify_test.cpp; the conformance profile
// cases; verification/ harness reports P1 through P4.

#include <utility>

#include "tether/sema/names.hpp"
#include "tether/verify/verify_internal.hpp"

namespace tether::verify {

// CEP:WHAT: Encodes the requires conjunction of one function into the walk
// path and the assumption records.
// CEP:WHY: CEP-SMT-01 step 3 demands explicit, justified input-domain
// assumptions; requires clauses are exactly those assumptions of the analyzed
// function.
// CEP:STATUS: complete
// CEP:FAILURE: a requires payload outside the supported subset marks the walk
// unsupported so no obligation of the function claims evidence.
// CEP:ASSUMES: payloads are bool-typed per the shared checker (SEMA-114).
// CEP:COST: O(payload expressions).
// CEP:EVIDENCE: verify unit tests requires cases.
// CEP:ID: VERIFY-115
void encode_requires(FunctionEncoder& encoder, Walk& walk, const ast::FnDecl& decl,
                     VerificationManifest& manifest) {
    for (std::uint32_t index = 0U; index < decl.contract_count; index += 1U) {
        const ast::ContractClause* clause = decl.contracts[index];
        if (clause == nullptr || clause->payload == nullptr) {
            continue;
        }
        if (clause->kind_id != sema::builtin::kContractRequires) {
            continue;
        }
        const std::string payload_text =
            display_name(encoder.resolver_context, encoder.resolver, clause->text_id);
        TrustedAssumption assumption;
        assumption.function = encoder.function;
        assumption.kind = "requires";
        assumption.payload = payload_text;
        manifest.assumptions.push_back(std::move(assumption));
        const SymValue term = encoder.encode(walk, *clause->payload);
        if (!term.ok || !term.sort.is_bool) {
            if (!walk.unsupported && !walk.bounded) {
                walk.unsupported = true;
                walk.why = "requires payload outside the supported subset";
            }
            return;
        }
        walk.path.insert(walk.path.begin(), term.text);
    }
}

// ---------------------------------------------------------------------------
// Engine entry points: obligation generation.
// ---------------------------------------------------------------------------

// CEP:WHAT: Walks every contracted function of the checked program and
// assembles one bounded violation query per ensures clause and return path,
// plus the decreases rows of TTH-006.
// CEP:WHY: Profile B and C obligations must come from the same payload trees
// the type checker accepted; each return path becomes one violation query
// whose UNSAT within bounds is the only sanctioned evidence this engine
// reports.
// CEP:STATUS: complete
// CEP:FAILURE: unencodable constructs, bound overruns, and functions without a
// normal return path are recorded on the obligation (translation_failure or a
// limitation note) and never silently dropped; a contract payload that cannot
// be encoded blocks Profile C discharge.
// CEP:ASSUMES: the checker accepted the program; every binding is explicitly
// typed (TTH-003); contract payloads are bool-typed (SEMA-114); checked-
// arithmetic panic paths diverge and never produce normal returns.
// CEP:COST: one bounded walk per contracted function: at most 50 steps and 50
// path conditions per path (CEP-SMT-01 section 2.2 budgets).
// CEP:EVIDENCE: tests/unit/verify/verify_test.cpp; the conformance profile
// cases; verification/ harness reports P1 through P4.
// CEP:ID: VERIFY-100
auto Engine::generate(const sema::CheckedProgram& program) noexcept -> VerificationManifest {
    VerificationManifest manifest;
    if (program.functions == nullptr) {
        return manifest;
    }
    for (std::uint32_t index = 0U; index < program.function_count; index += 1U) {
        const sema::FunctionModel& model = program.functions[index];
        const ast::FnDecl* decl = model.decl;
        if (decl == nullptr || decl->body == nullptr || decl->contract_count == 0U
            || decl->contracts == nullptr) {
            continue;
        }
        FunctionEncoder encoder;
        encoder.resolver_context = resolver_context_;
        encoder.resolver = resolver_;
        encoder.function = smt_symbol(display_name(resolver_context_, resolver_, model.name_id));

        // The walk opens with the symbolic parameters and the requires
        // assumptions; every obligation of this function reuses that base.
        Walk base;
        bool params_ok = true;
        for (std::uint32_t p = 0U; p < decl->param_count; p += 1U) {
            const ast::Param* param = decl->params[p];
            if (param == nullptr || param->is_self || param->type == nullptr) {
                continue;
            }
            const SortInfo sort = encoder.sort_of_type(*param->type);
            if (!sort.ok) {
                params_ok = false;
                break;
            }
            const std::string symbol = "p_" + encoder.name_of(param->name_id);
            base.env[encoder.name_of(param->name_id)] = SymValue{symbol, sort, true};
        }

        Walk walk = base;
        encode_requires(encoder, walk, *decl, manifest);

        // The body walk starts from the requires-assuming base path.
        Walk body = base;
        body.path = walk.path;
        encoder.interpret_block(body, *decl->body);

        const bool unsupported = body.unsupported || !params_ok || walk.unsupported;
        const bool limited = body.bounded || body.has_loop;

        // Assemble one violation query per ensures clause and return path.
        std::uint32_t ensures_seen = 0U;
        for (std::uint32_t c = 0U; c < decl->contract_count; c += 1U) {
            const ast::ContractClause* clause = decl->contracts[c];
            if (clause == nullptr || clause->payload == nullptr) {
                continue;
            }
            if (clause->kind_id == sema::builtin::kContractDecreases) {
                ProofObligation obligation;
                obligation.id = "tether.obl." + encoder.function + ".decreases."
                    + std::to_string(1U);
                obligation.function = encoder.function;
                obligation.kind = "decreases";
                obligation.encoding = Encoding::encoded;
                obligation.limitation = "termination obligations are HOL targets, not SMT queries";
                obligation.required = false;
                obligation.query_file.clear();
                manifest.obligations.push_back(std::move(obligation));
                continue;
            }
            if (clause->kind_id != sema::builtin::kContractEnsures) {
                continue;
            }
            ensures_seen += 1U;
            ProofObligation obligation;
            obligation.id = "tether.obl." + encoder.function + ".ensures."
                + std::to_string(static_cast<unsigned long long>(ensures_seen));
            obligation.function = encoder.function;
            obligation.kind = "ensures";
            obligation.payload =
                display_name(encoder.resolver_context, encoder.resolver, clause->text_id);
            obligation.required = true;
            obligation.limitation = limited
                ? "bounded walk: 50 steps, 50 path conditions, loops bounded out"
                : std::string();
            if (unsupported) {
                obligation.encoding = Encoding::translation_failure;
                obligation.limitation = body.why.empty() ? walk.why : body.why;
                manifest.obligations.push_back(std::move(obligation));
                continue;
            }
            if (body.returns.empty()) {
                obligation.encoding = Encoding::translation_failure;
                obligation.limitation =
                    "no normal return path within the generation bounds";
                manifest.obligations.push_back(std::move(obligation));
                continue;
            }
            std::string query;
            std::uint32_t path_ordinal = 0U;
            for (const ReturnPath& closed : body.returns) {
                if (!closed.value.ok && clause->payload != nullptr) {
                    // A unit-return path binds no result; an ensures payload
                    // referencing result is unencodable on this path.
                    continue;
                }
                path_ordinal += 1U;
                FunctionEncoder path_encoder = encoder;
                path_encoder.result_text = closed.value.text;
                Walk check = base;
                check.path = closed.path;
                check.env["result"] = SymValue{closed.value.text, closed.value.sort, true};
                const SymValue ensures_term = path_encoder.encode(check, *clause->payload);
                if (!ensures_term.ok || !ensures_term.sort.is_bool) {
                    obligation.encoding = Encoding::translation_failure;
                    obligation.limitation = check.unsupported ? check.why
                        : "ensures payload outside the supported subset";
                    break;
                }
                std::string text = "; tether obligation " + obligation.id + " path "
                    + std::to_string(static_cast<unsigned long long>(path_ordinal)) + "\n"
                    + "; property: " + obligation.kind + " holds on this return path\n"
                    + "; profile: B/C bounded generation (CEP-SMT-01)\n"
                    + "; bounds: 50 steps, 50 path conditions, loops bounded out\n"
                    + "(set-logic ALL)\n";
                for (const PredicateUse& use : encoder.predicates) {
                    text += overflow_definition(use) + "\n";
                }
                for (const auto& entry : base.env) {
                    const SortInfo& sort = entry.second.sort;
                    const std::string sort_text = sort.is_bool
                        ? "Bool" : "(_ BitVec " + std::to_string(sort.width) + ")";
                    text += "(declare-fun " + entry.second.text + " () " + sort_text + ")\n";
                }
                for (const std::string& term : closed.path) {
                    text += "(assert " + term + ")\n";
                }
                text += "(assert (not " + ensures_term.text + "))\n(check-sat)\n";
                if (!query.empty()) {
                    query += "\n";
                }
                query += text;
            }
            if (obligation.encoding == Encoding::encoded) {
                if (query.empty()) {
                    obligation.encoding = Encoding::translation_failure;
                    obligation.limitation =
                        "no encodable return path binds a result value";
                } else {
                    obligation.query_file = encoder.function + ".ensures."
                        + std::to_string(static_cast<unsigned long long>(ensures_seen)) + ".smt2";
                    obligation.query_text = query;
                }
            }
            manifest.obligations.push_back(std::move(obligation));
        }
        if (limited && !unsupported) {
            manifest.bound_limited += 1U;
        }
    }
    for (const ProofObligation& obligation : manifest.obligations) {
        if (obligation.encoding == Encoding::translation_failure) {
            manifest.translation_failures += 1U;
        }
    }
    return manifest;
}

}  // namespace tether::verify
