// CEP:FILE: tools/cep_lint/src/checks.cpp
// CEP:WHAT: Check engine of cep_lint: dispatches the thirteen configured check primitives over scanned sources and the cross-file document, registry, and Rosetta rules.
// CEP:WHY: Chapter 50.3 fixes each rule's detection semantics; this unit is the mechanism that executes them over configuration data only.
// CEP:CLASS: CEP-2
// CEP:STATUS: complete
// CEP:FAILURE: cross-file failures degrade to findings; unreadable registry or standard document is a bootstrap 1 failure; no check throws.
// CEP:ASSUMES: scan_source produced the segmented views; rules were validated by build_config.
// CEP:COST: O(files x lines x rules) with regex work proportional to configured patterns.
// CEP:EVIDENCE: every scenario of tools/cep_lint/tests/manifest.json; the repository self-lint.

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <ctime>
#include <fstream>
#include <set>
#include <sys/stat.h>

#include "lint.hpp"

namespace cep_lint {

bool path_exists(const std::string& path);

namespace {

// Fixed probes the primitives own as mechanism (chapter 50.3 wording).
const char* k_unsafe_probe = "\\bunsafe\\b";
const char* k_number_probe = "\\b[0-9][0-9A-Za-z.]*";
const char* k_macro_probe = "^\\s*#\\s*define\\s+([A-Za-z_][A-Za-z0-9_]*)";

// Mechanism constants of the primitives: date-stamp widths, numeric-prefix and
// base values, regex group floors, heading and documentation suffix lengths.
constexpr std::size_t k_date_stamp_len = 10U, k_date_buffer_len = 11U;
constexpr std::size_t k_min_grouped_match = 2U;
constexpr std::size_t k_num_prefix_len = 2U, k_md_suffix_len = 3U;
constexpr std::size_t k_heading_prefix_len = 2U;
constexpr long long k_base_decimal = 10, k_base_hex = 16, k_base_binary = 2;
constexpr int k_hex_letter_offset = 10;

// CEP:WHAT: Adds one finding with the rule's severity and resolved message.
// CEP:WHY: One emission path keeps severity and message handling uniform.
// CEP:STATUS: complete
// CEP:FAILURE: none.
// CEP:ASSUMES: none.
// CEP:COST: Constant.
// CEP:EVIDENCE: every rule scenario.
void emit(const Config& config, const RuleConfig& rule, const std::string& file,
          std::int64_t line, const std::string& detail,
          std::vector<Finding>& out_findings) {
    Finding finding;
    finding.file = file;
    finding.line = line;
    finding.rule = rule.key;
    finding.severity = rule.severity;
    finding.message = resolve_message(config, rule.key, detail);
    out_findings.push_back(finding);
}

// CEP:WHAT: Returns the block attached to a function, verifying the gap lines satisfy the configured gap pattern.
// CEP:WHY: A block separated from its definition by foreign lines is not the function's block.
// CEP:STATUS: complete
// CEP:FAILURE: returns null when no block qualifies.
// CEP:ASSUMES: the file's blocks and lines are populated.
// CEP:COST: O(gap lines).
// CEP:EVIDENCE: func-block scenarios.
const CommentBlock* block_of(const SourceFile& file, const FunctionDef& function,
                             const RuleConfig& rule) {
    const CommentBlock* best = nullptr;
    for (const CommentBlock& block : file.blocks) {
        if (block.end_line < function.name_line) {
            best = &block;
        }
    }
    if (best == nullptr) {
        return nullptr;
    }
    const auto gap = rule.regexes.find("gap_pattern");
    if (gap == rule.regexes.end()) {
        return best;
    }
    for (std::int64_t line_no = best->end_line + 1; line_no < function.name_line;
         ++line_no) {
        const std::string& raw =
            file.lines[static_cast<std::size_t>(line_no - 1)].raw;
        if (!regex_search_safe(gap->second, raw)) {
            return nullptr;
        }
    }
    return best;
}

// CEP:WHAT: Returns a required field of a block or null.
// CEP:STATUS: complete
// CEP:FAILURE: none.
// CEP:ASSUMES: none.
// CEP:COST: Logarithmic.
// CEP:EVIDENCE: header and stub scenarios.
const std::string* field_of(const CommentBlock& block, const std::string& name) {
    const auto found = block.fields.find(name);
    if (found == block.fields.end()) {
        return nullptr;
    }
    return &found->second.second;
}

// CEP:WHAT: Runs the comment_block_schema primitive in its configured mode.
// CEP:WHY: File headers, status values, and stub declarations are schema facts over comment blocks (50.3).
// CEP:STATUS: complete
// CEP:FAILURE: violations become findings.
// CEP:ASSUMES: none.
// CEP:COST: O(blocks x fields).
// CEP:EVIDENCE: header, status, and stub scenarios; CEP:ID: LINT-107
void check_comment_block_schema(const Config& config, const RuleConfig& rule,
                                const std::vector<SourceFile>& files,
                                std::vector<Finding>& out_findings) {
    if (rule.mode == "file_header") {
        const long long max_start = rule.ints.count("max_start_line") != 0U
            ? rule.ints.at("max_start_line") : 3;
        for (const SourceFile& file : files) {
            if (!file.has_header || file.header_start_line > max_start) {
                emit(config, rule, file.path, 1, "no compliant header block",
                     out_findings);
                continue;
            }
            std::string missing;
            bool complete = true;
            const CommentBlock* header = nullptr;
            for (const CommentBlock& block : file.blocks) {
                if (block.start_line == file.header_start_line) {
                    header = &block;
                    break;
                }
            }
            if (header == nullptr) {
                emit(config, rule, file.path, 1, "no compliant header block",
                     out_findings);
                continue;
            }
            for (const std::string& field : rule.string_lists.at("required_fields")) {
                if (field_of(*header, field) == nullptr) {
                    complete = false;
                    if (!missing.empty()) {
                        missing += " ";
                    }
                    missing += field;
                }
            }
            if (!complete) {
                emit(config, rule, file.path, header->start_line,
                     "missing fields " + missing, out_findings);
            }
            const std::string* class_value = field_of(*header, rule.strings.at("class_field"));
            if (class_value != nullptr) {
                bool allowed = false;
                for (const std::string& candidate : rule.string_lists.at("allowed_classes")) {
                    if (candidate == *class_value) {
                        allowed = true;
                    }
                }
                if (!allowed) {
                    emit(config, rule, file.path, header->start_line,
                         "class " + *class_value + " is not allowed", out_findings);
                }
            }
        }
        return;
    }
    if (rule.mode == "status_value") {
        const std::string& status_field = rule.strings.at("status_field");
        for (const SourceFile& file : files) {
            for (const CommentBlock& block : file.blocks) {
                const std::string* value = field_of(block, status_field);
                if (value == nullptr) {
                    continue;
                }
                bool allowed = false;
                for (const std::string& candidate : rule.string_lists.at("allowed_values")) {
                    if (candidate == *value) {
                        allowed = true;
                    }
                }
                if (!allowed) {
                    emit(config, rule, file.path, block.start_line,
                         "status " + *value + " is not allowed", out_findings);
                }
            }
        }
        return;
    }
    if (rule.mode == "stub_requirements") {
        const std::string& status_field = rule.strings.at("status_field");
        for (const SourceFile& file : files) {
            for (const CommentBlock& block : file.blocks) {
                const std::string* value = field_of(block, status_field);
                if (value == nullptr) {
                    continue;
                }
                bool stubbed = false;
                for (const std::string& candidate : rule.string_lists.at("statuses")) {
                    if (candidate == *value) {
                        stubbed = true;
                    }
                }
                if (!stubbed) {
                    continue;
                }
                for (const std::string& field : rule.string_lists.at("required_fields")) {
                    if (field_of(block, field) == nullptr) {
                        emit(config, rule, file.path, block.start_line,
                             "missing field " + field, out_findings);
                    }
                }
            }
        }
    }
}

// CEP:WHAT: Runs the function_policy primitive in its configured mode.
// CEP:WHY: Function blocks, stub bodies, constant returns, naming, and ID declarations are facts over extracted definitions (50.3).
// CEP:STATUS: complete
// CEP:FAILURE: violations become findings.
// CEP:ASSUMES: the extractor found the definitions.
// CEP:COST: O(functions x fields).
// CEP:EVIDENCE: function scenarios; CEP:ID: LINT-108
void check_function_policy(const Config& config, const RuleConfig& rule,
                           const std::vector<SourceFile>& files,
                           std::vector<Finding>& out_findings) {
    const long long min_statements = rule.ints.count("min_body_statements") != 0U
        ? rule.ints.at("min_body_statements") : 2;
    for (const SourceFile& file : files) {
        for (const FunctionDef& function : file.functions) {
            const CommentBlock* block = block_of(file, function, rule);
            if (rule.mode == "block") {
                if (function.stmt_count < min_statements) {
                    continue;
                }
                if (block == nullptr) {
                    emit(config, rule, file.path, function.name_line,
                         function.name, out_findings);
                    continue;
                }
                for (const std::string& field : rule.string_lists.at("required_fields")) {
                    if (field_of(*block, field) == nullptr) {
                        emit(config, rule, file.path, block->start_line,
                             function.name + " lacks " + field, out_findings);
                    }
                }
                continue;
            }
            if (rule.mode == "stub_body") {
                if (!function.empty_body || block == nullptr) {
                    if (function.empty_body && block == nullptr) {
                        emit(config, rule, file.path, function.name_line,
                             function.name, out_findings);
                    }
                    continue;
                }
                const std::string* status = field_of(*block, rule.strings.at("suppress_status_field"));
                if (status == nullptr) {
                    emit(config, rule, file.path, function.name_line,
                         function.name, out_findings);
                    continue;
                }
                bool suppressed = false;
                for (const std::string& candidate : rule.string_lists.at("suppress_statuses")) {
                    if (candidate == *status) {
                        suppressed = true;
                    }
                }
                if (!suppressed) {
                    emit(config, rule, file.path, function.name_line,
                         function.name, out_findings);
                }
                continue;
            }
            if (rule.mode == "constant_return") {
                if (function.stmt_count != 1 || function.empty_body) {
                    continue;
                }
                const auto pattern = rule.regexes.find("pattern");
                if (pattern == rule.regexes.end()) {
                    continue;
                }
                for (std::int64_t line_no = function.body_open_line;
                     line_no < function.body_close_line; ++line_no) {
                    const std::string& code =
                        file.lines[static_cast<std::size_t>(line_no - 1)].code;
                    if (regex_search_safe(pattern->second, code)) {
                        emit(config, rule, file.path, line_no, function.name,
                             out_findings);
                    }
                }
                continue;
            }
            if (rule.mode == "naming") {
                if (function.is_destructor || function.is_operator
                    || function.is_constructor_like) {
                    continue;
                }
                const auto pattern = rule.regexes.find("name_pattern");
                if (pattern == rule.regexes.end()) {
                    continue;
                }
                if (!std::regex_match(function.name, pattern->second.re)) {
                    emit(config, rule, file.path, function.name_line, function.name,
                         out_findings);
                }
                continue;
            }
            if (rule.mode == "id") {
                const long long max_statements = rule.ints.count("max_id_statements") != 0U
                    ? rule.ints.at("max_id_statements") : 10;
                if (function.stmt_count <= max_statements) {
                    continue;
                }
                const std::string* id = block != nullptr ? field_of(*block, "CEP:ID") : nullptr;
                if (id == nullptr) {
                    emit(config, rule, file.path, function.name_line, function.name,
                         out_findings);
                    continue;
                }
                const auto pattern = rule.regexes.find("id_pattern");
                const std::string full_spelling = "CEP:ID: " + *id;
                if (pattern != rule.regexes.end()
                    && !std::regex_match(full_spelling, pattern->second.re)) {
                    emit(config, rule, file.path, block->start_line, *id, out_findings);
                }
            }
        }
    }
}

// CEP:WHAT: Runs comment_regex, string_literal_regex, and flat_code_regex line primitives.
// CEP:WHY: Line-shaped rules share one scan loop with a subject selector and optional suppression.
// CEP:STATUS: complete
// CEP:FAILURE: violations become findings.
// CEP:ASSUMES: patterns compiled at load.
// CEP:COST: O(lines x patterns).
// CEP:EVIDENCE: line-rule scenarios; CEP:ID: LINT-109
void check_line_regex(const Config& config, const RuleConfig& rule,
                      const std::vector<SourceFile>& files,
                      std::vector<Finding>& out_findings) {
    const auto pattern = rule.regexes.find("pattern");
    if (pattern == rule.regexes.end()) {
        return;
    }
    const auto suppression = rule.regexes.find("suppression_pattern");
    const auto skip = rule.regexes.find("skip_pattern");
    const bool on_comment = rule.check == "comment_regex";
    const bool on_string = rule.check == "string_literal_regex";
    for (const SourceFile& file : files) {
        for (std::size_t index = 0U; index < file.lines.size(); ++index) {
            const LineRecord& line = file.lines[index];
            const std::string& subject = on_comment ? line.comment
                : (on_string ? line.strings : line.code);
            if (subject.empty()) {
                continue;
            }
            if (skip != rule.regexes.end()
                && regex_search_safe(skip->second, subject)) {
                continue;
            }
            std::smatch match;
            if (!regex_search_safe(pattern->second, subject, match)) {
                continue;
            }
            if (suppression != rule.regexes.end()
                && regex_search_safe(suppression->second, subject)) {
                continue;
            }
            std::string detail = match.str(0);
            const auto line_group = rule.ints.find("line_group");
            if (line_group != rule.ints.end()
                && static_cast<std::size_t>(line_group->second) < match.size()) {
                detail = match.str(static_cast<std::size_t>(line_group->second));
                const auto name_pattern = rule.regexes.find("name_pattern");
                if (name_pattern != rule.regexes.end()
                    && std::regex_match(detail, name_pattern->second.re)) {
                    continue;
                }
            }
            emit(config, rule, file.path, static_cast<std::int64_t>(index) + 1, detail,
                 out_findings);
        }
    }
}

// CEP:WHAT: Produces the UTC YYYY-MM-DD stamp used for waiver expiration checks.
// CEP:WHY: Waivers must carry an expiration date (chapter 34.7); comparing against the current UTC date keeps expired waivers from suppressing findings.
// CEP:STATUS: complete
// CEP:FAILURE: none; the stamp is a pure function of the system clock.
// CEP:ASSUMES: UTC calendar time is the reference for expiration policy.
// CEP:COST: Constant per call.
// CEP:EVIDENCE: waiver self-test scenarios.
std::string today_stamp() {
    const std::time_t now = std::time(nullptr);
    std::tm utc{};
    gmtime_r(&now, &utc);
    char buffer[k_date_buffer_len];
    const std::size_t size = std::strftime(buffer, sizeof(buffer), "%Y-%m-%d", &utc);
    return size == k_date_stamp_len ? std::string(buffer, size)
                                    : std::string("0000-00-00");
}

// CEP:WHAT: Reports whether a context token occurs in joined statement text as a whole identifier.
// CEP:WHY: Chapter 50.3 exempts the sanctioned declaration forms by keyword; a raw substring match exempts a statement merely carrying an identifier such as lex_reserved_construct, which is not a sanctioned declaration.
// CEP:STATUS: complete
// CEP:FAILURE: none; a non-token occurrence never exempts.
// CEP:ASSUMES: identifier characters are letters, digits, and underscores; the joined text is the comment-stripped code view.
// CEP:COST: O(joined bytes) per context.
// CEP:EVIDENCE: magic-number scenarios; CEP:ID: LINT-112
bool contains_context_token(const std::string& text, const std::string& token) {
    if (token.empty()) {
        return false;
    }
    const auto identifier_char = [](char c) noexcept {
        return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z')
            || (c >= '0' && c <= '9') || c == '_';
    };
    std::size_t at = 0U;
    while ((at = text.find(token, at)) != std::string::npos) {
        const bool left_bounded = at == 0U || !identifier_char(text[at - 1U]);
        const std::size_t after = at + token.size();
        const bool right_bounded = after == text.size()
            || !identifier_char(text[after]);
        if (left_bounded && right_bounded) {
            return true;
        }
        at += 1U;
    }
    return false;
}

// CEP:WHAT: Builds the joined statement text containing one code line: backward to the statement opener (a line ending with an opening brace is included, a semicolon or closing brace ends the walk) and forward to the statement end, across the whole enclosing declaration.
// CEP:WHY: Chapter 50.3 applies the numeric-literal exemption to the enclosing statement, so an enumerator of an arbitrarily long enum or a literal of an arbitrarily long sanctioned declaration inherits that declaration's exempt context.
// CEP:STATUS: complete
// CEP:FAILURE: none; a boundary-free run joins to the file bounds.
// CEP:ASSUMES: a line whose code ends with an opening brace opens the statement; a line ending with a semicolon or closing brace closes one; comment and string views are already stripped from the code view.
// CEP:COST: O(enclosing statement span) per query.
// CEP:EVIDENCE: magic-number scenarios; CEP:ID: LINT-111
bool statement_exempt(const std::vector<LineRecord>& lines, std::size_t at,
                      const std::vector<std::string>& contexts) {
    const auto ends_boundary = [](std::string_view code, bool opener) noexcept {
        std::size_t end = code.size();
        while (end > 0U && (code[end - 1U] == ' ' || code[end - 1U] == '\t')) {
            end -= 1U;
        }
        if (end == 0U) {
            return false;
        }
        const char last = code[end - 1U];
        if (last == '{') {
            return true;
        }
        return opener ? false : (last == ';' || last == '}');
    };
    std::size_t begin = at;
    while (begin > 0U) {
        const std::size_t previous = begin - 1U;
        if (ends_boundary(lines[previous].code, true)) {
            begin = previous;
            break;
        }
        if (ends_boundary(lines[previous].code, false)) {
            begin = previous + 1U;
            break;
        }
        begin = previous;
    }
    std::size_t finish = at;
    if (!ends_boundary(lines[at].code, false)) {
        while (finish + 1U < lines.size()) {
            finish += 1U;
            if (ends_boundary(lines[finish].code, false)) {
                break;
            }
        }
    }
    std::string joined;
    for (std::size_t index = begin; index <= finish; index += 1U) {
        joined += " ";
        joined += lines[index].code;
    }
    for (const std::string& context : contexts) {
        if (contains_context_token(joined, context)) {
            return true;
        }
    }
    return false;
}

// CEP:WHAT: Parses the numeric value of a literal token for the allowed-values comparison.
// CEP:WHY: 0x0 and 0 must compare equal so hexadecimal zero is sanctioned (50.3).
// CEP:STATUS: complete
// CEP:FAILURE: returns false for tokens without a value.
// CEP:ASSUMES: the token starts with a digit.
// CEP:COST: O(token bytes).
// CEP:EVIDENCE: magic-number scenarios.
bool parse_number_value(const std::string& token, long long& out_value) {
    std::size_t at = 0U;
    long long base = k_base_decimal;
    if (token.size() > k_num_prefix_len && token[0] == '0'
        && (token[1] == 'x' || token[1] == 'X')) {
        base = k_base_hex;
        at = k_num_prefix_len;
    } else if (token.size() > k_num_prefix_len && token[0] == '0'
        && (token[1] == 'b' || token[1] == 'B')) {
        base = k_base_binary;
        at = k_num_prefix_len;
    }
    long long value = 0;
    bool any = false;
    while (at < token.size()) {
        const char c = token[at];
        int digit = -1;
        if (c >= '0' && c <= '9') {
            digit = c - '0';
        } else if (c >= 'a' && c <= 'f') {
            digit = c - 'a' + k_hex_letter_offset;
        } else if (c >= 'A' && c <= 'F') {
            digit = c - 'A' + k_hex_letter_offset;
        }
        if (digit < 0 || digit >= base) {
            break;
        }
        value = value * base + digit;
        any = true;
        at += 1U;
    }
    if (!any) {
        return false;
    }
    out_value = value;
    return true;
}

// CEP:WHAT: Runs the numeric_literal_policy primitive.
// CEP:WHY: Bare literals outside the sanctioned values are unsanctioned except in the configured exempt contexts (50.3).
// CEP:STATUS: complete
// CEP:FAILURE: violations become findings.
// CEP:ASSUMES: character literals live in the strings view.
// CEP:COST: O(code lines).
// CEP:EVIDENCE: magic-number scenarios; CEP:ID: LINT-110
void check_numeric_literal_policy(const Config& config, const RuleConfig& rule,
                                  const std::vector<SourceFile>& files,
                                  std::vector<Finding>& out_findings) {
    RegexBox probe;
    if (!compile_regex(k_number_probe, false, probe)) {
        return;
    }
    std::set<long long> allowed;
    for (long long value : rule.int_lists.at("allowed_values")) {
        allowed.insert(value);
    }
    for (const SourceFile& file : files) {
        for (std::size_t index = 0U; index < file.lines.size(); ++index) {
            const LineRecord& line = file.lines[index];
            if (line.code.empty() || line.is_preprocessor) {
                continue;
            }
            if (statement_exempt(file.lines, index, rule.string_lists.at("exempt_contexts"))) {
                continue;
            }
            std::size_t at = 0U;
            while (at < line.code.size()) {
                const std::string rest = line.code.substr(at);
                std::smatch match;
                if (!regex_search_safe(probe, rest, match)) {
                    break;
                }
                long long value = 0;
                if (parse_number_value(match.str(0), value)
                    && allowed.count(value) == 0U) {
                    emit(config, rule, file.path, static_cast<std::int64_t>(index) + 1,
                         match.str(0), out_findings);
                }
                at += static_cast<std::size_t>(match.position(0))
                    + match.str(0).size();
            }
        }
    }
}

// CEP:WHAT: Runs the macro_prefix_policy primitive.
// CEP:WHY: Object-like macro names must follow the CEP_ or include-guard patterns (50.3).
// CEP:STATUS: complete
// CEP:FAILURE: violations become findings.
// CEP:ASSUMES: function-like macros are exempt.
// CEP:COST: O(preprocessor lines).
// CEP:EVIDENCE: macro scenarios.
void check_macro_prefix_policy(const Config& config, const RuleConfig& rule,
                               const std::vector<SourceFile>& files,
                               std::vector<Finding>& out_findings) {
    RegexBox probe;
    if (!compile_regex(k_macro_probe, false, probe)) {
        return;
    }
    const auto name_pattern = rule.regexes.find("name_pattern");
    const auto guard_pattern = rule.regexes.find("guard_pattern");
    for (const SourceFile& file : files) {
        for (std::size_t index = 0U; index < file.lines.size(); ++index) {
            const LineRecord& line = file.lines[index];
            if (!line.is_preprocessor
                || line.code.find("define") == std::string::npos) {
                continue;
            }
            std::smatch match;
            if (!regex_search_safe(probe, line.raw, match)
                || match.size() < k_min_grouped_match) {
                continue;
            }
            const std::size_t after_name =
                static_cast<std::size_t>(match.position(1)) + match.str(1).size();
            const bool function_like = after_name < line.raw.size()
                && line.raw[after_name] == '(';
            if (function_like) {
                continue;
            }
            const std::string name = match.str(1);
            bool ok = false;
            if (name_pattern != rule.regexes.end()
                && std::regex_match(name, name_pattern->second.re)) {
                ok = true;
            }
            if (!ok && guard_pattern != rule.regexes.end()
                && std::regex_match(name, guard_pattern->second.re)) {
                ok = true;
            }
            if (!ok) {
                emit(config, rule, file.path, static_cast<std::int64_t>(index) + 1,
                     name, out_findings);
            }
        }
    }
}

// CEP:WHAT: Runs the banned_token_policy primitive.
// CEP:WHY: Hot-class files must not contain the configured tokens in code (50.3).
// CEP:STATUS: complete
// CEP:FAILURE: violations become findings.
// CEP:ASSUMES: tokens compiled with word boundaries.
// CEP:COST: O(code bytes x tokens).
// CEP:EVIDENCE: hot-banned scenarios.
void check_banned_token_policy(const Config& config, const RuleConfig& rule,
                               const std::vector<SourceFile>& files,
                               std::vector<Finding>& out_findings) {
    const auto tokens = rule.regex_lists.find("tokens");
    if (tokens == rule.regex_lists.end()) {
        return;
    }
    const std::string& class_field = rule.strings.at("class_field");
    for (const SourceFile& file : files) {
        bool applies = false;
        if (file.has_header) {
            for (const CommentBlock& block : file.blocks) {
                if (block.start_line == file.header_start_line) {
                    const std::string* value = field_of(block, class_field);
                    if (value != nullptr) {
                        for (const std::string& candidate :
                             rule.string_lists.at("applies_to_classes")) {
                            if (candidate == *value) {
                                applies = true;
                            }
                        }
                    }
                    break;
                }
            }
        }
        if (!applies) {
            continue;
        }
        for (std::size_t index = 0U; index < file.lines.size(); ++index) {
            const std::string& code = file.lines[index].code;
            for (const RegexBox& token : tokens->second) {
                std::smatch match;
                if (regex_search_safe(token, code, match)) {
                    emit(config, rule, file.path,
                         static_cast<std::int64_t>(index) + 1, match.str(0),
                         out_findings);
                }
            }
        }
    }
}

// CEP:WHAT: Runs the file_topology_policy primitive.
// CEP:WHY: Atomic files respect the class line limit and junk-drawer names are rejected (50.3).
// CEP:STATUS: complete
// CEP:FAILURE: violations become findings.
// CEP:ASSUMES: line counts come from segmentation.
// CEP:COST: O(files).
// CEP:EVIDENCE: atomic-file scenarios.
void check_file_topology_policy(const Config& config, const RuleConfig& rule,
                                const std::vector<SourceFile>& files,
                                std::vector<Finding>& out_findings) {
    const auto limits = rule.int_maps.find("line_limits");
    const long long default_limit = rule.ints.count("default_limit") != 0U
        ? rule.ints.at("default_limit") : 800;
    for (const SourceFile& file : files) {
        long long limit = default_limit;
        if (limits != rule.int_maps.end() && !file.header_class.empty()) {
            const auto found = limits->second.find(file.header_class);
            if (found != limits->second.end()) {
                limit = found->second;
            }
        }
        if (file.line_count > limit) {
            emit(config, rule, file.path, 1,
                 std::to_string(file.line_count) + " lines exceeds "
                     + std::to_string(limit),
                 out_findings);
        }
        std::size_t slash = file.path.find_last_of('/');
        const std::string name =
            slash == std::string::npos ? file.path : file.path.substr(slash + 1U);
        for (const std::string& junk : rule.string_lists.at("junk_names")) {
            if (name.find(junk) != std::string::npos) {
                emit(config, rule, file.path, 1, "junk-drawer name " + name,
                     out_findings);
            }
        }
    }
}

// CEP:WHAT: Runs the unsafe_doc_policy primitive.
// CEP:WHY: Every code occurrence of unsafe needs a CEP:UNSAFE field in the enclosing block or the file header (50.3).
// CEP:STATUS: complete
// CEP:FAILURE: violations become findings.
// CEP:ASSUMES: string occurrences are not code usage.
// CEP:COST: O(code lines).
// CEP:EVIDENCE: unsafe-doc scenarios.
void check_unsafe_doc_policy(const Config& config, const RuleConfig& rule,
                             const std::vector<SourceFile>& files,
                             std::vector<Finding>& out_findings) {
    RegexBox probe;
    if (!compile_regex(k_unsafe_probe, false, probe)) {
        return;
    }
    for (const SourceFile& file : files) {
        const CommentBlock* header = nullptr;
        for (const CommentBlock& block : file.blocks) {
            if (block.start_line == file.header_start_line && file.has_header) {
                header = &block;
                break;
            }
        }
        const bool header_documents = header != nullptr
            && field_of(*header, "CEP:UNSAFE") != nullptr;
        for (std::size_t index = 0U; index < file.lines.size(); ++index) {
            const std::string& code = file.lines[index].code;
            std::smatch match;
            if (!regex_search_safe(probe, code, match)) {
                continue;
            }
            bool documented = header_documents;
            if (!documented) {
                for (const CommentBlock& block : file.blocks) {
                    const std::int64_t line_no = static_cast<std::int64_t>(index) + 1;
                    if (block.end_line < line_no
                        && field_of(block, "CEP:UNSAFE") != nullptr) {
                        bool still_attached = true;
                        for (std::int64_t gap_line = block.end_line + 1;
                             gap_line < line_no; ++gap_line) {
                            const std::string& raw =
                                file.lines[static_cast<std::size_t>(gap_line - 1)].raw;
                            if (!raw.empty()
                                && raw.find_first_not_of(" \t({") != std::string::npos) {
                                still_attached = false;
                            }
                        }
                        if (still_attached) {
                            documented = true;
                        }
                    }
                }
            }
            if (!documented) {
                emit(config, rule, file.path, static_cast<std::int64_t>(index) + 1,
                     match.str(0), out_findings);
            }
        }
    }
}

// CEP:WHAT: Runs the secret_probe_policy primitive.
// CEP:WHY: Secret-shaped content in comments or strings is a severity 0 defect (50.3).
// CEP:STATUS: complete
// CEP:FAILURE: violations become findings.
// CEP:ASSUMES: patterns encode the assignment shape themselves.
// CEP:COST: O(comment and string bytes x patterns).
// CEP:EVIDENCE: secret scenarios.
void check_secret_probe_policy(const Config& config, const RuleConfig& rule,
                               const std::vector<SourceFile>& files,
                               std::vector<Finding>& out_findings) {
    const auto patterns = rule.regex_lists.find("patterns");
    if (patterns == rule.regex_lists.end()) {
        return;
    }
    const auto suppression = rule.regexes.find("suppression_pattern");
    for (const SourceFile& file : files) {
        bool exempt = false;
        for (const std::string& path : rule.string_lists.at("exempt_paths")) {
            if (file.path.find(path) != std::string::npos) {
                exempt = true;
            }
        }
        if (exempt) {
            continue;
        }
        for (std::size_t index = 0U; index < file.lines.size(); ++index) {
            const LineRecord& line = file.lines[index];
            std::string subject = line.comment + " " + line.strings;
            if (subject == " ") {
                continue;
            }
            for (const RegexBox& pattern : patterns->second) {
                std::smatch match;
                if (regex_search_safe(pattern, subject, match)) {
                    if (suppression != rule.regexes.end() && suppression->second.enabled
                        && regex_search_safe(suppression->second, subject)) {
                        continue;
                    }
                    emit(config, rule, file.path, static_cast<std::int64_t>(index) + 1,
                         "secret-shaped content", out_findings);
                }
            }
        }
    }
}

// CEP:WHAT: Runs the doc_rule_coverage primitive.
// CEP:WHY: The standard document and the configuration must agree bidirectionally with unique headings and a matching version (50.3).
// CEP:STATUS: complete
// CEP:FAILURE: drift becomes findings against the document; an unreadable document is bootstrap 1.
// CEP:ASSUMES: doc_path resolves under the scan root.
// CEP:COST: O(document lines).
// CEP:EVIDENCE: doc-sync scenarios; CEP:ID: LINT-111
void check_doc_rule_coverage(const Config& config, const RuleConfig& rule,
                             const std::string& scan_root,
                             std::vector<Finding>& out_findings, BootError& out_boot) {
    const std::string path = scan_root.empty() ? rule.strings.at("doc_path")
        : scan_root + "/" + rule.strings.at("doc_path");
    std::string content;
    if (!read_file(path, content, out_boot)) {
        return;
    }
    const auto heading = rule.regexes.find("heading_pattern");
    const auto version = rule.regexes.find("version_pattern");
    if (heading == rule.regexes.end() || version == rule.regexes.end()) {
        return;
    }
    // Scope to the configured chapter: the heading span between the chapter
    // heading ("# 50. ...") and the next top-level chapter. Other chapters
    // document their own rule catalogs under the same heading shape.
    const std::string chapter_head = "# " + config.chapter + ".";
    std::set<std::string> seen;
    std::int64_t line_no = 0;
    std::size_t at = 0U;
    bool in_chapter = config.chapter.empty();
    while (at <= content.size()) {
        std::size_t end = content.find('\n', at);
        if (end == std::string::npos) {
            end = content.size();
        }
        const std::string line_text = content.substr(at, end - at);
        line_no += 1;
        if (!config.chapter.empty() && line_text.compare(0U, 1U, "#") == 0U) {
            if (line_text.compare(0U, chapter_head.size(), chapter_head) == 0U) {
                in_chapter = true;
            } else if (in_chapter
                       && line_text.compare(0U, k_heading_prefix_len, "# ") == 0U) {
                in_chapter = false;
            }
        }
        if (!in_chapter) {
            if (end == content.size()) {
                break;
            }
            at = end + 1U;
            continue;
        }
        std::smatch match;
        if (regex_search_safe(heading->second, line_text, match)
            && match.size() >= k_min_grouped_match) {
            const std::string name = match.str(1);
            if (seen.count(name) != 0U) {
                emit(config, rule, path, line_no, "duplicate heading " + name,
                     out_findings);
            }
            seen.insert(name);
            if (config.rules.count(name) == 0U) {
                emit(config, rule, path, line_no,
                     "documented rule " + name + " is not configured", out_findings);
            }
        }
        if (regex_search_safe(version->second, line_text, match)
            && match.size() >= k_min_grouped_match) {
            if (match.str(1) != config.standard_version) {
                emit(config, rule, path, line_no,
                     "document version " + match.str(1) + " != configuration version "
                         + config.standard_version,
                     out_findings);
            }
        }
        if (end == content.size()) {
            break;
        }
        at = end + 1U;
    }
    for (const auto& entry : config.rules) {
        if (seen.count(entry.first) == 0U) {
            emit(config, rule, path, 1,
                 "configured rule " + entry.first + " has no heading", out_findings);
        }
    }
}

// CEP:WHAT: Loads the Rosetta registry when the rule configures one.
// CEP:WHY: The registry is the bidirectional index between identifiers and documentation files (50.3).
// CEP:STATUS: complete
// CEP:FAILURE: a missing or malformed registry is bootstrap 1 or 2.
// CEP:ASSUMES: registry schema is an object mapping identifier to {"file": path}.
// CEP:COST: O(registry size).
// CEP:EVIDENCE: rosetta scenarios.
bool load_registry(const std::string& path, std::map<std::string, std::string>& out_entries,
                   BootError& out_boot) {
    std::string content;
    if (!read_file(path, content, out_boot)) {
        return false;
    }
    JsonValue root;
    JsonError error;
    if (!parse_json(content, path, root, error)) {
        out_boot.code = kBootJson;
        out_boot.detail = path + ":" + std::to_string(error.line) + ":"
            + std::to_string(error.column) + ": " + error.message;
        return false;
    }
    out_entries.clear();
    const JsonValue* entries = json_find(root, "entries");
    if (entries == nullptr) {
        return true;
    }
    if (entries->type != JsonValue::Type::Object) {
        out_boot.code = kBootType;
        out_boot.detail = path + ": entries must be an object";
        return false;
    }
    for (const auto& member : entries->object) {
        const JsonValue* file = json_find(member.second, "file");
        if (file != nullptr && file->type == JsonValue::Type::String) {
            out_entries[member.first] = file->text;
        }
    }
    return true;
}

// CEP:WHAT: Collects documentation files under the docs prefix with their registry-relative identifier.
// CEP:WHY: The reverse direction of the Rosetta check walks the documentation tree (50.3).
// CEP:STATUS: complete
// CEP:FAILURE: an absent directory yields no files.
// CEP:ASSUMES: files are named <DOMAIN>-<id>.md under domain directories.
// CEP:COST: O(tree size).
// CEP:EVIDENCE: rosetta scenarios.
void collect_doc_files(const std::string& prefix,
                       std::vector<std::pair<std::string, std::string>>& out_files) {
    std::vector<std::string> found;
    std::vector<std::string> globs;
    globs.push_back("**/*.md");
    BootError boot;
    if (!path_exists(prefix) || !collect_files({prefix}, globs, true, found, boot)) {
        return;
    }
    for (const std::string& file : found) {
        std::size_t slash = file.find_last_of('/');
        const std::string name =
            slash == std::string::npos ? file : file.substr(slash + 1U);
        if (name.size() >= k_md_suffix_len
            && name.compare(name.size() - k_md_suffix_len, k_md_suffix_len,
                            ".md") == 0U) {
            out_files.emplace_back(name.substr(0U, name.size() - k_md_suffix_len),
                                   file);
        }
    }
}

// CEP:WHAT: Runs the rosetta_policy primitive in its configured shape.
// CEP:WHY: Registry and documentation tree must agree in both directions and every file must carry the tier and inquisition headings (50.3).
// CEP:STATUS: complete
// CEP:FAILURE: drift becomes findings; a configured but missing registry is bootstrap 1.
// CEP:ASSUMES: none.
// CEP:COST: O(registry + files x headings).
// CEP:EVIDENCE: rosetta scenarios; CEP:ID: LINT-112
void check_rosetta_policy(const Config& config, const RuleConfig& rule,
                          const std::string& scan_root,
                          std::vector<Finding>& out_findings, BootError& out_boot) {
    std::map<std::string, std::string> entries;
    const auto registry_path = rule.strings.find("registry_path");
    if (registry_path != rule.strings.end()) {
        const std::string path = scan_root.empty() ? registry_path->second
            : scan_root + "/" + registry_path->second;
        if (!load_registry(path, entries, out_boot)) {
            return;
        }
    }
    const auto prefix = rule.strings.find("docs_prefix");
    const std::string prefix_path = scan_root.empty()
        ? (prefix != rule.strings.end() ? prefix->second : std::string("docs/functions"))
        : scan_root + "/"
            + (prefix != rule.strings.end() ? prefix->second
                                            : std::string("docs/functions"));
    std::vector<std::pair<std::string, std::string>> doc_files;
    collect_doc_files(prefix_path, doc_files);
    std::set<std::string> doc_ids;
    for (const auto& doc : doc_files) {
        doc_ids.insert(doc.first);
    }
    if (registry_path != rule.strings.end()) {
        for (const auto& entry : entries) {
            if (doc_ids.count(entry.first) == 0U) {
                emit(config, rule, entry.second.empty() ? prefix_path : entry.second, 1,
                     "registry entry " + entry.first + " has no file", out_findings);
            }
        }
        for (const auto& doc : doc_files) {
            if (entries.count(doc.first) == 0U) {
                emit(config, rule, doc.second, 1,
                     "file " + doc.first + " has no registry entry", out_findings);
            }
        }
    }
    const bool wants_tiers = rule.key == "CEP-LINT-DOC-TIERS";
    const bool wants_inquisition = rule.key == "CEP-LINT-DOC-INQUISITION";
    if (!wants_tiers && !wants_inquisition) {
        return;
    }
    for (const auto& doc : doc_files) {
        std::string content;
        BootError read_boot;
        if (!read_file(doc.second, content, read_boot)) {
            emit(config, rule, doc.second, 1, "unreadable", out_findings);
            continue;
        }
        if (wants_tiers) {
            if (content.find("## Tier 1: Beginner") == std::string::npos
                || content.find("## Tier 2: Silicon Reality") == std::string::npos) {
                emit(config, rule, doc.second, 1, "missing tier headings",
                     out_findings);
            }
        }
        if (wants_inquisition
            && content.find("## Silent Failure Checklist") == std::string::npos) {
            emit(config, rule, doc.second, 1, "missing silent failure checklist",
                 out_findings);
        }
    }
}

} // namespace

// CEP:WHAT: Reports whether a path exists.
// CEP:WHY: The Rosetta walk must tolerate an absent documentation tree.
// CEP:STATUS: complete
// CEP:FAILURE: returns false on stat errors.
// CEP:ASSUMES: POSIX stat.
// CEP:COST: One stat call.
// CEP:EVIDENCE: empty-registry compliance.
bool path_exists(const std::string& path) {
    struct stat info {};
    return stat(path.c_str(), &info) == 0;
}

// CEP:WHAT: Runs every configured check over the scanned files and the cross-file rules.
// CEP:WHY: One dispatcher keeps rule order deterministic and cross-file rules single-shot (50.2).
// CEP:STATUS: complete
// CEP:FAILURE: bootstrap failures propagate; rule failures are findings.
// CEP:ASSUMES: configuration validated, sources scanned.
// CEP:COST: O(rules x files x lines).
// CEP:EVIDENCE: the full repository scan; CEP:ID: LINT-113
// CEP:ID: LINT-113
bool run_checks(const Config& config, const std::vector<SourceFile>& all_files,
                const std::string& scan_root, std::vector<Finding>& out_findings,
                std::vector<Finding>& out_waived, BootError& out_boot) {
    // Emergency waivers of chapter 34.7 validate before any rule runs: an
    // expired or incomplete waiver fails the scan even on otherwise clean
    // sources, so suppression is never silent.
    std::vector<Waiver> waivers;
    if (!load_waivers(scan_root + "/.cep/waivers", today_stamp(), waivers, out_boot)) {
        return false;
    }
    out_waived.clear();
    // Per-file source rules apply to C++ translation units and headers only;
    // other targets (the standard document) exist to drive the cross-file
    // rules such as DOC-SYNC.
    std::vector<SourceFile> files;
    for (const SourceFile& file : all_files) {
        const bool is_source = file.path.size() >= 4U
            && (file.path.compare(file.path.size() - 4U, 4U, ".cpp") == 0U
                || file.path.compare(file.path.size() - 4U, 4U, ".hpp") == 0U
                || file.path.compare(file.path.size() - 2U, 2U, ".h") == 0U
                || file.path.compare(file.path.size() - 3U, 3U, ".cc") == 0U);
        if (is_source) {
            files.push_back(file);
        }
    }
    for (const auto& entry : config.rules) {
        const RuleConfig& rule = entry.second;
        if (rule.check == "comment_block_schema") {
            check_comment_block_schema(config, rule, files, out_findings);
        } else if (rule.check == "function_policy") {
            check_function_policy(config, rule, files, out_findings);
        } else if (rule.check == "comment_regex" || rule.check == "string_literal_regex"
            || rule.check == "flat_code_regex") {
            check_line_regex(config, rule, files, out_findings);
        } else if (rule.check == "numeric_literal_policy") {
            check_numeric_literal_policy(config, rule, files, out_findings);
        } else if (rule.check == "macro_prefix_policy") {
            check_macro_prefix_policy(config, rule, files, out_findings);
        } else if (rule.check == "banned_token_policy") {
            check_banned_token_policy(config, rule, files, out_findings);
        } else if (rule.check == "file_topology_policy") {
            check_file_topology_policy(config, rule, files, out_findings);
        } else if (rule.check == "unsafe_doc_policy") {
            check_unsafe_doc_policy(config, rule, files, out_findings);
        } else if (rule.check == "secret_probe_policy") {
            check_secret_probe_policy(config, rule, files, out_findings);
        } else if (rule.check == "doc_rule_coverage") {
            check_doc_rule_coverage(config, rule, scan_root, out_findings, out_boot);
        } else if (rule.check == "rosetta_policy") {
            check_rosetta_policy(config, rule, scan_root, out_findings, out_boot);
        }
    }
    std::size_t kept = 0U;
    for (const Finding& finding : out_findings) {
        if (!finding_waived(waivers, finding)) {
            out_findings[kept] = finding;
            kept += 1U;
        } else {
            out_waived.push_back(finding);
        }
    }
    out_findings.resize(kept);
    return true;
}
} // namespace cep_lint
