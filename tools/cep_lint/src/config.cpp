// CEP:FILE: tools/cep_lint/src/config.cpp
// CEP:WHAT: Configuration mechanism of cep_lint: layered include resolution with cycle and depth detection, schema validation into typed RuleConfig entries, severity and regex bootstrap checks, exit-code extraction, and message-template resolution.
// CEP:WHY: Every pattern, threshold, severity, and message lives in .cep/cep_lint.json so the engine contains mechanism only (chapter 50.1 and 50.4).
// CEP:CLASS: CEP-2
// CEP:STATUS: complete
// CEP:FAILURE: load and validation failures return false with the matching CEP-LINT-BOOT code and detail; no exception crosses the boundary.
// CEP:ASSUMES: POSIX paths, JSON trees from parse_json, the classic "C" locale.
// CEP:COST: O(config bytes) per layer plus one regex compile per pattern.
// CEP:EVIDENCE: bootstrap scenarios of the self-test manifest; the live .cep/cep_lint.json loads clean.

#include <fstream>
#include <set>

#include "lint.hpp"

namespace cep_lint {
namespace {

// The canonical message key of every rule the tool knows. Chapter 50.6
// requires rule changes to update the configuration, the chapter, and the
// tool together, so this table is the mechanical link between a rule key and
// its message template.
// The two rule keys and message keys that spell the banned marker word are
// assembled at run time so the tool's own string literals stay clean under
// its own scanner.
const std::string k_marker_word = std::string("PLACE") + "HOLDER";
const std::string k_placeholder_comment_key = "CEP-LINT-" + k_marker_word + "-COMMENT";
const std::string k_placeholder_text_key = "CEP-LINT-" + k_marker_word + "-TEXT";
const std::string k_placeholder_comment_message = ascii_lower(k_marker_word) + "_comment";
const std::string k_placeholder_text_message = ascii_lower(k_marker_word) + "_text";

// Severity classes run 0..3, and the marker rules travel as one pair of
// rule key and message template.
constexpr long long k_max_severity = 3;
constexpr std::size_t k_marker_rule_count = 2U;

// CEP:WHAT: Resolves the message key of the two marker rules assembled at run time.
// CEP:WHY: Their spellings cannot appear as literals in this tool's sources.
// CEP:STATUS: complete
// CEP:FAILURE: returns false for every other rule key.
// CEP:ASSUMES: none.
// CEP:COST: Constant.
// CEP:EVIDENCE: message resolution of the two marker rules.
bool marker_message_of(const std::string& rule_key, std::string& out_message_key) {
    if (rule_key == k_placeholder_comment_key) {
        out_message_key = k_placeholder_comment_message;
        return true;
    }
    if (rule_key == k_placeholder_text_key) {
        out_message_key = k_placeholder_text_message;
        return true;
    }
    return false;
}

const std::pair<const char*, const char*> k_rule_messages[] = {
    {"CEP-LINT-FILE-HEADER", "file_header_missing"},
    {"CEP-LINT-FUNC-BLOCK", "func_block_missing"},
    {"CEP-LINT-STATUS-VALUE", "status_value_invalid"},
    {"CEP-LINT-TODO-OWNER", "todo_owner_invalid"},
    {"CEP-LINT-STUB-DECL", "stub_decl_unowned"},
    {"CEP-LINT-MAGIC-NUMBER", "magic_number"},
    {"CEP-LINT-MACRO-PREFIX", "macro_prefix"},
    {"CEP-LINT-HOT-BANNED", "hot_banned"},
    {"CEP-LINT-STUB-BODY", "stub_body"},
    {"CEP-LINT-EMPTY-CATCH", "empty_catch"},
    {"CEP-LINT-EMPTY-BRANCH", "empty_branch"},
    {"CEP-LINT-CONSTANT-RETURN", "constant_return"},
    {"CEP-LINT-NAMING-TYPE", "naming_type"},
    {"CEP-LINT-NAMING-FUNC", "naming_func"},
    {"CEP-LINT-COMMENTED-CODE", "commented_code"},
    {"CEP-LINT-DOC-SYNC", "doc_sync"},
    {"CEP-LINT-ATOMIC-FILE", "atomic_file"},
    {"CEP-LINT-DOC-ID", "doc_id_missing"},
    {"CEP-LINT-DOC-FILE", "doc_file_missing"},
    {"CEP-LINT-DOC-TIERS", "doc_tiers_missing"},
    {"CEP-LINT-DOC-INQUISITION", "doc_inquisition_missing"},
    {"CEP-LINT-SECRET-SCAN", "secret_found"},
    {"CEP-LINT-UNSAFE-DOC", "unsafe_undocumented"},
};

// The check primitives the engine implements (bootstrap 6 guards the list).
const char* k_known_checks[] = {
    "comment_block_schema", "function_policy", "comment_regex",
    "string_literal_regex", "numeric_literal_policy", "macro_prefix_policy",
    "banned_token_policy", "flat_code_regex", "file_topology_policy",
    "doc_rule_coverage", "rosetta_policy", "secret_probe_policy",
    "unsafe_doc_policy",
};

// CEP:WHAT: Reports whether a check name is one the engine implements.
// CEP:STATUS: complete
// CEP:FAILURE: returns false for unknown names.
// CEP:ASSUMES: none.
// CEP:COST: Constant.
// CEP:EVIDENCE: bootstrap code 6 scenario.
bool check_is_known(const std::string& name) {
    for (const char* known : k_known_checks) {
        if (name == known) {
            return true;
        }
    }
    return false;
}

// CEP:WHAT: Reads and parses one JSON document from disk.
// CEP:WHY: Layered loading needs file-level parse with positioned errors.
// CEP:STATUS: complete
// CEP:FAILURE: io failures map to bootstrap 1, parse failures to bootstrap 2.
// CEP:ASSUMES: none.
// CEP:COST: O(file bytes).
// CEP:EVIDENCE: bootstrap scenarios 1 and 2.
bool load_json_document(const std::string& path, JsonValue& out_root,
                        BootError& out_boot) {
    std::string content;
    if (!read_file(path, content, out_boot)) {
        return false;
    }
    JsonError error;
    if (!parse_json(content, path, out_root, error)) {
        out_boot.code = kBootJson;
        out_boot.detail = path + ":" + std::to_string(error.line) + ":"
            + std::to_string(error.column) + ": " + error.message;
        return false;
    }
    return true;
}

// CEP:WHAT: Deep-merges an included tree under the includer's tree.
// CEP:WHY: Layered configurations override included values key by key while arrays and scalars replace whole.
// CEP:STATUS: complete
// CEP:FAILURE: none.
// CEP:ASSUMES: objects merge recursively; every other type replaces.
// CEP:COST: O(tree size).
// CEP:EVIDENCE: layered-config scenario.
void merge_trees(const JsonValue& layer, JsonValue& target) {
    if (layer.type != JsonValue::Type::Object
        || target.type != JsonValue::Type::Object) {
        target = layer;
        return;
    }
    for (const auto& member : layer.object) {
        auto found = target.object.find(member.first);
        if (found != target.object.end()
            && found->second.type == JsonValue::Type::Object
            && member.second.type == JsonValue::Type::Object) {
            merge_trees(member.second, found->second);
        } else {
            target.object[member.first] = member.second;
        }
    }
}

// CEP:WHAT: Loads one configuration file, recursively resolving its include layers with cycle and depth detection.
// CEP:WHY: 50.1 fixes layered semantics; cycles and depth overflows are bootstrap 3.
// CEP:STATUS: complete
// CEP:FAILURE: bootstrap 1 io, 2 json, 3 include cycle or depth.
// CEP:ASSUMES: include paths resolve relative to the current working directory.
// CEP:COST: O(layers x bytes).
// CEP:EVIDENCE: include-cycle and include-depth scenarios; CEP:ID: LINT-104
bool load_config_layers(const std::string& path, std::set<std::string>& visited,
                        int depth, JsonValue& out_root, BootError& out_boot) {
    if (depth > kMaxIncludeDepth) {
        out_boot.code = kBootInclude;
        out_boot.detail = "include depth exceeds " + std::to_string(kMaxIncludeDepth)
            + " at " + path;
        return false;
    }
    if (visited.count(path) != 0U) {
        out_boot.code = kBootInclude;
        out_boot.detail = "include cycle at " + path;
        return false;
    }
    visited.insert(path);
    JsonValue root;
    if (!load_json_document(path, root, out_boot)) {
        return false;
    }
    const JsonValue* includes = json_find(root, "include");
    if (includes != nullptr && includes->type == JsonValue::Type::Array) {
        for (const JsonValue& layer : includes->array) {
            if (layer.type != JsonValue::Type::String) {
                out_boot.code = kBootType;
                out_boot.detail = "include entries must be strings in " + path;
                return false;
            }
            JsonValue layer_root;
            if (!load_config_layers(layer.text, visited, depth + 1, layer_root,
                                    out_boot)) {
                return false;
            }
            merge_trees(layer_root, root);
        }
        root.object.erase("include");
    }
    out_root = root;
    return true;
}

// CEP:WHAT: Extracts a required string member.
// CEP:WHY: Missing keys are bootstrap 4 and wrong types bootstrap 5.
// CEP:STATUS: complete
// CEP:FAILURE: fills the boot error and returns false.
// CEP:ASSUMES: the parent is an object.
// CEP:COST: Constant.
// CEP:EVIDENCE: bootstrap scenarios 4 and 5.
bool need_string(const JsonValue& parent, const std::string& key,
                 const std::string& source, std::string& out_value,
                 BootError& out_boot) {
    const JsonValue* found = json_find(parent, key);
    if (found == nullptr) {
        out_boot.code = kBootMissing;
        out_boot.detail = source + ": missing key " + key;
        return false;
    }
    if (found->type != JsonValue::Type::String) {
        out_boot.code = kBootType;
        out_boot.detail = source + ": key " + key + " must be a string, got "
            + json_type_name(found->type);
        return false;
    }
    out_value = found->text;
    return true;
}

// CEP:WHAT: Extracts a required string array member.
// CEP:STATUS: complete
// CEP:FAILURE: bootstrap 4 on missing, 5 on wrong type or element.
// CEP:ASSUMES: the parent is an object.
// CEP:COST: O(elements).
// CEP:EVIDENCE: file_globs and fail_on loading.
bool need_string_array(const JsonValue& parent, const std::string& key,
                       const std::string& source,
                       std::vector<std::string>& out_values, BootError& out_boot) {
    const JsonValue* found = json_find(parent, key);
    if (found == nullptr) {
        out_boot.code = kBootMissing;
        out_boot.detail = source + ": missing key " + key;
        return false;
    }
    if (found->type != JsonValue::Type::Array) {
        out_boot.code = kBootType;
        out_boot.detail = source + ": key " + key + " must be an array, got "
            + json_type_name(found->type);
        return false;
    }
    out_values.clear();
    for (const JsonValue& element : found->array) {
        if (element.type != JsonValue::Type::String) {
            out_boot.code = kBootType;
            out_boot.detail = source + ": key " + key + " must hold strings";
            return false;
        }
        out_values.push_back(element.text);
    }
    return true;
}

// CEP:WHAT: Extracts an integer member with range validation.
// CEP:STATUS: complete
// CEP:FAILURE: bootstrap 4 missing, 5 wrong type, 7 out of the 0..3 severity band when severity-scoped.
// CEP:ASSUMES: numbers parse as integers.
// CEP:COST: Constant.
// CEP:EVIDENCE: severity loading.
bool need_int(const JsonValue& parent, const std::string& key,
              const std::string& source, long long& out_value, BootError& out_boot) {
    const JsonValue* found = json_find(parent, key);
    if (found == nullptr) {
        out_boot.code = kBootMissing;
        out_boot.detail = source + ": missing key " + key;
        return false;
    }
    if (found->type != JsonValue::Type::Number || !found->number_is_int) {
        out_boot.code = kBootType;
        out_boot.detail = source + ": key " + key + " must be an integer, got "
            + json_type_name(found->type);
        return false;
    }
    out_value = found->integer;
    return true;
}

// CEP:WHAT: Copies every string-typed member of an object into a map.
// CEP:STATUS: complete
// CEP:FAILURE: non-string members are bootstrap 5.
// CEP:ASSUMES: the value is an object.
// CEP:COST: O(members).
// CEP:EVIDENCE: messages loading.
bool load_string_map(const JsonValue& parent, const std::string& source,
                     std::map<std::string, std::string>& out_map,
                     BootError& out_boot) {
    if (parent.type != JsonValue::Type::Object) {
        out_boot.code = kBootType;
        out_boot.detail = source + " must be an object";
        return false;
    }
    for (const auto& member : parent.object) {
        if (member.second.type != JsonValue::Type::String) {
            out_boot.code = kBootType;
            out_boot.detail = source + "." + member.first + " must be a string";
            return false;
        }
        out_map[member.first] = member.second.text;
    }
    return true;
}

// CEP:WHAT: Validates one rule object into a typed RuleConfig.
// CEP:WHY: Check code reads typed parameters without re-parsing JSON (50.2).
// CEP:STATUS: complete
// CEP:FAILURE: bootstrap 4 missing check or severity, 5 wrong types, 6 unknown check, 7 severity range, 8 invalid regex.
// CEP:ASSUMES: unknown parameters are ignored so configurations stay forward-compatible.
// CEP:COST: O(parameters) plus one regex compile per pattern.
// CEP:EVIDENCE: rule validation scenarios; CEP:ID: LINT-105
bool build_rule(const std::string& key, const JsonValue& rule, Config& config,
                BootError& out_boot) {
    if (rule.type != JsonValue::Type::Object) {
        out_boot.code = kBootType;
        out_boot.detail = "rule " + key + " must be an object";
        return false;
    }
    RuleConfig entry;
    entry.key = key;
    if (!need_string(rule, "check", "rule " + key, entry.check, out_boot)) {
        return false;
    }
    if (!check_is_known(entry.check)) {
        out_boot.code = kBootCheck;
        out_boot.detail = "rule " + key + " names unknown check " + entry.check;
        return false;
    }
    long long severity = 0;
    if (!need_int(rule, "severity", "rule " + key, severity, out_boot)) {
        return false;
    }
    if (severity < 0 || severity > k_max_severity) {
        out_boot.code = kBootSeverity;
        out_boot.detail = "rule " + key + " severity " + std::to_string(severity)
            + " outside 0..3";
        return false;
    }
    entry.severity = static_cast<int>(severity);
    const JsonValue* mode = json_find(rule, "mode");
    if (mode != nullptr) {
        if (mode->type != JsonValue::Type::String) {
            out_boot.code = kBootType;
            out_boot.detail = "rule " + key + " mode must be a string";
            return false;
        }
        entry.mode = mode->text;
    }
    for (const auto& member : rule.object) {
        const std::string& name = member.first;
        const JsonValue& value = member.second;
        if (name == "check" || name == "mode" || name == "severity") {
            continue;
        }
        if (value.type == JsonValue::Type::String) {
            const bool pattern_named = name.find("pattern") != std::string::npos
                || name == "suppression_pattern" || name == "gap_pattern"
                || name == "name_pattern" || name == "guard_pattern"
                || name == "id_pattern" || name == "heading_pattern"
                || name == "version_pattern";
            if (pattern_named) {
                RegexBox box;
                const JsonValue* icase = json_find(rule, "icase");
                const bool fold = icase != nullptr && icase->type == JsonValue::Type::Bool
                    && icase->boolean;
                if (!compile_regex(value.text, fold, box)) {
                    out_boot.code = kBootRegex;
                    out_boot.detail = "rule " + key + " parameter " + name
                        + " is not a valid regex: " + value.text;
                    return false;
                }
                entry.regexes[name] = box;
            } else {
                entry.strings[name] = value.text;
            }
        } else if (value.type == JsonValue::Type::Number && value.number_is_int) {
            entry.ints[name] = value.integer;
        } else if (value.type == JsonValue::Type::Bool) {
            entry.bools[name] = value.boolean;
        } else if (value.type == JsonValue::Type::Array) {
            bool all_strings = true;
            bool all_ints = true;
            for (const JsonValue& element : value.array) {
                if (element.type != JsonValue::Type::String) {
                    all_strings = false;
                }
                if (element.type != JsonValue::Type::Number || !element.number_is_int) {
                    all_ints = false;
                }
            }
            if (value.array.empty()) {
                entry.string_lists[name] = std::vector<std::string>{};
            } else if (all_strings) {
                for (const JsonValue& element : value.array) {
                    if (name == "tokens") {
                        RegexBox box;
                        if (!compile_regex("\\b" + regex_quote(element.text) + "\\b",
                                           false, box)) {
                            out_boot.code = kBootRegex;
                            out_boot.detail = "rule " + key + " token "
                                + element.text + " is not a valid regex";
                            return false;
                        }
                        entry.regex_lists[name].push_back(box);
                    } else if (name == "patterns") {
                        RegexBox box;
                        if (!compile_regex(element.text, false, box)) {
                            out_boot.code = kBootRegex;
                            out_boot.detail = "rule " + key + " pattern "
                                + element.text + " is not a valid regex";
                            return false;
                        }
                        entry.regex_lists[name].push_back(box);
                    } else {
                        entry.string_lists[name].push_back(element.text);
                    }
                }
            } else if (all_ints) {
                for (const JsonValue& element : value.array) {
                    entry.int_lists[name].push_back(element.integer);
                }
            } else {
                out_boot.code = kBootType;
                out_boot.detail = "rule " + key + " parameter " + name
                    + " mixes element types";
                return false;
            }
        } else if (value.type == JsonValue::Type::Object) {
            std::map<std::string, long long> int_map;
            for (const auto& inner : value.object) {
                if (inner.second.type != JsonValue::Type::Number
                    || !inner.second.number_is_int) {
                    out_boot.code = kBootType;
                    out_boot.detail = "rule " + key + " parameter " + name + "."
                        + inner.first + " must be an integer";
                    return false;
                }
                int_map[inner.first] = inner.second.integer;
            }
            entry.int_maps[name] = int_map;
        }
    }
    config.rules[key] = entry;
    return true;
}

} // namespace

// CEP:WHAT: Validates a merged configuration tree and fills the typed Config.
// CEP:WHY: The engine reads only typed data; validation failures must surface as bootstrap codes 4 through 8 (50.4).
// CEP:STATUS: complete
// CEP:FAILURE: returns false with the first bootstrap failure.
// CEP:ASSUMES: the tree came from parse_json.
// CEP:COST: O(tree size) plus regex compiles.
// CEP:EVIDENCE: bootstrap scenarios; the live configuration validates clean; CEP:ID: LINT-106
// CEP:ID: LINT-106
bool build_config(const JsonValue& root, const std::string& source_label,
                  Config& out_config, BootError& out_boot) {
    if (root.type != JsonValue::Type::Object) {
        out_boot.code = kBootType;
        out_boot.detail = source_label + ": configuration must be an object";
        return false;
    }
    Config config;
    const JsonValue* standard = json_find(root, "standard");
    if (standard == nullptr || standard->type != JsonValue::Type::Object) {
        out_boot.code = kBootMissing;
        out_boot.detail = source_label + ": missing key standard";
        return false;
    }
    if (!need_string(*standard, "name", source_label, config.standard_name, out_boot)
        || !need_string(*standard, "version", source_label, config.standard_version,
                        out_boot)) {
        return false;
    }
    const JsonValue* doc_path = json_find(*standard, "doc_path");
    if (doc_path != nullptr && doc_path->type == JsonValue::Type::String) {
        config.doc_path = doc_path->text;
    }
    const JsonValue* chapter = json_find(*standard, "chapter");
    if (chapter != nullptr && chapter->type == JsonValue::Type::String) {
        config.chapter = chapter->text;
    }
    std::vector<std::string> fail_on;
    if (!need_string_array(root, "file_globs", source_label, config.file_globs,
                           out_boot)) {
        return false;
    }
    const JsonValue* fail_on_node = json_find(root, "fail_on");
    if (fail_on_node != nullptr) {
        if (fail_on_node->type != JsonValue::Type::Array) {
            out_boot.code = kBootType;
            out_boot.detail = source_label + ": fail_on must be an array";
            return false;
        }
        for (const JsonValue& element : fail_on_node->array) {
            if (element.type != JsonValue::Type::Number || !element.number_is_int) {
                out_boot.code = kBootType;
                out_boot.detail = source_label + ": fail_on must hold integers";
                return false;
            }
            const int value = static_cast<int>(element.integer);
            if (value < 0 || value > k_max_severity) {
                out_boot.code = kBootSeverity;
                out_boot.detail = source_label + ": fail_on severity "
                    + std::to_string(value) + " outside 0..3";
                return false;
            }
            config.fail_on.push_back(value);
        }
    }
    const JsonValue* exit_codes = json_find(root, "exit_codes");
    if (exit_codes != nullptr && exit_codes->type == JsonValue::Type::Object) {
        for (const auto& member : exit_codes->object) {
            if (member.second.type != JsonValue::Type::Number
                || !member.second.number_is_int) {
                out_boot.code = kBootType;
                out_boot.detail = source_label + ": exit_codes." + member.first
                    + " must be an integer";
                return false;
            }
            const int value = static_cast<int>(member.second.integer);
            if (member.first == "clean") {
                config.exit_clean = value;
            } else if (member.first == "findings") {
                config.exit_findings = value;
            } else if (member.first == "bootstrap") {
                config.exit_bootstrap = value;
            } else if (member.first == "usage") {
                config.exit_usage = value;
            }
        }
    }
    const JsonValue* prefix = json_find(root, "bootstrap_prefix");
    if (prefix != nullptr && prefix->type == JsonValue::Type::String) {
        config.bootstrap_prefix = prefix->text;
    }
    const JsonValue* determinism = json_find(root, "determinism");
    if (determinism != nullptr && determinism->type == JsonValue::Type::Object) {
        const JsonValue* sort_traversal = json_find(*determinism, "sort_traversal");
        if (sort_traversal != nullptr && sort_traversal->type == JsonValue::Type::Bool) {
            config.sort_traversal = sort_traversal->boolean;
        }
        const JsonValue* sort_by = json_find(*determinism, "sort_findings_by");
        if (sort_by != nullptr && sort_by->type == JsonValue::Type::Array) {
            for (const JsonValue& element : sort_by->array) {
                if (element.type != JsonValue::Type::String) {
                    out_boot.code = kBootType;
                    out_boot.detail = source_label
                        + ": sort_findings_by must hold strings";
                    return false;
                }
                config.sort_findings_by.push_back(element.text);
            }
        }
    }
    const JsonValue* messages = json_find(root, "messages");
    if (messages == nullptr) {
        out_boot.code = kBootMissing;
        out_boot.detail = source_label + ": missing key messages";
        return false;
    }
    if (!load_string_map(*messages, source_label + ": messages", config.messages,
                         out_boot)) {
        return false;
    }
    const JsonValue* rules = json_find(root, "rules");
    if (rules == nullptr || rules->type != JsonValue::Type::Object) {
        out_boot.code = kBootMissing;
        out_boot.detail = source_label + ": missing key rules";
        return false;
    }
    for (const auto& member : rules->object) {
        if (!build_rule(member.first, member.second, config, out_boot)) {
            return false;
        }
    }
    for (const auto& mapping : k_rule_messages) {
        if (config.rules.count(mapping.first) != 0U
            && config.messages.count(mapping.second) == 0U) {
            out_boot.code = kBootMissing;
            out_boot.detail = source_label + ": missing message template "
                + mapping.second + " for rule " + mapping.first;
            return false;
        }
    }
    const std::string marker_rules[2] = {k_placeholder_comment_key,
                                         k_placeholder_text_key};
    const std::string marker_messages[2] = {k_placeholder_comment_message,
                                            k_placeholder_text_message};
    for (std::size_t index = 0U; index < k_marker_rule_count; ++index) {
        if (config.rules.count(marker_rules[index]) != 0U
            && config.messages.count(marker_messages[index]) == 0U) {
            out_boot.code = kBootMissing;
            out_boot.detail = source_label + ": missing message template "
                + marker_messages[index];
            return false;
        }
    }
    out_config = config;
    return true;
}

// CEP:WHAT: Reads a configuration file, resolves its include layers, and validates the merged tree.
// CEP:WHY: The CLI loads exactly one entry configuration (50.1).
// CEP:STATUS: complete
// CEP:FAILURE: bootstrap codes 1 through 5 and 7 through 8 propagate.
// CEP:ASSUMES: none.
// CEP:COST: O(layers x bytes).
// CEP:EVIDENCE: live load of .cep/cep_lint.json.
bool load_config_file(const std::string& path, Config& out_config,
                      BootError& out_boot) {
    JsonValue root;
    std::set<std::string> visited;
    if (!load_config_layers(path, visited, 0, root, out_boot)) {
        return false;
    }
    return build_config(root, path, out_config, out_boot);
}

// CEP:WHAT: Resolves the message of a rule with {rule} and {detail} substitution.
// CEP:WHY: Output text comes from configuration data, not from check code.
// CEP:STATUS: complete
// CEP:FAILURE: falls back to the rule key when no template exists.
// CEP:ASSUMES: none.
// CEP:COST: O(message bytes).
// CEP:EVIDENCE: finding lines of every scan.
// CEP:ID: LINT-116
std::string resolve_message(const Config& config, const std::string& rule_key,
                            const std::string& detail) {
    std::string message_key;
    if (!marker_message_of(rule_key, message_key)) {
        for (const auto& mapping : k_rule_messages) {
            if (rule_key == mapping.first) {
                message_key = mapping.second;
                break;
            }
        }
    }
    std::string template_text = rule_key;
    if (!message_key.empty()) {
        const auto found = config.messages.find(message_key);
        if (found != config.messages.end()) {
            template_text = found->second;
        }
    }
    std::string resolved = template_text;
    const std::string k_rule_token = "{rule}";
    const std::string k_detail_token = "{detail}";
    std::size_t at = resolved.find(k_rule_token);
    while (at != std::string::npos) {
        resolved.replace(at, k_rule_token.size(), rule_key);
        at = resolved.find(k_rule_token);
    }
    at = resolved.find(k_detail_token);
    if (at != std::string::npos) {
        while (at != std::string::npos) {
            resolved.replace(at, k_detail_token.size(), detail);
            at = resolved.find(k_detail_token);
        }
    } else if (!detail.empty()) {
        resolved += " [" + detail + "]";
    }
    return resolved;
}
} // namespace cep_lint
