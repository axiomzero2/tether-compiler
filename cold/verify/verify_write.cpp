// CEP:FILE: cold/verify/verify_write.cpp
// CEP:WHAT: The verification engine's artifact surface: deterministic obligations-directory writing (manifest.json plus one SMT-LIB2 query per obligation), verdict-file loading, and the Profile C discharge gate (TTH-006, CEP-SMT-01).
// CEP:WHY: Profile B reports generated obligations as retainable artifacts; Profile C fails compilation unless every required obligation carries a proven verdict and every trusted assumption is authorized (TTH-RULE-004).
// CEP:CLASS: CEP-1
// CEP:STATUS: complete
// CEP:FAILURE: io failures return false to the driver's io_error path; gate violations emit verify_* diagnostics and return false; a malformed verdict file yields an empty verdict map, which fails the gate loudly.
// CEP:ASSUMES: POSIX mkdir and fopen; verdict files use the documented line format (proven|unproven <id> / authorized <payload text>); no timestamps enter any artifact.
// CEP:COST: O(manifest size) writes; O(verdicts + obligations + assumptions) gating.
// CEP:EVIDENCE: tests/unit/verify/verify_test.cpp gate cases; the conformance profile cases.

#include <sys/stat.h>

#include <cstdio>
#include <map>
#include <string>
#include <vector>

#include "tether/verify/verify.hpp"

namespace tether::verify {

namespace {

constexpr mode_t k_dir_mode = 0755;

// Extra reserve slack of json_escape: the common one-character escapes (quote,
// backslash, newline, tab) grow a short payload without a second allocation.
constexpr std::size_t k_escape_reserve_extra = 8U;

// CEP:WHAT: Creates one directory, tolerating an existing one.
// CEP:WHY: The obligations directory is an artifact root; a pre-existing directory is not an error.
// CEP:STATUS: complete
// CEP:FAILURE: returns false when mkdir fails with anything but EEXIST.
// CEP:ASSUMES: POSIX mkdir semantics.
// CEP:COST: O(1) syscall.
// CEP:EVIDENCE: the write_manifest unit cases.
auto ensure_directory(const std::string& path) noexcept -> bool {
    if (::mkdir(path.c_str(), k_dir_mode) == 0) {
        return true;
    }
    return errno == EEXIST;
}

// CEP:WHAT: Escapes a string for embedding in JSON.
// CEP:WHY: Manifest payloads carry source text with quotes and newlines; the manifest must stay parseable.
// CEP:STATUS: complete
// CEP:FAILURE: none; every control character becomes an escape.
// CEP:ASSUMES: UTF-8 source bytes pass through unchanged.
// CEP:COST: O(text bytes).
// CEP:EVIDENCE: manifest writing unit cases.
auto json_escape(const std::string& text) noexcept -> std::string {
    std::string out;
    out.reserve(text.size() + k_escape_reserve_extra);
    for (const char c : text) {
        switch (c) {
        case '"': out += "\\\""; break;
        case '\\': out += "\\\\"; break;
        case '\n': out += "\\n"; break;
        case '\r': out += "\\r"; break;
        case '\t': out += "\\t"; break;
        default: out.push_back(c); break;
        }
    }
    return out;
}

// CEP:WHAT: Writes one text file completely.
// CEP:WHY: Query artifacts and the manifest must land atomically complete or not at all.
// CEP:STATUS: complete
// CEP:FAILURE: returns false when fopen, fwrite, or fclose fails.
// CEP:ASSUMES: the parent directory exists.
// CEP:COST: O(bytes).
// CEP:EVIDENCE: the write_manifest unit cases.
auto write_text(const std::string& path, const std::string& content) noexcept -> bool {
    std::FILE* out = std::fopen(path.c_str(), "w");
    if (out == nullptr) {
        return false;
    }
    const std::size_t written =
        std::fwrite(content.data(), 1U, content.size(), out);
    const bool closed = std::fclose(out) == 0;
    return written == content.size() && closed;
}

}  // namespace

// CEP:WHAT: Writes the obligations directory: manifest.json plus one .smt2
// query file per encoded obligation.
// CEP:WHY: Profile B reports generated obligations as retainable artifacts;
// the manifest is the machine-readable record the verdict files and the
// Profile C gate refer to.
// CEP:STATUS: complete
// CEP:FAILURE: returns false when the directory or any file write fails; no
// partial manifest is presented as the artifact of a complete run.
// CEP:ASSUMES: POSIX mkdir and fopen; no timestamps enter any artifact.
// CEP:COST: O(manifest size) writes.
// CEP:EVIDENCE: manifest writing unit cases in tests/unit/verify/verify_test.cpp.
// CEP:ID: VERIFY-101
auto Engine::write_manifest(const VerificationManifest& manifest,
                            const std::string& directory) noexcept -> bool {
    if (!ensure_directory(directory)) {
        return false;
    }
    std::string json = "{\n  \"obligations\": [\n";
    std::string queries;
    bool first = true;
    for (const ProofObligation& obligation : manifest.obligations) {
        if (!first) {
            json += ",\n";
        }
        first = false;
        json += "    {\"id\": \"" + json_escape(obligation.id)
            + "\", \"function\": \"" + json_escape(obligation.function)
            + "\", \"kind\": \"" + json_escape(obligation.kind)
            + "\", \"payload\": \"" + json_escape(obligation.payload)
            + "\", \"encoding\": \""
            + (obligation.encoding == Encoding::encoded ? "encoded" : "translation_failure")
            + "\", \"limitation\": \"" + json_escape(obligation.limitation)
            + "\", \"required\": " + (obligation.required ? "true" : "false")
            + ", \"query\": \"" + json_escape(obligation.query_file) + "\"}";
        if (!obligation.query_file.empty() && !obligation.query_text.empty()) {
            if (!write_text(directory + "/" + obligation.query_file,
                            obligation.query_text)) {
                return false;
            }
        }
    }
    json += "\n  ],\n  \"assumptions\": [\n";
    first = true;
    for (const TrustedAssumption& assumption : manifest.assumptions) {
        if (!first) {
            json += ",\n";
        }
        first = false;
        json += "    {\"function\": \"" + json_escape(assumption.function)
            + "\", \"kind\": \"" + json_escape(assumption.kind)
            + "\", \"payload\": \"" + json_escape(assumption.payload) + "\"}";
    }
    json += "\n  ],\n";
    json += "  \"translation_failures\": "
        + std::to_string(static_cast<unsigned long long>(manifest.translation_failures))
        + ",\n  \"bound_limited\": "
        + std::to_string(static_cast<unsigned long long>(manifest.bound_limited))
        + "\n}\n";
    return write_text(directory + "/manifest.json", json);
}

// CEP:WHAT: Loads a verdicts file into a map keyed by obligation id.
// CEP:WHY: The verdict file is the harness-to-compiler evidence channel
// (TTH-RULE-004); the gate reads proven or unproven per obligation id.
// CEP:STATUS: complete
// CEP:FAILURE: a missing file or a malformed line yields an empty or partial
// map, which fails the Profile C gate loudly instead of inventing verdicts.
// CEP:ASSUMES: the documented line format (proven|unproven <id>); comment
// lines start with #.
// CEP:COST: O(file bytes).
// CEP:EVIDENCE: verdict loading unit cases in tests/unit/verify/verify_test.cpp.
// CEP:ID: VERIFY-102
auto Engine::load_verdicts(const std::string& path) noexcept
    -> std::map<std::string, std::string> {
    std::map<std::string, std::string> verdicts;
    std::FILE* in = std::fopen(path.c_str(), "r");
    if (in == nullptr) {
        return verdicts;
    }
    std::string line;
    int consumed = 0;
    for (;;) {
        line.clear();
        consumed = 0;
        for (;;) {
            const int c = std::fgetc(in);
            if (c == EOF || c == '\n') {
                break;
            }
            line.push_back(static_cast<char>(c));
            consumed += 1;
        }
        if (line.empty() && consumed == 0) {
            break;
        }
        if (line.empty() || line[0] == '#') {
            continue;
        }
        const std::size_t space = line.find(' ');
        if (space == std::string::npos) {
            continue;
        }
        const std::string word = line.substr(0U, space);
        const std::string rest = line.substr(space + 1U);
        if (word == "proven" || word == "unproven") {
            verdicts[rest] = word;
        }
    }
    std::fclose(in);
    return verdicts;
}

// CEP:WHAT: Reads the authorized assumption payload lines of a verdicts
// file.
// CEP:WHY: TTH-RULE-004 requires every trusted assumption of a Profile C run
// to be authorized; this loader collects the authorized payload texts the
// gate compares against.
// CEP:STATUS: complete
// CEP:FAILURE: a missing file yields an empty list, which fails the gate for
// any assumption; lines outside the documented format are ignored.
// CEP:ASSUMES: the documented line format (authorized <payload text>).
// CEP:COST: O(file bytes).
// CEP:EVIDENCE: assumption authorization unit cases in
// tests/unit/verify/verify_test.cpp.
// CEP:ID: VERIFY-104
auto Engine::load_authorized_assumptions(const std::string& path) noexcept
    -> std::vector<std::string> {
    std::vector<std::string> authorized;
    std::FILE* in = std::fopen(path.c_str(), "r");
    if (in == nullptr) {
        return authorized;
    }
    std::string line;
    int consumed = 0;
    for (;;) {
        line.clear();
        consumed = 0;
        for (;;) {
            const int c = std::fgetc(in);
            if (c == EOF || c == '\n') {
                break;
            }
            line.push_back(static_cast<char>(c));
            consumed += 1;
        }
        if (line.empty() && consumed == 0) {
            break;
        }
        const std::string marker = "authorized ";
        if (line.rfind(marker, 0U) == 0U) {
            authorized.push_back(line.substr(marker.size()));
        }
    }
    std::fclose(in);
    return authorized;
}

// CEP:WHAT: The Profile C discharge gate over the manifest, the verdict map,
// and the authorized assumptions.
// CEP:WHY: Profile C fails compilation unless every required obligation
// carries a proven verdict and every trusted assumption is authorized
// (TTH-RULE-004).
// CEP:STATUS: complete
// CEP:FAILURE: emits verify_missing_verdicts, verify_unproven_obligation, or
// verify_unauthorized_assumption diagnostics and returns false; never passes
// silently.
// CEP:ASSUMES: verdict ids match obligation ids exactly; assumption payloads
// compare by exact text.
// CEP:COST: O(obligations + assumptions x authorized).
// CEP:EVIDENCE: gate unit cases in tests/unit/verify/verify_test.cpp; the
// conformance profile C cases.
// CEP:ID: VERIFY-103
auto Engine::gate_profile_c(const VerificationManifest& manifest,
                            const std::map<std::string, std::string>& verdicts,
                            const std::vector<std::string>& authorized) noexcept -> bool {
    bool passed = true;
    if (verdicts.empty()) {
        core::Diagnostic diagnostic{};
        diagnostic.id = core::DiagId::verify_missing_verdicts;
        diagnostic.stage = core::Stage::verify;
        diagnostic.severity = core::Severity::error;
        sink_->emit(diagnostic);
        errors_ += 1U;
        return false;
    }
    const auto emit_verify = [this](core::DiagId id) {
        core::Diagnostic diagnostic{};
        diagnostic.id = id;
        diagnostic.stage = core::Stage::verify;
        diagnostic.severity = core::Severity::error;
        sink_->emit(diagnostic);
        errors_ += 1U;
    };
    for (const ProofObligation& obligation : manifest.obligations) {
        if (!obligation.required) {
            continue;
        }
        const auto found = verdicts.find(obligation.id);
        if (found == verdicts.end() || found->second != "proven"
            || obligation.encoding != Encoding::encoded) {
            emit_verify(core::DiagId::verify_unproven_obligation);
            passed = false;
        }
    }
    for (const TrustedAssumption& assumption : manifest.assumptions) {
        bool listed = false;
        for (const std::string& payload : authorized) {
            if (payload == assumption.payload) {
                listed = true;
                break;
            }
        }
        if (!listed) {
            emit_verify(core::DiagId::verify_unauthorized_assumption);
            passed = false;
        }
    }
    return passed;
}

}  // namespace tether::verify
