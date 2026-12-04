// CEP:FILE: tools/cep_lint/src/main.cpp
// CEP:WHAT: Command line entry of cep_lint: option parsing per 50.1, bootstrap reporting, the scan pipeline, exit-code mapping, and the manifest-driven self-test.
// CEP:WHY: The tool is the mechanical enforcement gate of CEP&CC chapter 50; its invocation contract, determinism, and exit codes are normative.
// CEP:CLASS: CEP-2
// CEP:STATUS: complete
// CEP:FAILURE: bootstrap failures print CEP-LINT-BOOT-<n> and exit 2; usage errors exit 3; findings in fail_on exit 1; clean scans exit 0.
// CEP:ASSUMES: POSIX filesystem, classic "C" locale, single process run.
// CEP:COST: O(files x lines x rules); the self-test materializes one directory tree per scenario.
// CEP:EVIDENCE: the four gate commands of 50.6 run green: --version, --self-test, the source self-lint, and DOC-SYNC.

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

#include "lint.hpp"

namespace {

constexpr const char* k_tool_name = "cep_lint";
constexpr const char* k_tool_version = "1.0.0";
constexpr const char* k_default_config = ".cep/cep_lint.json";
constexpr int k_exit_usage = 3; // usage errors exit with this before the configuration loads

// CEP:WHAT: Prints the usage text.
// CEP:WHY: Usage errors must name the accepted options.
// CEP:STATUS: complete
// CEP:FAILURE: none.
// CEP:ASSUMES: none.
// CEP:COST: Constant.
// CEP:EVIDENCE: the usage error path.
void print_usage() {
    std::printf("usage: cep_lint [--config, -c <path>] [--self-test, -t] "
                "[--help, -h] [--version, -v] [<file or directory>...]\n");
}

// CEP:WHAT: Reports whether an argument is the given long or short option.
// CEP:STATUS: complete
// CEP:FAILURE: none.
// CEP:ASSUMES: none.
// CEP:COST: Constant.
// CEP:EVIDENCE: option parsing.
bool is_option(const char* arg, const char* long_name, const char* short_name) {
    return std::strcmp(arg, long_name) == 0 || std::strcmp(arg, short_name) == 0;
}

// CEP:WHAT: Writes one file with the scenario source into a fresh scenario directory.
// CEP:WHY: The self-test materializes every manifest scenario deterministically.
// CEP:STATUS: complete
// CEP:FAILURE: returns false when directory creation or writing fails.
// CEP:ASSUMES: POSIX mkdir.
// CEP:COST: O(source bytes).
// CEP:EVIDENCE: self-test scenarios.
// CEP:ID: LINT-124
bool materialize_scenario(const std::string& root, const std::string& source,
                          const std::string& suffix, std::string& out_path) {
    const std::string dir = root + "/src";
    if (system(("mkdir -p '" + dir + "'").c_str()) != 0) {
        return false;
    }
    out_path = dir + "/scenario_" + suffix + ".cpp";
    FILE* out = std::fopen(out_path.c_str(), "wb");
    if (out == nullptr) {
        return false;
    }
    const std::size_t written = std::fwrite(source.data(), 1U, source.size(), out);
    std::fclose(out);
    return written == source.size();
}

// CEP:WHAT: Writes one staged extra file of a scenario under its root.
// CEP:WHY: Registry, documentation, and standards-document scenarios need real trees on disk.
// CEP:STATUS: complete
// CEP:FAILURE: returns false when directory creation or writing fails.
// CEP:ASSUMES: the path is relative to the scenario root.
// CEP:COST: O(content bytes).
// CEP:EVIDENCE: the rosetta and doc-sync scenarios.
// CEP:ID: LINT-127
bool materialize_extra(const std::string& root, const std::string& relative,
                       const std::string& content) {
    const std::size_t slash = relative.find_last_of('/');
    if (slash != std::string::npos) {
        const std::string dir = root + "/" + relative.substr(0U, slash);
        if (system(("mkdir -p '" + dir + "'").c_str()) != 0) {
            return false;
        }
    }
    const std::string path = root + "/" + relative;
    FILE* out = std::fopen(path.c_str(), "wb");
    if (out == nullptr) {
        return false;
    }
    const std::size_t written = std::fwrite(content.data(), 1U, content.size(), out);
    std::fclose(out);
    return written == content.size();
}

// CEP:WHAT: Runs one self-test scenario and reports pass or fail.
// CEP:WHY: The manifest pins exact expected finding counts per rule (50.6 item 3).
// CEP:STATUS: complete
// CEP:FAILURE: returns false on count mismatch or materialization failure.
// CEP:ASSUMES: the configuration is loaded and valid.
// CEP:COST: One scan per scenario.
// CEP:EVIDENCE: the self-test gate.
// CEP:ID: LINT-126
bool run_scenario(const cep_lint::Config& config, const cep_lint::JsonValue& scenario,
                  const std::string& root, std::size_t index) {
    const cep_lint::JsonValue* name = cep_lint::json_find(scenario, "name");
    const cep_lint::JsonValue* rule_key = cep_lint::json_find(scenario, "rule");
    const cep_lint::JsonValue* expect = cep_lint::json_find(scenario, "expect_findings");
    const cep_lint::JsonValue* source = cep_lint::json_find(scenario, "source");
    const cep_lint::JsonValue* boot_expect = cep_lint::json_find(scenario, "expect_boot");
    const int scenario_boot =
        (boot_expect != nullptr && boot_expect->type == cep_lint::JsonValue::Type::Number)
        ? static_cast<int>(boot_expect->integer) : -1;
    // A bootstrap scenario pins the boot code instead of a finding count.
    if (name == nullptr || rule_key == nullptr || source == nullptr
        || (expect == nullptr && scenario_boot < 0)
        || name->type != cep_lint::JsonValue::Type::String
        || rule_key->type != cep_lint::JsonValue::Type::String
        || (expect != nullptr && expect->type != cep_lint::JsonValue::Type::Number)
        || source->type != cep_lint::JsonValue::Type::String) {
        std::printf("FAIL scenario %zu (malformed manifest entry)\n", index);
        return false;
    }
    static_cast<void>(system(("rm -rf '" + root + "'").c_str()));
    std::string path;
    if (!materialize_scenario(root, source->text, std::to_string(index), path)) {
        std::printf("FAIL %s (could not materialize source)\n", name->text.c_str());
        return false;
    }
    const cep_lint::JsonValue* extras = cep_lint::json_find(scenario, "extra_files");
    if (extras != nullptr && extras->type == cep_lint::JsonValue::Type::Array) {
        for (const cep_lint::JsonValue& extra : extras->array) {
            const cep_lint::JsonValue* extra_path = cep_lint::json_find(extra, "path");
            const cep_lint::JsonValue* extra_content = cep_lint::json_find(extra, "content");
            if (extra_path == nullptr || extra_content == nullptr
                || extra_path->type != cep_lint::JsonValue::Type::String
                || extra_content->type != cep_lint::JsonValue::Type::String) {
                std::printf("FAIL %s (malformed extra file entry)\n", name->text.c_str());
                return false;
            }
            if (!materialize_extra(root, extra_path->text, extra_content->text)) {
                std::printf("FAIL %s (could not materialize %s)\n",
                            name->text.c_str(), extra_path->text.c_str());
                return false;
            }
        }
    }
    cep_lint::BootError boot;
    std::string content;
    if (!cep_lint::read_file(path, content, boot)) {
        std::printf("FAIL %s (unreadable source)\n", name->text.c_str());
        return false;
    }
    cep_lint::SourceFile file;
    cep_lint::scan_source(path, content, file);
    std::vector<cep_lint::SourceFile> sources;
    sources.push_back(file);
    std::vector<cep_lint::Finding> findings;
    std::vector<cep_lint::Finding> waived;
    if (!cep_lint::run_checks(config, sources, root, findings, waived, boot)) {
        if (scenario_boot >= 0) {
            const bool pass = boot.code == scenario_boot;
            std::printf("%s %s (expected boot %d, saw %d)\n", pass ? "PASS" : "FAIL",
                        name->text.c_str(), scenario_boot, boot.code);
            return pass;
        }
        std::printf("FAIL %s (check bootstrap %d)\n", name->text.c_str(), boot.code);
        return false;
    }
    if (scenario_boot >= 0) {
        std::printf("FAIL %s (expected boot %d, scan succeeded)\n",
                    name->text.c_str(), scenario_boot);
        return false;
    }
    const long long expected = expect != nullptr ? expect->integer : 0;
    long long matched = 0;
    for (const cep_lint::Finding& finding : findings) {
        if (finding.rule == rule_key->text) {
            matched += 1;
        }
    }
    const bool pass = matched == expected;
    std::printf("%s %s (expected %lld, saw %lld of %s)\n",
                pass ? "PASS" : "FAIL", name->text.c_str(), expected,
                static_cast<long long>(matched), rule_key->text.c_str());
    return pass;
}

// CEP:WHAT: Loads the self-test manifest and runs every scenario against the live configuration.
// CEP:WHY: 50.6 item 3 requires exact-count scenarios for every rule.
// CEP:STATUS: complete
// CEP:FAILURE: returns false when any scenario fails; a missing manifest is a bootstrap 1 failure.
// CEP:ASSUMES: the manifest lives at tools/cep_lint/tests/manifest.json relative to the working directory or the repository root.
// CEP:COST: One scan per scenario.
// CEP:EVIDENCE: the self-test gate.
// CEP:ID: LINT-114
int run_self_test(const cep_lint::Config& config) {
    const std::vector<std::string> candidates = {
        "tools/cep_lint/tests/manifest.json",
        "../tools/cep_lint/tests/manifest.json",
    };
    std::string manifest_path;
    cep_lint::BootError boot;
    std::string content;
    bool loaded = false;
    for (const std::string& candidate : candidates) {
        if (cep_lint::read_file(candidate, content, boot)) {
            manifest_path = candidate;
            loaded = true;
            break;
        }
    }
    if (!loaded) {
        std::printf("%s1: cannot open manifest\n", config.bootstrap_prefix.c_str());
        return config.exit_bootstrap;
    }
    cep_lint::JsonValue root;
    cep_lint::JsonError error;
    if (!cep_lint::parse_json(content, manifest_path, root, error)) {
        std::printf("%s2: manifest parse failure at %d:%d\n",
                    config.bootstrap_prefix.c_str(), error.line, error.column);
        return config.exit_bootstrap;
    }
    const cep_lint::JsonValue* scenarios = cep_lint::json_find(root, "scenarios");
    if (scenarios == nullptr || scenarios->type != cep_lint::JsonValue::Type::Array) {
        std::printf("%s4: manifest lacks scenarios array\n",
                    config.bootstrap_prefix.c_str());
        return config.exit_bootstrap;
    }
    const std::string root_dir = ".cep_lint_selftest";
    static_cast<void>(system(("rm -rf '" + root_dir + "'").c_str()));
    bool all_pass = true;
    std::size_t index = 0U;
    for (const cep_lint::JsonValue& scenario : scenarios->array) {
        if (!run_scenario(config, scenario, root_dir, index)) {
            all_pass = false;
        }
        index += 1U;
    }
    static_cast<void>(system(("rm -rf '" + root_dir + "'").c_str()));
    std::printf("self-test: %s (%zu scenarios)\n",
                all_pass ? "PASS" : "FAIL", scenarios->array.size());
    return all_pass ? config.exit_clean : config.exit_findings;
}

// CEP:WHAT: Runs the scan pipeline over the collected targets and prints findings.
// CEP:WHY: The main path shares one implementation between direct scans and gates.
// CEP:STATUS: complete
// CEP:FAILURE: returns the bootstrap or usage exit code on failure.
// CEP:ASSUMES: configuration loaded.
// CEP:COST: O(files x lines x rules).
// CEP:EVIDENCE: repository scans.
// CEP:ID: LINT-115
int run_scan(const cep_lint::Config& config, const std::vector<std::string>& targets) {
    cep_lint::BootError boot;
    std::vector<std::string> files;
    if (!cep_lint::collect_files(targets, config.file_globs, config.sort_traversal,
                                 files, boot)) {
        std::printf("%s%d: %s\n", config.bootstrap_prefix.c_str(), boot.code,
                    boot.detail.c_str());
        return config.exit_bootstrap;
    }
    std::vector<cep_lint::SourceFile> sources;
    for (const std::string& file : files) {
        std::string content;
        if (!cep_lint::read_file(file, content, boot)) {
            std::printf("%s%d: %s\n", config.bootstrap_prefix.c_str(), boot.code,
                        boot.detail.c_str());
            return config.exit_bootstrap;
        }
        cep_lint::SourceFile scanned;
        cep_lint::scan_source(file, content, scanned);
        sources.push_back(scanned);
    }
    std::vector<cep_lint::Finding> findings;
    std::vector<cep_lint::Finding> waived;
    if (!cep_lint::run_checks(config, sources, ".", findings, waived, boot)) {
        std::printf("%s%d: %s\n", config.bootstrap_prefix.c_str(), boot.code,
                    boot.detail.c_str());
        return config.exit_bootstrap;
    }
    cep_lint::sort_findings(waived, config.sort_findings_by);
    for (const cep_lint::Finding& finding : waived) {
        std::printf("waived %s:%lld:%s:%s\n", finding.file.c_str(),
                    static_cast<long long>(finding.line), finding.rule.c_str(),
                    finding.message.c_str());
    }
    cep_lint::sort_findings(findings, config.sort_findings_by);
    for (const cep_lint::Finding& finding : findings) {
        std::printf("%s:%lld:%s:%s\n", finding.file.c_str(),
                    static_cast<long long>(finding.line), finding.rule.c_str(),
                    finding.message.c_str());
    }
    bool failed = false;
    for (const cep_lint::Finding& finding : findings) {
        for (int severity : config.fail_on) {
            if (finding.severity == severity) {
                failed = true;
            }
        }
    }
    return failed ? config.exit_findings : config.exit_clean;
}

} // namespace

// CEP:WHAT: Parses arguments, loads the configuration, and dispatches to the scan or self-test path.
// CEP:WHY: 50.1 fixes the invocation contract and exit codes.
// CEP:STATUS: complete
// CEP:FAILURE: usage errors exit 3; bootstrap failures exit 2.
// CEP:ASSUMES: none.
// CEP:COST: Argument-linear plus pipeline cost.
// CEP:EVIDENCE: the CLI gate commands.
// CEP:ID: LINT-125
int main(int argc, char** argv) {
    std::vector<std::string> targets;
    std::string config_path;
    bool self_test = false;
    bool version_only = false;
    for (int index = 1; index < argc; index += 1) {
        const char* arg = argv[index];
        if (is_option(arg, "--config", "-c")) {
            if (index + 1 >= argc) {
                print_usage();
                return k_exit_usage;
            }
            index += 1;
            config_path = argv[index];
        } else if (is_option(arg, "--self-test", "-t")) {
            self_test = true;
        } else if (is_option(arg, "--version", "-v")) {
            version_only = true;
        } else if (is_option(arg, "--help", "-h")) {
            print_usage();
            return 0;
        } else if (arg[0] == '-' && arg[1] != '\0') {
            print_usage();
            return k_exit_usage;
        } else {
            targets.push_back(arg);
        }
    }
    if (config_path.empty()) {
        const char* from_env = std::getenv("CEP_LINT_CONFIG");
        if (from_env != nullptr && from_env[0] != '\0') {
            config_path = from_env;
        } else {
            config_path = k_default_config;
        }
    }
    cep_lint::Config config;
    cep_lint::BootError boot;
    if (!cep_lint::load_config_file(config_path, config, boot)) {
        std::printf("%s%d: %s\n", config.bootstrap_prefix.c_str(), boot.code,
                    boot.detail.c_str());
        return config.exit_bootstrap;
    }
    if (version_only) {
        std::printf("%s %s\n", k_tool_name, k_tool_version);
        std::printf("%s %s\n", config.standard_name.c_str(),
                    config.standard_version.c_str());
        return config.exit_clean;
    }
    if (self_test) {
        return run_self_test(config);
    }
    if (targets.empty()) {
        print_usage();
        return config.exit_usage;
    }
    return run_scan(config, targets);
}
