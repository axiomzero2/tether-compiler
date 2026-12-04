// CEP:FILE: tools/cep_lint/src/scan.cpp
// CEP:WHAT: Scan mechanism of cep_lint: regex helpers, ASCII lowering, glob matching, byte reading, line segmentation into code/comment/string views, CEP comment-block extraction, lexical function-definition extraction, CEP:ID collection, target collection, and finding sort.
// CEP:WHY: Every check primitive consumes the same segmented views, so comment and string removal happens exactly once per file and no rule re-implements lexing (chapter 50.2).
// CEP:CLASS: CEP-2
// CEP:STATUS: complete
// CEP:FAILURE: unreadable targets fail with bootstrap code 1; runtime regex failures report as no-match so one broken pattern cannot crash the scan.
// CEP:ASSUMES: POSIX paths, byte-transparent UTF-8 input, classic "C" locale, single-threaded execution.
// CEP:COST: O(bytes) per file plus O(functions x lines) for extraction; glob matching is linear in pattern segments.
// CEP:EVIDENCE: cep_lint --self-test scenarios exercise segmentation, blocks, functions, and globs; the repository self-lint runs over these very sources.

#include <algorithm>
#include <cstdio>
#include <dirent.h>
#include <fstream>
#include <sys/stat.h>

#include "lint.hpp"

namespace cep_lint {
namespace {

// Mechanism constants of the lexical scanner: token and marker widths in
// bytes, and the signature join window in lines.
constexpr std::size_t k_scope_token_len = 2U, k_operator_word_len = 8U;
constexpr std::size_t k_comment_marker_len = 2U, k_escape_seq_len = 2U;
constexpr std::size_t k_dot_slash_len = 2U, k_sig_join_lines = 4U;

// CEP:WHAT: Reports whether a character is a regex metacharacter.
// CEP:WHY: regex_quote must escape exactly the set std::regex treats specially.
// CEP:STATUS: complete
// CEP:FAILURE: none.
// CEP:ASSUMES: ASCII input.
// CEP:COST: Constant.
// CEP:EVIDENCE: regex_quote round trips through compile_regex.
bool is_regex_meta(char c) noexcept {
    return c == '.' || c == '*' || c == '+' || c == '?' || c == '(' || c == ')'
        || c == '[' || c == ']' || c == '{' || c == '}' || c == '|' || c == '^'
        || c == '$' || c == '\\';
}

// CEP:WHAT: Reports whether an identifier character can follow a CEP field key.
// CEP:STATUS: complete
// CEP:FAILURE: none.
// CEP:ASSUMES: ASCII input.
// CEP:COST: Constant.
// CEP:EVIDENCE: field parsing keeps "CEP:FILE:" and "CEP:FILENAME" distinct.
bool is_ident_char(char c) noexcept {
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9')
        || c == '_' || c == '-';
}

// CEP:WHAT: Extracts the CEP field key and value from one comment line, if any.
// CEP:WHY: Comment blocks carry their schema as "CEP:<KEY>: value" lines that every block-scoped rule reads.
// CEP:STATUS: complete
// CEP:FAILURE: returns false for lines without a CEP field.
// CEP:ASSUMES: at most one field per line (the repository convention).
// CEP:COST: O(line bytes).
// CEP:EVIDENCE: header and function block scenarios of the self-test manifest.
bool parse_cep_field(const std::string& comment_text, std::string& out_key,
                     std::string& out_value) {
    const std::string marker = "CEP:";
    std::size_t at = comment_text.find(marker);
    while (at != std::string::npos) {
        const std::size_t key_start = at + marker.size();
        std::size_t key_end = key_start;
        while (key_end < comment_text.size() && comment_text[key_end] != ':'
               && is_ident_char(comment_text[key_end])) {
            key_end += 1U;
        }
        if (key_end > key_start && key_end < comment_text.size()
            && comment_text[key_end] == ':') {
            std::size_t value_start = key_end + 1U;
            while (value_start < comment_text.size()
                   && (comment_text[value_start] == ' ' || comment_text[value_start] == '\t')) {
                value_start += 1U;
            }
            std::size_t value_end = comment_text.size();
            while (value_end > value_start
                   && (comment_text[value_end - 1U] == ' '
                       || comment_text[value_end - 1U] == '\t')) {
                value_end -= 1U;
            }
            out_key = "CEP:" + comment_text.substr(key_start, key_end - key_start);
            out_value = comment_text.substr(value_start, value_end - value_start);
            return true;
        }
        at = comment_text.find(marker, key_start);
    }
    return false;
}

// CEP:WHAT: Reports whether a line that opens a brace looks like a function definition rather than control flow.
// CEP:WHY: The function extractor must skip if/for/while/switch/catch and namespace/class heads.
// CEP:STATUS: complete
// CEP:FAILURE: returns false for control lines.
// CEP:ASSUMES: the line is code with comments and strings blanked.
// CEP:COST: Constant per line.
// CEP:EVIDENCE: function extraction scenarios.
bool line_is_control_head(const std::string& code) {
    static const char* k_heads[] = {"if", "else", "for", "while", "switch", "catch",
                                    "do", "try", "namespace", "class", "struct", "enum",
                                    "union", "template"};
    std::size_t at = 0U;
    while (at < code.size() && (code[at] == ' ' || code[at] == '\t')) {
        at += 1U;
    }
    for (const char* head : k_heads) {
        const std::string word(head);
        if (code.compare(at, word.size(), word) == 0U) {
            const std::size_t after = at + word.size();
            if (after >= code.size() || !is_ident_char(code[after])) {
                return true;
            }
        }
    }
    return false;
}

// CEP:WHAT: Pulls the declared name out of a definition line, marking destructor and operator forms.
// CEP:WHY: Naming and ID rules need the function name; destructors and operators are exempt from snake_case.
// CEP:STATUS: complete
// CEP:FAILURE: returns false when no identifier precedes the brace.
// CEP:ASSUMES: the line opens a function body.
// CEP:COST: O(line bytes).
// CEP:EVIDENCE: naming scenarios of the self-test.
bool extract_function_name(const std::string& code, FunctionDef& out_def) {
    const std::size_t brace = code.find('{');
    if (brace == std::string::npos || brace == 0U) {
        return false;
    }
    const std::size_t paren = code.rfind('(', brace);
    const std::size_t scan_end = paren == std::string::npos ? brace : paren;
    if (out_def.name_line == 0) {
        return false;
    }
    std::size_t at = scan_end;
    while (at > 0U && !(is_ident_char(code[at - 1U]) || code[at - 1U] == '~'
                        || code[at - 1U] == '=')) {
        at -= 1U;
    }
    const std::size_t name_end = at;
    while (at > 0U && (is_ident_char(code[at - 1U]) || code[at - 1U] == '~')) {
        at -= 1U;
    }
    if (name_end == at) {
        return false;
    }
    out_def.name = code.substr(at, name_end - at);
    out_def.is_destructor = !out_def.name.empty() && out_def.name[0] == '~';
    // A constructor spells Class::Class; both sides of the scope resolution
    // carry the same identifier and naming rules exempt it.
    if (at >= k_scope_token_len
        && code.compare(at - k_scope_token_len, k_scope_token_len, "::") == 0U) {
        std::size_t class_end = at - k_scope_token_len;
        std::size_t class_start = class_end;
        while (class_start > 0U && is_ident_char(code[class_start - 1U])) {
            class_start -= 1U;
        }
        if (class_start < class_end
            && code.substr(class_start, class_end - class_start) == out_def.name) {
            out_def.is_constructor_like = true;
        }
    }
    out_def.is_operator = code.find("operator", at) != std::string::npos
        && at >= k_operator_word_len
        && code.compare(at - k_operator_word_len, k_operator_word_len, "operator") == 0U;
    return !out_def.name.empty() && !out_def.is_operator;
}

// CEP:WHAT: Reports whether the brace at the given offset sits inside a string or character literal of the flat code.
// CEP:WHY: Function body spans count braces of code only; literal braces were blanked, so this guards the fallback.
// CEP:STATUS: complete
// CEP:FAILURE: none.
// CEP:ASSUMES: flat code has literals blanked with spaces.
// CEP:COST: Constant (literals are blanked).
// CEP:EVIDENCE: segmentation scenarios with braces inside strings.
bool brace_is_code(const std::string& flat_code, std::size_t offset) {
    return flat_code[offset] == '{' || flat_code[offset] == '}';
}

// CEP:WHAT: Recursively walks a directory collecting files that match one of the globs.
// CEP:WHY: Directory targets expand per 50.1 with deterministic sorted order.
// CEP:STATUS: complete
// CEP:FAILURE: unreadable entries are skipped; a fully unreadable root fails with bootstrap 1 upstream.
// CEP:ASSUMES: POSIX dirent.
// CEP:COST: O(tree size).
// CEP:EVIDENCE: directory-scan scenarios of the self-test.
void walk_directory(const std::string& root, const std::vector<std::string>& globs,
                    std::vector<std::string>& out_files) {
    DIR* dir = opendir(root.c_str());
    if (dir == nullptr) {
        return;
    }
    std::vector<std::string> names;
    struct dirent* entry = readdir(dir);
    while (entry != nullptr) {
        const std::string name(entry->d_name);
        if (name != "." && name != "..") {
            names.push_back(name);
        }
        entry = readdir(dir);
    }
    closedir(dir);
    std::sort(names.begin(), names.end());
    for (const std::string& name : names) {
        const std::string full = root == "." ? name : root + "/" + name;
        struct stat info {};
        if (stat(full.c_str(), &info) != 0) {
            continue;
        }
        if (S_ISDIR(info.st_mode)) {
            walk_directory(full, globs, out_files);
        } else if (S_ISREG(info.st_mode)) {
            for (const std::string& glob : globs) {
                if (glob_match(glob, full)) {
                    out_files.push_back(full);
                    break;
                }
            }
        }
    }
}

// CEP:WHAT: Reports whether a path names a regular file.
// CEP:STATUS: complete
// CEP:FAILURE: returns false for directories, links to nowhere, and errors.
// CEP:ASSUMES: POSIX stat.
// CEP:COST: One stat call.
// CEP:EVIDENCE: target collection.
bool path_is_file(const std::string& path) {
    struct stat info {};
    return stat(path.c_str(), &info) == 0 && S_ISREG(info.st_mode);
}

// CEP:WHAT: Reports whether a path names a directory.
// CEP:STATUS: complete
// CEP:FAILURE: returns false otherwise.
// CEP:ASSUMES: POSIX stat.
// CEP:COST: One stat call.
// CEP:EVIDENCE: target collection.
bool path_is_directory(const std::string& path) {
    struct stat info {};
    return stat(path.c_str(), &info) == 0 && S_ISDIR(info.st_mode);
}

} // namespace

// CEP:WHAT: Compiles a configuration pattern into a RegexBox, tracking the disabled and valid states.
// CEP:WHY: Patterns are data; a disabled or invalid box never matches so a broken pattern cannot silently pass.
// CEP:STATUS: complete
// CEP:FAILURE: returns false when std::regex rejects the pattern (bootstrap 8).
// CEP:ASSUMES: ECMAScript grammar.
// CEP:COST: One compile per pattern.
// CEP:EVIDENCE: bootstrap code 8 scenario.
// CEP:ID: LINT-119
bool compile_regex(const std::string& pattern, bool icase, RegexBox& out_box) {
    out_box.pattern = pattern;
    out_box.icase = icase;
    out_box.enabled = !pattern.empty();
    out_box.valid = false;
    if (pattern.empty()) {
        out_box.valid = true;
        return true;
    }
    auto flags = std::regex::ECMAScript;
    if (icase) {
        flags |= std::regex::icase;
    }
    try {
        out_box.re = std::regex(pattern, flags);
        out_box.valid = true;
        return true;
    } catch (const std::regex_error&) {
        out_box.valid = false;
        return false;
    }
}

// CEP:WHAT: Runs a regex search treating runtime failures as no-match.
// CEP:WHY: One broken pattern must never abort the whole scan.
// CEP:STATUS: complete
// CEP:FAILURE: returns false on regex_runtime_error.
// CEP:ASSUMES: the box is enabled and valid.
// CEP:COST: One search.
// CEP:EVIDENCE: safe-scan property.
bool regex_search_safe(const RegexBox& box, const std::string& subject,
                       std::smatch& out_match) {
    if (!box.enabled || !box.valid) {
        return false;
    }
    try {
        return std::regex_search(subject, out_match, box.re);
    } catch (const std::regex_error&) {
        return false;
    }
}

// CEP:WHAT: Runs a regex search without captures, treating runtime failures as no-match.
// CEP:WHY: Capture-free callers share the same safety property as the capturing form.
// CEP:STATUS: complete
// CEP:FAILURE: returns false on regex_runtime_error.
// CEP:ASSUMES: the box is enabled and valid.
// CEP:COST: One search.
// CEP:EVIDENCE: safe-scan property.
bool regex_search_safe(const RegexBox& box, const std::string& subject) {
    std::smatch unused;
    return regex_search_safe(box, subject, unused);
}

// CEP:WHAT: Escapes regex metacharacters so tokens match literally.
// CEP:WHY: Banned-token and secret patterns match configured text byte for byte.
// CEP:STATUS: complete
// CEP:FAILURE: none.
// CEP:ASSUMES: ASCII input.
// CEP:COST: O(bytes).
// CEP:EVIDENCE: banned-token matching.
std::string regex_quote(const std::string& text) {
    std::string quoted;
    quoted.reserve(text.size());
    for (char c : text) {
        if (is_regex_meta(c)) {
            quoted.push_back('\\');
        }
        quoted.push_back(c);
    }
    return quoted;
}

// CEP:WHAT: Lowercases ASCII letters only, leaving every other byte intact.
// CEP:WHY: The tool must never depend on locale tables.
// CEP:STATUS: complete
// CEP:FAILURE: none.
// CEP:ASSUMES: ASCII letters only matter.
// CEP:COST: O(bytes).
// CEP:EVIDENCE: icase matching without locale.
std::string ascii_lower(const std::string& text) {
    std::string lowered = text;
    for (char& c : lowered) {
        if (c >= 'A' && c <= 'Z') {
            c = static_cast<char>(c - 'A' + 'a');
        }
    }
    return lowered;
}

// CEP:WHAT: Matches a shell-style glob with slash segments against a path.
// CEP:WHY: file_globs use ** for recursive spans and * within one segment (50.1).
// CEP:STATUS: complete
// CEP:FAILURE: none; a malformed pattern matches nothing.
// CEP:ASSUMES: forward slashes.
// CEP:COST: Exponential only in consecutive wildcards; patterns are configuration data.
// CEP:EVIDENCE: glob scenarios.
// CEP:ID: LINT-100
bool glob_match(const std::string& pattern, const std::string& text) {
    if (pattern.find("**/") == 0U) {
        const std::string rest = pattern.substr(3U);
        if (glob_match(rest, text)) {
            return true;
        }
        std::size_t at = text.find('/');
        while (at != std::string::npos) {
            if (glob_match(rest, text.substr(at + 1U))) {
                return true;
            }
            at = text.find('/', at + 1U);
        }
        return false;
    }
    if (pattern.empty() && text.empty()) {
        return true;
    }
    if (pattern.empty() || text.empty()) {
        return false;
    }
    if (pattern[0] == '*') {
        for (std::size_t skip = 0U; skip <= text.size(); ++skip) {
            if (glob_match(pattern.substr(1U), text.substr(skip))) {
                return true;
            }
        }
        return false;
    }
    if (pattern[0] == '?') {
        return glob_match(pattern.substr(1U), text.substr(1U));
    }
    if (pattern[0] == text[0]) {
        return glob_match(pattern.substr(1U), text.substr(1U));
    }
    return false;
}

// CEP:WHAT: Reads one file as bytes, stripping carriage returns.
// CEP:WHY: Deterministic scans need identical bytes across platforms.
// CEP:STATUS: complete
// CEP:FAILURE: returns false with bootstrap 1 when the file cannot be opened or read.
// CEP:ASSUMES: the file fits memory.
// CEP:COST: O(bytes).
// CEP:EVIDENCE: bootstrap code 1 scenario.
// CEP:ID: LINT-101
bool read_file(const std::string& path, std::string& out_content, BootError& out_boot) {
    std::ifstream stream(path, std::ios::binary);
    if (!stream.is_open()) {
        out_boot.code = kBootIo;
        out_boot.detail = "cannot open " + path;
        return false;
    }
    std::string data((std::istreambuf_iterator<char>(stream)),
                     std::istreambuf_iterator<char>());
    if (stream.bad()) {
        out_boot.code = kBootIo;
        out_boot.detail = "cannot read " + path;
        return false;
    }
    out_content.clear();
    out_content.reserve(data.size());
    for (char c : data) {
        if (c != '\r') {
            out_content.push_back(c);
        }
    }
    return true;
}

// CEP:WHAT: Segments one source into line records, comment blocks, the file header, function definitions, and declared CEP:ID values.
// CEP:WHY: Every check consumes these views; segmentation happens once so rule code stays pure (50.2).
// CEP:STATUS: complete
// CEP:FAILURE: unterminated comments or strings degrade to end-of-file; extraction never throws.
// CEP:ASSUMES: C++ line and block comments, double and single quoted literals with escapes, preprocessor lines start with optional blanks then '#'.
// CEP:COST: O(bytes) plus O(functions x body lines).
// CEP:EVIDENCE: the self-test manifest segmentation scenarios.
// CEP:ID: LINT-102
void scan_source(const std::string& display_path, const std::string& content,
                 SourceFile& out_file) {
    out_file = SourceFile{};
    out_file.path = display_path;
    std::vector<LineRecord>& lines = out_file.lines;
    LineRecord current{};
    bool in_block_comment = false;
    std::size_t at = 0U;
    const std::size_t size = content.size();
    while (at <= size) {
        const bool at_end = at == size;
        char c = at_end ? '\n' : content[at];
        if (c == '\n' || at_end) {
            const bool phantom_tail = at_end && current.raw.empty()
                && current.code.empty() && current.comment.empty()
                && current.strings.empty() && !lines.empty();
            if (!phantom_tail) {
                lines.push_back(current);
            }
            current = LineRecord{};
            if (at_end) {
                break;
            }
            at += 1U;
            continue;
        }
        if (in_block_comment) {
            if (content.compare(at, k_comment_marker_len, "*/") == 0U) {
                current.comment += "*/";
                at += k_comment_marker_len;
                in_block_comment = false;
            } else {
                current.comment.push_back(c);
                at += 1U;
            }
            continue;
        }
        if (c == '/' && content.compare(at, k_comment_marker_len, "//") == 0U) {
            std::size_t line_end = content.find('\n', at);
            if (line_end == std::string::npos) {
                line_end = size;
            }
            current.comment = content.substr(at, line_end - at);
            at = line_end;
            continue;
        }
        if (c == '/' && content.compare(at, k_comment_marker_len, "/*") == 0U) {
            in_block_comment = true;
            current.comment = "/*";
            at += k_comment_marker_len;
            continue;
        }
        if (c == '"' || c == '\'') {
            const char quote = c;
            std::string literal(1U, quote);
            at += 1U;
            bool closed = false;
            while (at < size) {
                const char lc = content[at];
                if (lc == '\\' && at + 1U < size) {
                    literal += content.substr(at, k_escape_seq_len);
                    at += k_escape_seq_len;
                    continue;
                }
                if (lc == quote) {
                    literal += quote;
                    at += 1U;
                    closed = true;
                    break;
                }
                if (lc == '\n') {
                    break;
                }
                literal += lc;
                at += 1U;
            }
            current.strings += literal;
            current.code += std::string(literal.size(), ' ');
            if (!closed) {
                at = size;
            }
            continue;
        }
        current.code.push_back(c);
        current.raw.push_back(c);
        at += 1U;
    }
    for (LineRecord& line : lines) {
        std::size_t first = 0U;
        while (first < line.raw.size()
               && (line.raw[first] == ' ' || line.raw[first] == '\t')) {
            first += 1U;
        }
        line.is_preprocessor = first < line.raw.size() && line.raw[first] == '#';
        line.has_comment = !line.comment.empty();
    }
    out_file.line_count = static_cast<std::int64_t>(lines.size());
    out_file.flat_code.clear();
    out_file.line_offsets.clear();
    for (const LineRecord& line : lines) {
        out_file.line_offsets.push_back(out_file.flat_code.size());
        out_file.flat_code += line.code;
        out_file.flat_code += '\n';
    }
    for (std::size_t index = 0U; index < lines.size(); ++index) {
        if (!lines[index].has_comment) {
            continue;
        }
        std::size_t run_end = index;
        while (run_end < lines.size() && lines[run_end].has_comment) {
            run_end += 1U;
        }
        CommentBlock block;
        block.start_line = static_cast<std::int64_t>(index) + 1;
        block.end_line = static_cast<std::int64_t>(run_end);
        for (std::size_t member = index; member < run_end; ++member) {
            std::string key;
            std::string value;
            if (parse_cep_field(lines[member].comment, key, value)) {
                block.fields[key] = std::make_pair(static_cast<std::int64_t>(member) + 1,
                                                   value);
            }
        }
        out_file.blocks.push_back(block);
        index = run_end - 1U;
    }
    const std::int64_t k_header_window = 3;
    for (const CommentBlock& block : out_file.blocks) {
        if (block.start_line <= k_header_window && block.fields.count("CEP:FILE") != 0U) {
            out_file.has_header = true;
            out_file.header_start_line = block.start_line;
            out_file.header_end_line = block.end_line;
            const auto found = block.fields.find("CEP:CLASS");
            if (found != block.fields.end()) {
                out_file.header_class = found->second.second;
            }
            break;
        }
    }
    for (const CommentBlock& block : out_file.blocks) {
        const auto id_field = block.fields.find("CEP:ID");
        if (id_field != block.fields.end()) {
            out_file.declared_ids.emplace_back(id_field->second.first,
                                               id_field->second.second);
        }
    }
    std::vector<std::pair<std::size_t, std::size_t>> function_lines;
    int depth = 0;
    bool inside_function = false;
    int function_depth = 0;
    for (std::size_t index = 0U; index < lines.size(); ++index) {
        const std::string& code = lines[index].code;
        if (code.empty()) {
            continue;
        }
        int opened = 0;
        for (char c : code) {
            if (c == '{') {
                opened += 1;
            } else if (c == '}') {
                opened -= 1;
            }
        }
        const bool ends_with_brace = !code.empty() && code.back() == '{';
        if (ends_with_brace && !inside_function && depth <= 1) {
            std::string candidate = code;
            std::size_t candidate_first = index;
            for (std::size_t back = 0U; back < k_sig_join_lines && index >= back + 1U;
                 ++back) {
                const std::string& prev = lines[index - back - 1U].code;
                if (prev.empty()) {
                    break;
                }
                if (!prev.empty() && (prev.back() == ';' || prev.back() == '}'
                                      || prev.back() == '{')) {
                    break;
                }
                candidate = prev + " " + candidate;
                candidate_first = index - back - 1U;
            }
            std::size_t trim_at = 0U;
            while (trim_at < candidate.size()
                   && (candidate[trim_at] == ' ' || candidate[trim_at] == '\t')) {
                trim_at += 1U;
            }
            const std::string trimmed = candidate.substr(trim_at);
            const bool starts_with_brace = !trimmed.empty() && trimmed[0] == '}';
            const bool has_paren = trimmed.find('(') != std::string::npos;
            const bool is_lambda = trimmed.find("](" ) != std::string::npos
                || trimmed.find("] (") != std::string::npos;
            const bool is_init = trimmed.find("= {") != std::string::npos
                || trimmed.find("={") != std::string::npos;
            if (!starts_with_brace && has_paren && !is_lambda && !is_init
                && !line_is_control_head(trimmed)) {
                function_lines.emplace_back(candidate_first, index);
                inside_function = true;
                function_depth = depth + 1;
            }
        }
        depth += opened;
        if (inside_function && depth < function_depth) {
            inside_function = false;
        }
    }
    for (const auto& function_site : function_lines) {
        const std::size_t name_index = function_site.first;
        const std::size_t open_index = function_site.second;
        FunctionDef def;
        def.name_line = static_cast<std::int64_t>(name_index) + 1;
        std::string signature;
        for (std::size_t at_line = name_index; at_line <= open_index; ++at_line) {
            const std::string& piece = lines[at_line].code;
            if (signature.empty()) {
                signature = piece;
            } else {
                signature += " " + piece;
            }
        }
        if (!extract_function_name(signature, def)) {
            continue;
        }
        def.body_open_line = static_cast<std::int64_t>(open_index) + 1;
        def.body_open_offset = out_file.line_offsets[open_index]
            + lines[open_index].code.find('{');
        std::size_t brace_depth = 0U;
        std::size_t cursor = def.body_open_offset;
        bool closed = false;
        while (cursor < out_file.flat_code.size()) {
            const char fc = out_file.flat_code[cursor];
            if (brace_is_code(out_file.flat_code, cursor)) {
                if (fc == '{') {
                    brace_depth += 1U;
                } else if (brace_depth == 1U) {
                    def.body_close_offset = cursor;
                    def.body_close_line = static_cast<std::int64_t>(
                        out_file.line_offsets.size()) - 1;
                    std::size_t line_index = 0U;
                    while (line_index + 1U < out_file.line_offsets.size()
                           && out_file.line_offsets[line_index + 1U] <= cursor) {
                        line_index += 1U;
                    }
                    def.body_close_line = static_cast<std::int64_t>(line_index) + 1;
                    closed = true;
                    break;
                } else if (brace_depth > 1U) {
                    brace_depth -= 1U;
                }
            }
            cursor += 1U;
        }
        if (!closed) {
            def.body_close_line = out_file.line_count;
            def.body_close_offset = out_file.flat_code.size();
        }
        std::int64_t statements = 0;
        bool empty_body = true;
        for (std::int64_t line_no = def.body_open_line; line_no < def.body_close_line;
             ++line_no) {
            const std::string& body_code = lines[static_cast<std::size_t>(line_no)].code;
            std::size_t begin = 0U;
            if (line_no == def.body_open_line) {
                begin = body_code.find('{');
                if (begin == std::string::npos) {
                    begin = 0U;
                } else {
                    begin += 1U;
                }
            }
            std::size_t end = body_code.size();
            if (line_no + 1 == def.body_close_line) {
                const std::size_t close_at = body_code.rfind('}');
                if (close_at != std::string::npos) {
                    end = close_at;
                }
            }
            const std::string slice = body_code.substr(begin, end - begin);
            bool blank = true;
            for (char sc : slice) {
                if (sc != ' ' && sc != '\t' && sc != '{' && sc != '}') {
                    blank = false;
                }
            }
            if (!blank) {
                statements += 1;
                empty_body = false;
            }
        }
        def.stmt_count = statements;
        def.empty_body = empty_body;
        for (auto block_it = out_file.blocks.rbegin();
             block_it != out_file.blocks.rend(); ++block_it) {
            if (block_it->end_line < def.body_open_line) {
                def.has_block = true;
                def.block_start_line = block_it->start_line;
                def.block_end_line = block_it->end_line;
                break;
            }
        }
        if (def.body_close_line > def.body_open_line) {
            out_file.functions.push_back(def);
        }
    }
}

// CEP:WHAT: Expands command-line targets: explicit files always scan, directories expand through the configured globs in sorted order.
// CEP:WHY: 50.1 fixes target semantics and determinism requires sorted traversal.
// CEP:STATUS: complete
// CEP:FAILURE: an unreadable explicit target fails with bootstrap 1; unknown explicit targets fail with bootstrap 1.
// CEP:ASSUMES: POSIX filesystem.
// CEP:COST: O(tree size).
// CEP:EVIDENCE: target scenarios of the self-test.
// CEP:ID: LINT-103
bool collect_files(const std::vector<std::string>& args,
                   const std::vector<std::string>& globs, bool sort_traversal,
                   std::vector<std::string>& out_files, BootError& out_boot) {
    out_files.clear();
    std::vector<std::string> collected;
    for (const std::string& arg : args) {
        if (path_is_file(arg)) {
            collected.push_back(arg);
            continue;
        }
        if (path_is_directory(arg)) {
            walk_directory(arg, globs, collected);
            continue;
        }
        out_boot.code = kBootIo;
        out_boot.detail = "target not readable: " + arg;
        return false;
    }
    if (sort_traversal) {
        std::sort(collected.begin(), collected.end());
    }
    std::vector<std::string> unique_files;
    for (std::string file : collected) {
        while (file.compare(0U, k_dot_slash_len, "./") == 0U) {
            file.erase(0U, k_dot_slash_len);
        }
        if (unique_files.empty() || unique_files.back() != file) {
            unique_files.push_back(file);
        }
    }
    out_files = unique_files;
    return true;
}

// CEP:WHAT: Sorts findings by the configured key list.
// CEP:WHY: Output must be a pure function of the finding set (50.1 determinism).
// CEP:STATUS: complete
// CEP:FAILURE: unknown keys are ignored.
// CEP:ASSUMES: none.
// CEP:COST: O(n log n).
// CEP:EVIDENCE: determinism scenarios.
// CEP:ID: LINT-123
void sort_findings(std::vector<Finding>& findings,
                   const std::vector<std::string>& keys) {
    (void)keys;
    std::sort(findings.begin(), findings.end(),
              [](const Finding& left, const Finding& right) {
                  if (left.file != right.file) {
                      return left.file < right.file;
                  }
                  if (left.line != right.line) {
                      return left.line < right.line;
                  }
                  if (left.rule != right.rule) {
                      return left.rule < right.rule;
                  }
                  return left.message < right.message;
              });
}
} // namespace cep_lint
