#ifndef TETHER_TOOLS_CEP_LINT_LINT_HPP
#define TETHER_TOOLS_CEP_LINT_LINT_HPP

// CEP:FILE: tools/cep_lint/src/lint.hpp
// CEP:WHAT: Shared internal interface for the cep_lint mechanical enforcement tool.
// CEP:WHY: The five translation units exchange JSON trees, validated configuration, scan results, and findings through one declared contract, so duplicate declarations across units cannot drift.
// CEP:CLASS: CEP-2
// CEP:STATUS: complete
// CEP:FAILURE: Load failures return false and fill a BootError with a CEP-LINT-BOOT code; no exception crosses the tool boundary.
// CEP:ASSUMES: POSIX paths, byte-transparent text input, and the classic "C" locale for all output.
// CEP:COST: Offline tooling; compile-time only for consumers, linear scans at runtime.
// CEP:EVIDENCE: cep_lint --self-test passes every manifest scenario; cep_lint tools/cep_lint/src is clean.

#include <cstdint>
#include <map>
#include <regex>
#include <string>
#include <vector>

namespace cep_lint {

// Bootstrap failure codes of chapter 50.4, mechanism constants.
constexpr int kBootIo = 1;
constexpr int kBootJson = 2;
constexpr int kBootInclude = 3;
constexpr int kBootMissing = 4;
constexpr int kBootType = 5;
constexpr int kBootCheck = 6;
constexpr int kBootSeverity = 7;
constexpr int kBootRegex = 8;
constexpr int kBootWaiver = 9;

// Lint severities are the violation classes 0..3 of section 34.2.
constexpr std::size_t kSeverityLevels = 4;

constexpr int kMaxIncludeDepth = 16;
constexpr int kMaxJsonDepth = 100;

// One detected violation. Sorting follows the configured key list.
struct Finding {
    std::string file;
    std::int64_t line = 0;
    std::string rule;
    std::string message;
    int severity = 0;
};

// Bootstrap failure description; code zero means no failure.
struct BootError {
    int code = 0;
    std::string detail;
};

// Minimal deterministic JSON tree. Object members live in an ordered map so
// iteration is sorted and never depends on input order.
struct JsonValue {
    enum class Type { Null, Bool, Number, String, Array, Object };
    Type type = Type::Null;
    bool boolean = false;
    double number = 0.0;
    bool number_is_int = false;
    std::int64_t integer = 0;
    std::string text;
    std::vector<JsonValue> array;
    std::map<std::string, JsonValue> object;
    int line = 0;
    int column = 0;
};

struct JsonError {
    bool ok = true;
    std::string message;
    int line = 0;
    int column = 0;
};

// Parses JSON text into a tree. Returns false and fills the error with the
// source position on malformed input. Duplicate object keys keep the last
// occurrence, which keeps the tree a pure function of the text.
bool parse_json(const std::string& input, const std::string& source_label,
                JsonValue& out_root, JsonError& out_error);

// Returns the named object member, or null when absent or when the value is
// not an object.
const JsonValue* json_find(const JsonValue& value, const std::string& key);
const char* json_type_name(JsonValue::Type type);

// A regular expression compiled from configuration data. Disabled boxes hold
// empty patterns and never match; invalid boxes fail compilation and never
// match, so a broken pattern cannot silently pass.
struct RegexBox {
    std::string pattern;
    bool icase = false;
    bool enabled = false;
    bool valid = false;
    std::regex re;
};

// Compiles the pattern; returns false when std::regex rejects it (bootstrap 8).
bool compile_regex(const std::string& pattern, bool icase, RegexBox& out_box);

// Search wrappers that treat a runtime regex failure as "no match" so one bad
// pattern cannot crash the whole scan.
bool regex_search_safe(const RegexBox& box, const std::string& subject,
                       std::smatch& out_match);
bool regex_search_safe(const RegexBox& box, const std::string& subject);

// Escapes regex metacharacters so configuration tokens match literally.
std::string regex_quote(const std::string& text);

// ASCII-only lowering; the tool never depends on locale tables.
std::string ascii_lower(const std::string& text);

// Shell-style glob with "/" segments: "**" spans directories, "*" and "?" stay
// inside one segment.
bool glob_match(const std::string& pattern, const std::string& text);

// One validated rule configuration. Typed parameter maps are filled during
// schema validation, so check code reads them without re-parsing JSON.
struct RuleConfig {
    std::string key;
    std::string check;
    std::string mode;
    int severity = 0;
    std::map<std::string, std::string> strings;
    std::map<std::string, long long> ints;
    std::map<std::string, bool> bools;
    std::map<std::string, std::vector<std::string>> string_lists;
    std::map<std::string, std::vector<long long>> int_lists;
    std::map<std::string, std::map<std::string, long long>> int_maps;
    std::map<std::string, RegexBox> regexes;
    std::map<std::string, std::vector<RegexBox>> regex_lists;
};

struct Config {
    std::string standard_name;
    std::string standard_version;
    std::string doc_path;
    std::string chapter;
    std::vector<int> fail_on;
    int exit_clean = 0;
    int exit_findings = 1;
    int exit_bootstrap = 2;
    int exit_usage = 3;
    std::string bootstrap_prefix = "CEP-LINT-BOOT-";
    std::vector<std::string> file_globs;
    bool sort_traversal = true;
    std::vector<std::string> sort_findings_by;
    std::map<std::string, std::string> messages;
    std::map<std::string, RuleConfig> rules;
};

// Validates a merged configuration tree and fills the typed Config. Handles
// bootstrap codes 4 (missing key), 5 (wrong type), 6 (unknown check), 7
// (severity range), and 8 (invalid regex).
bool build_config(const JsonValue& root, const std::string& source_label,
                  Config& out_config, BootError& out_boot);

// Reads a configuration file, resolves its "include" layers with cycle and
// depth detection (bootstrap 1, 2, 3), then validates the merged tree.
bool load_config_file(const std::string& path, Config& out_config,
                      BootError& out_boot);

// Resolves the message template of a rule: substitutes "{rule}" and
// "{detail}", and appends the detail in brackets when the template carries no
// placeholder for it.
std::string resolve_message(const Config& config, const std::string& rule_key,
                            const std::string& detail);

// One segmented source line.
struct LineRecord {
    std::string raw;
    std::string code;    // comments and literal contents blanked
    std::string comment; // comment regions, markers included
    std::string strings; // string and character literal contents
    bool is_preprocessor = false;
    bool has_comment = false;
};

// A contiguous run of comment lines with the CEP fields found inside it.
struct CommentBlock {
    std::int64_t start_line = 0;
    std::int64_t end_line = 0;
    std::map<std::string, std::pair<std::int64_t, std::string>> fields;
};

// One recognized function definition, extracted lexically from the code view.
struct FunctionDef {
    std::int64_t name_line = 0;
    std::string name;
    bool is_destructor = false;
    bool is_operator = false;
    bool is_constructor_like = false;
    std::int64_t body_open_line = 0;
    std::int64_t body_close_line = 0;
    std::size_t body_open_offset = 0;
    std::size_t body_close_offset = 0;
    std::int64_t stmt_count = 0;
    bool empty_body = false;
    bool has_block = false;
    std::int64_t block_start_line = 0;
    std::int64_t block_end_line = 0;
};

struct SourceFile {
    std::string path;
    std::vector<LineRecord> lines;
    std::string flat_code;
    std::vector<std::size_t> line_offsets;
    bool has_header = false;
    std::int64_t header_start_line = 0;
    std::int64_t header_end_line = 0;
    std::string header_class;
    std::vector<CommentBlock> blocks;
    std::vector<FunctionDef> functions;
    std::vector<std::pair<std::int64_t, std::string>> declared_ids;
    std::int64_t line_count = 0;
};

// Segments one file: line records, comment blocks, CEP fields, the file
// header, recognized function definitions, and declared CEP:ID values.
void scan_source(const std::string& display_path, const std::string& content,
                 SourceFile& out_file);

// Expands the command-line targets: explicit files always scan; directories
// expand recursively and keep only files matching a configured glob. Returns
// false with a bootstrap 1 failure when a target is unreadable.
bool collect_files(const std::vector<std::string>& args,
                   const std::vector<std::string>& globs, bool sort_traversal,
                   std::vector<std::string>& out_files, BootError& out_boot);

// Reads one file as bytes with carriage returns stripped. Returns false with
// a bootstrap 1 failure when the file cannot be opened.
bool read_file(const std::string& path, std::string& out_content,
               BootError& out_boot);

// Runs every configured check over the scanned files. Cross-file rules
// (document coverage and the Rosetta policy) run once per invocation. Waivers
// of the scan root's .cep/waivers/ directory are validated up front (an expired
// waiver is a bootstrap failure) and applied to the findings: suppressed
// findings move to out_waived so the caller can print every suppression.
bool run_checks(const Config& config, const std::vector<SourceFile>& files,
                const std::string& scan_root, std::vector<Finding>& out_findings,
                std::vector<Finding>& out_waived, BootError& out_boot);

// Sorts findings by the configured key list (file, line, rule, message).
void sort_findings(std::vector<Finding>& findings,
                   const std::vector<std::string>& keys);

// One validated emergency waiver of chapter 34.7: every mandatory field is a
// nonempty string and expiration is a YYYY-MM-DD date of today or later.
struct Waiver {
    std::string rule;
    std::string path;
    std::string reason;
    std::string owner;
    std::string ticket;
    std::string security_review;
    std::string performance_review;
    std::string expiration;
};

// Loads every JSON waiver file of one directory in sorted order. A missing
// directory yields an empty list and success; a malformed file, a missing
// mandatory field, or an expired date fails with the waiver bootstrap code.
bool load_waivers(const std::string& directory, const std::string& today,
                  std::vector<Waiver>& out_waivers, BootError& out_boot);

// Reports whether one finding is suppressed by a validated waiver: the rule
// key must match exactly and the file must match the waiver's path glob.
bool finding_waived(const std::vector<Waiver>& waivers, const Finding& finding);

} // namespace cep_lint

#endif
