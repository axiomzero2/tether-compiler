// CEP:FILE: tools/cep_lint/src/waivers.cpp
// CEP:WHAT: Waiver loading and matching for cep_lint: the .cep/waivers/ directory, the mandatory-field and expiration validation of chapter 34.7, and the finding match predicate.
// CEP:WHY: Emergency waivers are the only sanctioned suppression channel; the tool must load them, validate every mandatory field, refuse expired waivers loudly, and let the caller print every suppression.
// CEP:CLASS: CEP-2
// CEP:STATUS: complete
// CEP:FAILURE: a malformed waiver file, a missing mandatory field, or an expiration date before today is a kBootWaiver bootstrap failure; a missing waiver directory is not an error.
// CEP:ASSUMES: POSIX filesystem; expiration dates are YYYY-MM-DD strings compared lexicographically; the caller supplies the today stamp.
// CEP:COST: O(waiver files x waivers) at load; O(waivers) per finding match.
// CEP:EVIDENCE: the waiver scenarios of tools/cep_lint/tests/manifest.json.

#include <algorithm>

#include "lint.hpp"

namespace cep_lint {

namespace {

// CEP:WHAT: Copies a mandatory string field out of a waiver JSON object.
// CEP:WHY: Chapter 34.7 fixes the mandatory fields; a missing or non-string field must fail validation rather than suppress silently.
// CEP:STATUS: complete
// CEP:FAILURE: returns false and names the field when the member is absent or not a string.
// CEP:ASSUMES: object is a JSON object node.
// CEP:COST: O(field bytes).
// CEP:EVIDENCE: waiver self-test scenarios.
bool waiver_field(const JsonValue& object, const std::string& name,
                  std::string& out_text, std::string& out_missing) {
    const JsonValue* found = json_find(object, name);
    if (found == nullptr || found->type != JsonValue::Type::String) {
        out_missing = name;
        return false;
    }
    out_text = found->text;
    return true;
}

// CEP:WHAT: Loads one waiver array file into the waiver list.
// CEP:WHY: Waivers live as JSON arrays so one file can carry the waivers of one review decision.
// CEP:STATUS: complete
// CEP:FAILURE: malformed JSON, a non-array root, a non-object entry, a missing mandatory field, or an expired date fails with kBootWaiver.
// CEP:ASSUMES: path names a readable UTF-8 JSON file; today is a YYYY-MM-DD stamp.
// CEP:COST: O(waivers).
// CEP:EVIDENCE: waiver self-test scenarios.
bool load_waiver_file(const std::string& path, const std::string& today,
                      std::vector<Waiver>& out_waivers, BootError& out_boot) {
    std::string content;
    if (!read_file(path, content, out_boot)) {
        out_boot.code = kBootIo;
        out_boot.detail = path;
        return false;
    }
    JsonValue root;
    JsonError error;
    if (!parse_json(content, path, root, error)) {
        out_boot.code = kBootJson;
        out_boot.detail = path;
        return false;
    }
    if (root.type != JsonValue::Type::Array) {
        out_boot.code = kBootWaiver;
        out_boot.detail = path + ": root must be an array";
        return false;
    }
    for (const JsonValue& entry : root.array) {
        if (entry.type != JsonValue::Type::Object) {
            out_boot.code = kBootWaiver;
            out_boot.detail = path + ": entry must be an object";
            return false;
        }
        Waiver waiver;
        std::string missing;
        if (!waiver_field(entry, "rule", waiver.rule, missing)
            || !waiver_field(entry, "path", waiver.path, missing)
            || !waiver_field(entry, "reason", waiver.reason, missing)
            || !waiver_field(entry, "owner", waiver.owner, missing)
            || !waiver_field(entry, "ticket", waiver.ticket, missing)
            || !waiver_field(entry, "security_review", waiver.security_review, missing)
            || !waiver_field(entry, "performance_review", waiver.performance_review, missing)
            || !waiver_field(entry, "expiration", waiver.expiration, missing)) {
            out_boot.code = kBootWaiver;
            out_boot.detail = path + ": missing mandatory field " + missing;
            return false;
        }
        if (waiver.expiration < today) {
            out_boot.code = kBootWaiver;
            out_boot.detail = path + ": waiver expired " + waiver.expiration
                + " (" + waiver.ticket + ")";
            return false;
        }
        out_waivers.push_back(waiver);
    }
    return true;
}

} // namespace

// CEP:WHAT: Loads every JSON waiver file of one directory in sorted order.
// CEP:WHY: Chapter 34.7 records emergency waivers in .cep/waivers/; the tool must refuse expired or incomplete waivers so suppression is never silent.
// CEP:STATUS: complete
// CEP:FAILURE: returns false with kBootIo, kBootJson, or kBootWaiver; an absent directory yields an empty list and success.
// CEP:ASSUMES: directory is a POSIX path relative to the scan root; today is a YYYY-MM-DD stamp.
// CEP:COST: O(files x waivers).
// CEP:EVIDENCE: waiver self-test scenarios.
bool load_waivers(const std::string& directory, const std::string& today,
                  std::vector<Waiver>& out_waivers, BootError& out_boot) {
    BootError probe;
    std::vector<std::string> entries;
    if (!collect_files({directory}, {"*.json"}, true, entries, probe)) {
        return true;  // An absent waiver directory waives nothing.
    }
    std::sort(entries.begin(), entries.end());
    for (const std::string& entry : entries) {
        if (!load_waiver_file(entry, today, out_waivers, out_boot)) {
            return false;
        }
    }
    return true;
}

// CEP:WHAT: Reports whether one finding is suppressed by a validated waiver.
// CEP:WHY: A waiver matches on the rule key and a path glob; both must agree so a waiver cannot leak across rules or files.
// CEP:STATUS: complete
// CEP:FAILURE: none; a non-matching waiver never suppresses.
// CEP:ASSUMES: waivers passed validation; path patterns are shell-style globs.
// CEP:COST: O(waivers) per finding.
// CEP:EVIDENCE: waiver self-test scenarios.
bool finding_waived(const std::vector<Waiver>& waivers, const Finding& finding) {
    for (const Waiver& waiver : waivers) {
        if (waiver.rule != finding.rule) {
            continue;
        }
        if (glob_match(waiver.path, finding.file)) {
            return true;
        }
    }
    return false;
}

} // namespace cep_lint
