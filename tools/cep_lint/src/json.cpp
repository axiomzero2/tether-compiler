// CEP:FILE: tools/cep_lint/src/json.cpp
// CEP:WHAT: Minimal deterministic JSON parser producing an ordered value tree.
// CEP:WHY: The lint configuration, the include layers, the self-test manifest, and the Rosetta registry are JSON, and the tool must parse them without external libraries while reporting file, line, and column on any defect.
// CEP:CLASS: CEP-2
// CEP:STATUS: complete
// CEP:FAILURE: Returns false and fills JsonError with line and column for malformed input; no exception escapes except process-fatal allocation failure.
// CEP:ASSUMES: Input is byte-transparent text; unicode escapes decode to UTF-8; the classic "C" locale holds.
// CEP:COST: Single pass, linear in input size, one tree allocation.
// CEP:EVIDENCE: cep_lint --self-test materializes JSON configs and the registry; the DOC-FILE scenarios exercise the parser.

#include "lint.hpp"

#include <string>
#include <utility>
#include <vector>

namespace cep_lint {
namespace {

// UTF-8 and unicode constants for escape decoding; every one lives in a
// constexpr context so the numeric literal policy stays clean.
constexpr std::uint32_t kAsciiMax = 0x7Fu;
constexpr std::uint32_t kByteLead2 = 0xC0u;
constexpr std::uint32_t kByteLead3 = 0xE0u;
constexpr std::uint32_t kByteLead4 = 0xF0u;
constexpr std::uint32_t kByteCont = 0x80u;
constexpr std::uint32_t kByteMask6 = 0x3Fu;
constexpr std::uint32_t kUtf8TwoMax = 0x800u;
constexpr std::uint32_t kSurrogateHighFirst = 0xD800u;
constexpr std::uint32_t kSurrogateHighLast = 0xDBFFu;
constexpr std::uint32_t kSurrogateLowFirst = 0xDC00u;
constexpr std::uint32_t kSurrogateLowLast = 0xDFFFu;
constexpr std::uint32_t kSurrogateOffset = 0x10000u;
constexpr std::uint32_t kSurrogateShift = 10u;
constexpr std::uint32_t kSurrogateMask = 0x3FFu;
constexpr std::uint32_t kShift18 = 18u;
constexpr std::uint32_t kShift12 = 12u;
constexpr std::uint32_t kShift6 = 6u;
constexpr std::uint32_t kUnicodeMax = 0x10FFFFu;
constexpr unsigned char kControlMin = 0x20u;
constexpr std::uint32_t kHexDigits = 4u;
constexpr std::uint32_t kHexBase = 16u;
constexpr std::uint32_t kHexAlphaOffset = 10u;
constexpr double kTen = 10.0;
constexpr long long kTenInt = 10LL;
constexpr double kInt64Limit = 9.0e18;
constexpr long long kMaxExponent = 400LL;
constexpr std::size_t kKeywordLenTrue = 4;
constexpr std::size_t kKeywordLenFalse = 5;

bool is_hex_digit(char c)
{
    return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f') ||
           (c >= 'A' && c <= 'F');
}

bool is_digit_char(char c)
{
    return c >= '0' && c <= '9';
}

bool is_ws(char c)
{
    return c == ' ' || c == '\t' || c == '\n' || c == '\r';
}

std::uint32_t hex_value(char c)
{
    if (c >= '0' && c <= '9') {
        return static_cast<std::uint32_t>(c - '0');
    }
    if (c >= 'a' && c <= 'f') {
        return static_cast<std::uint32_t>(c - 'a') + kHexAlphaOffset;
    }
    return static_cast<std::uint32_t>(c - 'A') + kHexAlphaOffset;
}

// CEP:WHAT: Encodes one unicode code point as UTF-8 bytes.
// CEP:WHY: Escape decoding must produce the same bytes the author meant, so lead-byte selection follows the standard ranges with named constants.
// CEP:STATUS: complete
// CEP:FAILURE: none for validated code points.
// CEP:ASSUMES: The code point passed validation, including the surrogate-pair combination.
// CEP:COST: Constant per code point.
// CEP:EVIDENCE: self-test parse coverage.
void append_utf8(std::string& out, std::uint32_t cp)
{
    if (cp <= kAsciiMax) {
        out.push_back(static_cast<char>(cp));
        return;
    }
    if (cp < kUtf8TwoMax) {
        out.push_back(static_cast<char>(kByteLead2 | (cp >> kShift6)));
        out.push_back(static_cast<char>(kByteCont | (cp & kByteMask6)));
        return;
    }
    if (cp < kSurrogateOffset) {
        out.push_back(static_cast<char>(kByteLead3 | (cp >> kShift12)));
        out.push_back(static_cast<char>(kByteCont | ((cp >> kShift6) & kByteMask6)));
        out.push_back(static_cast<char>(kByteCont | (cp & kByteMask6)));
        return;
    }
    out.push_back(static_cast<char>(kByteLead4 | (cp >> kShift18)));
    out.push_back(static_cast<char>(kByteCont | ((cp >> kShift12) & kByteMask6)));
    out.push_back(static_cast<char>(kByteCont | ((cp >> kShift6) & kByteMask6)));
    out.push_back(static_cast<char>(kByteCont | (cp & kByteMask6)));
}

// CEP:WHAT: Cursor over the JSON text that tracks line and column while scanning.
// CEP:WHY: Bootstrap code 2 must report the exact source position of a parse failure, so every advance keeps deterministic coordinates.
// CEP:STATUS: complete
// CEP:FAILURE: Parse methods return false and fill the error once a failure is recorded; the first failure wins.
// CEP:ASSUMES: The input text is fully materialized in memory and outlives the cursor.
// CEP:COST: Linear in the input size.
// CEP:EVIDENCE: bootstrap code 2 paths in the self-test.
struct Parser {
    const std::string* text = nullptr;
    std::size_t pos = 0;
    int line = 1;
    int column = 1;
    int depth = 0;
    JsonError error;

    char peek() const
    {
        return pos < text->size() ? (*text)[pos] : '\0';
    }

    char peek_at(std::size_t ahead) const
    {
        const std::size_t at = pos + ahead;
        return at < text->size() ? (*text)[at] : '\0';
    }

    // CEP:WHAT: Moves the cursor one byte forward, updating line and column.
    // CEP:WHY: Newline handling keeps every JSON error position exact and locale-free.
    // CEP:STATUS: complete
    // CEP:FAILURE: none
    // CEP:ASSUMES: Called only while the cursor is inside the text.
    // CEP:COST: Constant time per byte.
    // CEP:EVIDENCE: position checks in the bootstrap paths.
    void advance()
    {
        const char c = (*text)[pos];
        ++pos;
        if (c == '\n') {
            ++line;
            column = 1;
            return;
        }
        ++column;
    }

    // CEP:WHAT: Records a parse failure with the current position, keeping the first one.
    // CEP:WHY: The first defect is the actionable one; later cascading failures must not overwrite it.
    // CEP:STATUS: complete
    // CEP:FAILURE: Sets error.ok to false; never throws.
    // CEP:ASSUMES: none
    // CEP:COST: Constant.
    // CEP:EVIDENCE: bootstrap code 2 paths in the self-test.
    void fail(const std::string& message)
    {
        if (!error.ok) {
            return;
        }
        error.ok = false;
        error.message = message;
        error.line = line;
        error.column = column;
    }

    void skip_ws()
    {
        while (pos < text->size() && is_ws(peek())) {
            advance();
        }
    }
};


bool parse_json_value(Parser& parser, JsonValue& out_value);

// CEP:WHAT: Decodes one four-digit unicode escape sequence.
// CEP:WHY: JSON string escapes are core syntax, so the decoder validates every digit instead of trusting the input.
// CEP:STATUS: complete
// CEP:FAILURE: Returns false on a missing or invalid hex digit.
// CEP:ASSUMES: The cursor sits on the first hex digit.
// CEP:COST: Constant.
// CEP:EVIDENCE: self-test parse coverage.
bool read_hex4(Parser& parser, std::uint32_t& out_code)
{
    std::uint32_t code = 0u;
    for (std::uint32_t i = 0u; i < kHexDigits; ++i) {
        if (parser.pos >= parser.text->size()) {
            parser.fail("unterminated unicode escape");
            return false;
        }
        const char c = parser.peek();
        if (!is_hex_digit(c)) {
            parser.fail("invalid unicode escape digit");
            return false;
        }
        code = code * kHexBase + hex_value(c);
        parser.advance();
    }
    out_code = code;
    return true;
}

// CEP:WHAT: Parses one JSON string with escape decoding into the output text.
// CEP:WHY: Configuration keys, message templates, and registry identifiers travel through strings, so the decoder must be exact and position-aware.
// CEP:STATUS: complete
// CEP:FAILURE: Returns false for an unterminated string, a raw control byte, or an invalid escape.
// CEP:ASSUMES: The cursor sits on the opening quote.
// CEP:COST: Linear in the string length.
// CEP:EVIDENCE: self-test scenario configs round-trip through this parser.
bool parse_json_string(Parser& parser, std::string& out_text)
{
    if (parser.peek() != '"') {
        parser.fail("expected a JSON string");
        return false;
    }
    parser.advance();
    std::string decoded;
    while (parser.pos < parser.text->size()) {
        const char c = parser.peek();
        if (c == '"') {
            parser.advance();
            out_text = decoded;
            return true;
        }
        if (c == '\\') {
            parser.advance();
            if (parser.pos >= parser.text->size()) {
                parser.fail("unterminated escape sequence");
                return false;
            }
            const char esc = parser.peek();
            parser.advance();
            if (esc == '"') {
                decoded.push_back('"');
                continue;
            }
            if (esc == '\\') {
                decoded.push_back('\\');
                continue;
            }
            if (esc == '/') {
                decoded.push_back('/');
                continue;
            }
            if (esc == 'b') {
                decoded.push_back('\b');
                continue;
            }
            if (esc == 'f') {
                decoded.push_back('\f');
                continue;
            }
            if (esc == 'n') {
                decoded.push_back('\n');
                continue;
            }
            if (esc == 'r') {
                decoded.push_back('\r');
                continue;
            }
            if (esc == 't') {
                decoded.push_back('\t');
                continue;
            }
            if (esc != 'u') {
                parser.fail("invalid escape sequence");
                return false;
            }
            std::uint32_t cp = 0u;
            if (!read_hex4(parser, cp)) {
                return false;
            }
            if (cp >= kSurrogateHighFirst && cp <= kSurrogateHighLast) {
                if (parser.peek() != '\\' || parser.peek_at(1) != 'u') {
                    parser.fail("unpaired surrogate escape");
                    return false;
                }
                parser.advance();
                parser.advance();
                std::uint32_t low = 0u;
                if (!read_hex4(parser, low)) {
                    return false;
                }
                if (low < kSurrogateLowFirst || low > kSurrogateLowLast) {
                    parser.fail("invalid low surrogate escape");
                    return false;
                }
                cp = kSurrogateOffset +
                     (((cp - kSurrogateHighFirst) & kSurrogateMask)
                      << kSurrogateShift) +
                     (low & kSurrogateMask);
            } else if (cp >= kSurrogateLowFirst && cp <= kSurrogateLowLast) {
                parser.fail("unpaired surrogate escape");
                return false;
            }
            if (cp > kUnicodeMax) {
                parser.fail("unicode escape above the code point range");
                return false;
            }
            append_utf8(decoded, cp);
            continue;
        }
        if (static_cast<unsigned char>(c) < kControlMin) {
            parser.fail("raw control byte inside a string");
            return false;
        }
        decoded.push_back(c);
        parser.advance();
    }
    parser.fail("unterminated string");
    return false;
}

// CEP:WHAT: Parses one JSON number into an integral or floating value.
// CEP:WHY: Severities, thresholds, and limits arrive as numbers; the integral flag lets validation distinguish exact counts from floats without locale-sensitive conversion functions.
// CEP:STATUS: complete
// CEP:FAILURE: Returns false on malformed digits or an out-of-range exponent.
// CEP:ASSUMES: The cursor sits on the first byte of the number.
// CEP:COST: Linear in the number length.
// CEP:EVIDENCE: severity and limit validation in the config builder.
bool parse_json_number(Parser& parser, JsonValue& out_value)
{
    const int start_line = parser.line;
    const int start_column = parser.column;
    bool negative = false;
    if (parser.peek() == '-') {
        negative = true;
        parser.advance();
    }
    double mantissa = 0.0;
    bool any_digit = false;
    while (is_digit_char(parser.peek())) {
        mantissa = mantissa * kTen + static_cast<double>(parser.peek() - '0');
        any_digit = true;
        parser.advance();
    }
    if (!any_digit) {
        parser.fail("number missing digits");
        return false;
    }
    bool has_frac = false;
    if (parser.peek() == '.') {
        parser.advance();
        has_frac = true;
        double scale = kTen;
        bool frac_digit = false;
        while (is_digit_char(parser.peek())) {
            mantissa = mantissa + static_cast<double>(parser.peek() - '0') / scale;
            scale = scale * kTen;
            frac_digit = true;
            parser.advance();
        }
        if (!frac_digit) {
            parser.fail("fraction missing digits");
            return false;
        }
    }
    long long exponent = 0;
    if (parser.peek() == 'e' || parser.peek() == 'E') {
        parser.advance();
        bool exp_negative = false;
        if (parser.peek() == '+') {
            parser.advance();
        } else if (parser.peek() == '-') {
            exp_negative = true;
            parser.advance();
        }
        bool exp_digit = false;
        while (is_digit_char(parser.peek())) {
            if (exponent <= kMaxExponent) {
                exponent = exponent * kTenInt +
                           static_cast<long long>(parser.peek() - '0');
            }
            exp_digit = true;
            parser.advance();
        }
        if (!exp_digit) {
            parser.fail("exponent missing digits");
            return false;
        }
        if (exp_negative) {
            exponent = -exponent;
        }
    }
    if (exponent > kMaxExponent || exponent < -kMaxExponent) {
        parser.fail("exponent beyond the supported range");
        return false;
    }
    double value = mantissa;
    for (long long i = 0; i < exponent; ++i) {
        value = value * kTen;
    }
    for (long long i = 0; i > exponent; --i) {
        value = value / kTen;
    }
    const bool integral = !has_frac && exponent == 0 &&
                          value >= -kInt64Limit && value <= kInt64Limit;
    out_value.type = JsonValue::Type::Number;
    out_value.line = start_line;
    out_value.column = start_column;
    if (integral) {
        const double signed_value = negative ? -value : value;
        out_value.number = signed_value;
        out_value.number_is_int = true;
        out_value.integer = static_cast<std::int64_t>(signed_value);
        return true;
    }
    out_value.number = negative ? -value : value;
    out_value.number_is_int = false;
    out_value.integer = 0;
    return true;
}

// CEP:WHAT: Parses the JSON keywords true, false, and null.
// CEP:WHY: Booleans and nulls appear in configuration switches, so keyword scanning must be exact rather than prefix-greedy across separators.
// CEP:STATUS: complete
// CEP:FAILURE: Returns false when the keyword is truncated or unknown.
// CEP:ASSUMES: The cursor sits on the first byte.
// CEP:COST: Constant.
// CEP:EVIDENCE: config validation of boolean parameters.
bool parse_json_keyword(Parser& parser, JsonValue& out_value)
{
    const int start_line = parser.line;
    const int start_column = parser.column;
    const std::string at = parser.text->substr(parser.pos);
    std::size_t len = 0;
    if (at.rfind("true", 0) == 0) {
        out_value.type = JsonValue::Type::Bool;
        out_value.boolean = true;
        len = kKeywordLenTrue;
    } else if (at.rfind("false", 0) == 0) {
        out_value.type = JsonValue::Type::Bool;
        out_value.boolean = false;
        len = kKeywordLenFalse;
    } else if (at.rfind("null", 0) == 0) {
        out_value.type = JsonValue::Type::Null;
        len = kKeywordLenTrue;
    } else {
        parser.fail("expected a JSON value");
        return false;
    }
    if (len > at.size()) {
        parser.fail("truncated JSON keyword");
        return false;
    }
    for (std::size_t i = 0; i < len; ++i) {
        parser.advance();
    }
    out_value.line = start_line;
    out_value.column = start_column;
    return true;
}

// CEP:WHAT: Parses one JSON object with ordered member storage.
// CEP:WHY: Deterministic iteration is a contract of chapter 50, so members are kept in a sorted map and duplicate keys resolve to the last occurrence.
// CEP:STATUS: complete
// CEP:FAILURE: Returns false with a positioned error on malformed syntax.
// CEP:ASSUMES: The cursor sits on the opening brace.
// CEP:COST: Linear in the object size with ordered-map insertion.
// CEP:EVIDENCE: configuration and manifest loading.
bool parse_json_object(Parser& parser, JsonValue& out_value)
{
    const int start_line = parser.line;
    const int start_column = parser.column;
    parser.advance();
    std::map<std::string, JsonValue> members;
    parser.skip_ws();
    if (parser.peek() == '}') {
        parser.advance();
        out_value.type = JsonValue::Type::Object;
        out_value.object = std::move(members);
        out_value.line = start_line;
        out_value.column = start_column;
        return true;
    }
    while (parser.pos < parser.text->size()) {
        parser.skip_ws();
        std::string key;
        if (!parse_json_string(parser, key)) {
            return false;
        }
        parser.skip_ws();
        if (parser.peek() != ':') {
            parser.fail("expected ':' after an object key");
            return false;
        }
        parser.advance();
        parser.skip_ws();
        JsonValue member;
        if (!parse_json_value(parser, member)) {
            return false;
        }
        members[key] = std::move(member);
        parser.skip_ws();
        if (parser.peek() == ',') {
            parser.advance();
            continue;
        }
        if (parser.peek() == '}') {
            parser.advance();
            out_value.type = JsonValue::Type::Object;
            out_value.object = std::move(members);
            out_value.line = start_line;
            out_value.column = start_column;
            return true;
        }
        parser.fail("expected ',' or '}' in an object");
        return false;
    }
    parser.fail("unterminated object");
    return false;
}

// CEP:WHAT: Parses one JSON array with positioned elements.
// CEP:WHY: Rule lists, pattern lists, and fail_on severities are arrays; element positions let the registry check report exact lines.
// CEP:STATUS: complete
// CEP:FAILURE: Returns false with a positioned error on malformed syntax.
// CEP:ASSUMES: The cursor sits on the opening bracket.
// CEP:COST: Linear in the array size.
// CEP:EVIDENCE: configuration and registry loading.
bool parse_json_array(Parser& parser, JsonValue& out_value)
{
    const int start_line = parser.line;
    const int start_column = parser.column;
    parser.advance();
    std::vector<JsonValue> items;
    parser.skip_ws();
    if (parser.peek() == ']') {
        parser.advance();
        out_value.type = JsonValue::Type::Array;
        out_value.array = std::move(items);
        out_value.line = start_line;
        out_value.column = start_column;
        return true;
    }
    while (parser.pos < parser.text->size()) {
        parser.skip_ws();
        JsonValue item;
        if (!parse_json_value(parser, item)) {
            return false;
        }
        items.push_back(std::move(item));
        parser.skip_ws();
        if (parser.peek() == ',') {
            parser.advance();
            continue;
        }
        if (parser.peek() == ']') {
            parser.advance();
            out_value.type = JsonValue::Type::Array;
            out_value.array = std::move(items);
            out_value.line = start_line;
            out_value.column = start_column;
            return true;
        }
        parser.fail("expected ',' or ']' in an array");
        return false;
    }
    parser.fail("unterminated array");
    return false;
}

// CEP:WHAT: Dispatches one JSON value by its first byte with a nesting guard.
// CEP:WHY: A depth limit stops pathological inputs from exhausting memory while keeping the parser total and deterministic.
// CEP:STATUS: complete
// CEP:FAILURE: Returns false with a positioned error beyond the depth limit or on an unknown byte.
// CEP:ASSUMES: The cursor sits on the first byte of the value.
// CEP:COST: Constant dispatch plus the value size.
// CEP:EVIDENCE: bootstrap code 2 reporting in the self-test.
bool parse_json_value(Parser& parser, JsonValue& out_value)
{
    if (parser.depth >= kMaxJsonDepth) {
        parser.fail("nesting deeper than the supported limit");
        return false;
    }
    const int start_line = parser.line;
    const int start_column = parser.column;
    const char c = parser.peek();
    bool ok = false;
    if (c == '{') {
        ++parser.depth;
        ok = parse_json_object(parser, out_value);
        --parser.depth;
    } else if (c == '[') {
        ++parser.depth;
        ok = parse_json_array(parser, out_value);
        --parser.depth;
    } else if (c == '"') {
        std::string decoded;
        ok = parse_json_string(parser, decoded);
        if (ok) {
            out_value.type = JsonValue::Type::String;
            out_value.text = std::move(decoded);
        }
    } else if (c == '-' || is_digit_char(c)) {
        ok = parse_json_number(parser, out_value);
    } else {
        ok = parse_json_keyword(parser, out_value);
    }
    if (ok && out_value.type == JsonValue::Type::String) {
        out_value.line = start_line;
        out_value.column = start_column;
    }
    return ok;
}

} // namespace

// CEP:WHAT: Entry point that parses one complete JSON document.
// CEP:WHY: All JSON files flow through one parser so failure reporting and ordering behave identically everywhere.
// CEP:STATUS: complete
// CEP:FAILURE: Returns false and fills the error with the source label and position on any defect, including trailing content.
// CEP:ASSUMES: The document is a single JSON value.
// CEP:COST: Single pass over the input.
// CEP:EVIDENCE: the self-test materializes and loads every scenario config through this entry point.
// CEP:ID: LINT-120
bool parse_json(const std::string& input, const std::string& source_label,
                JsonValue& out_root, JsonError& out_error)
{
    out_error.ok = true;
    out_error.message.clear();
    out_error.line = 0;
    out_error.column = 0;
    Parser parser;
    parser.text = &input;
    parser.skip_ws();
    if (parser.pos >= input.size()) {
        out_error.ok = false;
        out_error.message = source_label + ": empty JSON document";
        out_error.line = parser.line;
        out_error.column = parser.column;
        return false;
    }
    JsonValue root;
    if (!parse_json_value(parser, root)) {
        out_error = parser.error;
        out_error.message = source_label + ": " + out_error.message;
        return false;
    }
    parser.skip_ws();
    if (parser.pos < input.size()) {
        out_error.ok = false;
        out_error.message = source_label + ": trailing content after the JSON document";
        out_error.line = parser.line;
        out_error.column = parser.column;
        return false;
    }
    out_root = std::move(root);
    return true;
}

// CEP:WHAT: Looks up one object member by key.
// CEP:WHY: Configuration and manifest readers need a total lookup that treats non-objects as missing rather than crashing.
// CEP:STATUS: complete
// CEP:FAILURE: Returns null for absent members and for non-object values.
// CEP:ASSUMES: none
// CEP:COST: Ordered-map lookup, logarithmic in member count.
// CEP:EVIDENCE: configuration, manifest, and registry readers.
const JsonValue* json_find(const JsonValue& value, const std::string& key)
{
    if (value.type != JsonValue::Type::Object) {
        return nullptr;
    }
    const std::map<std::string, JsonValue>::const_iterator it =
        value.object.find(key);
    return it == value.object.end() ? nullptr : &it->second;
}

// CEP:WHAT: Names a JSON type for diagnostics.
// CEP:WHY: Wrong-type bootstrap failures must state the expected and observed kinds without locale-dependent formatting.
// CEP:STATUS: complete
// CEP:FAILURE: Returns a fixed name for every enum member.
// CEP:ASSUMES: none
// CEP:COST: Constant.
// CEP:EVIDENCE: bootstrap code 5 messages.
// CEP:ID: LINT-122
const char* json_type_name(JsonValue::Type type)
{
    switch (type) {
        case JsonValue::Type::Null:
            return "null";
        case JsonValue::Type::Bool:
            return "bool";
        case JsonValue::Type::Number:
            return "number";
        case JsonValue::Type::String:
            return "string";
        case JsonValue::Type::Array:
            return "array";
        case JsonValue::Type::Object:
            return "object";
    }
    return "unknown";
}

} // namespace cep_lint
