// CEP:FILE: hot/parser/parser_decls.cpp
// CEP:WHAT: Declaration grammar of the parser: interner vocabulary seeding, text helpers, item dispatch, attributes, visibility, mod/use/type/struct/enum/union/trait/impl/extern forms, functions with effects and contracts, variable declarations, generics, parameters, fields, and variants.
// CEP:WHY: TTH-002 sections 8 through 11 with the TTH-017 amendments define a closed attributed item grammar; keeping every item form in one translation unit leaves the parser core within its line bound.
// CEP:CLASS: CEP-0
// CEP:STATUS: complete
// CEP:FAILURE: each malformed form emits a parse_* diagnostic and yields an explicitly invalid node (type_error / null slot / zero id); arena exhaustion reports driver_capacity_exceeded once; recovery never fabricates valid semantics.
// CEP:ASSUMES: the core constructor reserved the interner; canonical spellings seed ids 1..255 so user identifiers intern at sema::builtin::kFirstUserNameId and above (names.hpp contract).
// CEP:COST: O(tokens) per item; one arena bump per node and per list cell; no heap, no exceptions, no virtual calls.
// CEP:EVIDENCE: tests/unit/parser/parser_test.cpp PAR-001..PAR-010 plus the declaration-shape, attribute, visibility, and contract cases.

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <string_view>

#include "tether/parser/parser.hpp"
#include "tether/sema/names.hpp"

namespace tether::parser {

using namespace tether::ast;
using namespace tether::lexer;
using namespace tether::core;
namespace builtin = tether::sema::builtin;

namespace {

// Parser-local encodings for contract kinds that names.hpp does not name yet;
// requires=1 and ensures=2 come from names.hpp and stay authoritative.
constexpr std::uint32_t k_contract_reads = 3U;
constexpr std::uint32_t k_contract_modifies = 4U;
constexpr std::uint32_t k_contract_decreases = 5U;
constexpr std::uint32_t k_contract_loop_invariant = 6U;
constexpr std::uint32_t k_contract_terminates = 7U;
constexpr std::uint32_t k_contract_ghost = 8U;
constexpr std::uint32_t k_contract_logic = 9U;

struct SeedEntry {
    std::uint32_t id;
    const char* text;
};

// Canonical vocabulary in names.hpp declaration order; ids 130..132 (attributes)
// are intentionally absent because the parser maps attribute text directly to
// those constants. Duplicate spellings collapse to their first id and the slot
// receives a reserved slot, so user text always interns at 256 and above.
constexpr SeedEntry k_seed_entries[] = {
    {builtin::kTypeU8, "u8"}, {builtin::kTypeU16, "u16"}, {builtin::kTypeU32, "u32"},
    {builtin::kTypeU64, "u64"}, {builtin::kTypeUsize, "usize"}, {builtin::kTypeI8, "i8"},
    {builtin::kTypeI16, "i16"}, {builtin::kTypeI32, "i32"}, {builtin::kTypeI64, "i64"},
    {builtin::kTypeIsize, "isize"}, {builtin::kTypeF32, "f32"}, {builtin::kTypeF64, "f64"},
    {builtin::kTypeBool, "bool"}, {builtin::kTypeChar, "char"}, {builtin::kTypeRawPtr, "raw_ptr"},
    {builtin::kTypeSelf, "Self"}, {builtin::kValueSelf, "self"},
    {builtin::kFnDrop, "drop"}, {builtin::kFnCopy, "copy"}, {builtin::kFnMove, "move"},
    {builtin::kFnBorrow, "borrow"}, {builtin::kFnBorrowMut, "borrow_mut"},
    {builtin::kFnEndBorrow, "end_borrow"}, {builtin::kFnReborrow, "reborrow"},
    {builtin::kFnReborrowMut, "reborrow_mut"}, {builtin::kFnPanic, "panic"},
    {builtin::kFnAbort, "abort"}, {builtin::kFnSizeOf, "size_of"},
    {builtin::kFnAlignOf, "align_of"}, {builtin::kFnExposeAddr, "expose_addr"},
    {builtin::kFnFromExposedAddr, "from_exposed_addr"}, {builtin::kFnAsSlice, "as_slice"},
    {builtin::kFnAsFnPtr, "as_fn_ptr"}, {builtin::kFnDynamicRef, "dynamic_ref"},
    {builtin::kMethodFrom, "from"}, {builtin::kMethodTryFrom, "try_from"},
    {builtin::kMethodTruncInto, "trunc_into"}, {builtin::kMethodWrapInto, "wrap_into"},
    {builtin::kMethodSaturateInto, "saturate_into"}, {builtin::kMethodRoundInto, "round_into"},
    {builtin::kArithMethodBase + 0U, "wrapping_add"}, {builtin::kArithMethodBase + 1U, "wrapping_sub"},
    {builtin::kArithMethodBase + 2U, "wrapping_mul"}, {builtin::kArithMethodBase + 3U, "wrapping_div"},
    {builtin::kArithMethodBase + 4U, "wrapping_rem"}, {builtin::kArithMethodBase + 5U, "wrapping_shl"},
    {builtin::kArithMethodBase + 6U, "wrapping_shr"},
    {builtin::kArithMethodBase + 8U, "checked_add"}, {builtin::kArithMethodBase + 9U, "checked_sub"},
    {builtin::kArithMethodBase + 10U, "checked_mul"}, {builtin::kArithMethodBase + 11U, "checked_div"},
    {builtin::kArithMethodBase + 12U, "checked_rem"}, {builtin::kArithMethodBase + 13U, "checked_shl"},
    {builtin::kArithMethodBase + 14U, "checked_shr"},
    {builtin::kArithMethodBase + 16U, "saturating_add"}, {builtin::kArithMethodBase + 17U, "saturating_sub"},
    {builtin::kArithMethodBase + 18U, "saturating_mul"}, {builtin::kArithMethodBase + 19U, "saturating_div"},
    {builtin::kArithMethodBase + 20U, "saturating_rem"}, {builtin::kArithMethodBase + 21U, "saturating_shl"},
    {builtin::kArithMethodBase + 22U, "saturating_shr"},
    {builtin::kArithMethodBase + 24U, "overflowing_add"}, {builtin::kArithMethodBase + 25U, "overflowing_sub"},
    {builtin::kArithMethodBase + 26U, "overflowing_mul"}, {builtin::kArithMethodBase + 27U, "overflowing_div"},
    {builtin::kArithMethodBase + 28U, "overflowing_rem"}, {builtin::kArithMethodBase + 29U, "overflowing_shl"},
    {builtin::kArithMethodBase + 30U, "overflowing_shr"},
    {builtin::kTraitDrop, "Drop"}, {builtin::kTraitAdd, "Add"}, {builtin::kTraitSub, "Sub"},
    {builtin::kTraitMul, "Mul"}, {builtin::kTraitDiv, "Div"}, {builtin::kTraitRem, "Rem"},
    {builtin::kTraitBitAnd, "BitAnd"}, {builtin::kTraitBitOr, "BitOr"}, {builtin::kTraitBitXor, "BitXor"},
    {builtin::kTraitShl, "Shl"}, {builtin::kTraitShr, "Shr"}, {builtin::kTraitNeg, "Neg"},
    {builtin::kTraitNot, "Not"}, {builtin::kTraitEq, "Eq"}, {builtin::kTraitOrd, "Ord"},
    {builtin::kTraitIndex, "Index"}, {builtin::kTraitDeref, "Deref"},
    {builtin::kLifetimeA, "'a"}, {builtin::kLifetimeB, "'b"}, {builtin::kLifetimeC, "'c"},
    {builtin::kLifetimeD, "'d"}, {builtin::kLifetimeE, "'e"}, {builtin::kLifetimeF, "'f"},
    {builtin::kReservedMacro, "macro"}, {builtin::kReservedAsync, "async"},
    {builtin::kReservedAwait, "await"}, {builtin::kReservedPinned, "pinned"},
    {builtin::kReservedTypeof, "typeof"}, {builtin::kReservedVar, "var"},
    {builtin::kReservedIn, "in"}, {builtin::kReservedOut, "out"},
};

struct NameBit {
    std::string_view text;
    std::uint32_t bit;
};

// Closed effect vocabulary (TTH-007-OQ-001) in the names.hpp mask layout:
// io..block occupy bits 0..5, bare unsafe is kEffectBareUnsafeBit (bit 6),
// and authorities occupy bits 8..10. The mask is written into FnDecl and
// consumed by sema, so the names.hpp layout is authoritative here.
constexpr NameBit k_effect_bits[] = {
    {"io", 0x001U}, {"alloc", 0x002U}, {"panic", 0x004U},
    {"atomic", 0x008U}, {"volatile", 0x010U}, {"block", 0x020U},
    {"unsafe", builtin::kEffectBareUnsafeBit}, {"memory", builtin::kEffectAuthorityMemoryBit},
    {"hardware", builtin::kEffectAuthorityHardwareBit}, {"privileged", builtin::kEffectAuthorityPrivilegedBit},
};

constexpr std::uint32_t k_authority_mask_all = builtin::kEffectAuthorityMemoryBit
    | builtin::kEffectAuthorityHardwareBit | builtin::kEffectAuthorityPrivilegedBit;

struct NameId {
    std::string_view text;
    std::uint32_t id;
};

// Closed attribute registry: canonical ids from names.hpp plus the contract
// attribute spellings (TTH-002-OQ-007, TTH-010).
constexpr NameId k_attribute_ids[] = {
    {"repr", builtin::kAttrRepr}, {"copy", builtin::kAttrCopy},
    {"non_exhaustive", builtin::kAttrNonExhaustive},
    {"requires", builtin::kContractRequires}, {"ensures", builtin::kContractEnsures},
    {"loop_invariant", k_contract_loop_invariant}, {"modifies", k_contract_modifies},
    {"decreases", k_contract_decreases}, {"terminates", k_contract_terminates},
    {"ghost", k_contract_ghost}, {"logic", k_contract_logic},
};

auto seed_text_for(std::uint32_t id) noexcept -> const char* {
    for (const SeedEntry& entry : k_seed_entries) {
        if (entry.id == id) {
            return entry.text;
        }
    }
    return nullptr;
}

auto effect_bit_for(std::string_view name) noexcept -> std::uint32_t {
    for (const NameBit& entry : k_effect_bits) {
        if (entry.text == name) {
            return entry.bit;
        }
    }
    return 0U;
}

auto attribute_id_for(std::string_view name) noexcept -> std::uint32_t {
    for (const NameId& entry : k_attribute_ids) {
        if (entry.text == name) {
            return entry.id;
        }
    }
    return 0U;
}

auto is_contract_clause_name(std::string_view name) noexcept -> bool {
    return name == "requires" || name == "ensures" || name == "reads"
        || name == "modifies" || name == "decreases";
}

// CEP:WHAT: Sums the effect bits named by a comma-separated effect list.
// CEP:WHY: The #[effects(...)] attribute and the trailing effects clause must produce the same mask encoding (TTH-002 section 13.4 amendment).
// CEP:STATUS: complete
// CEP:FAILURE: unknown effect names contribute no bits; the trailing-clause parser reports them.
// CEP:ASSUMES: the text is a comma-separated list of effect spellings with optional spaces.
// CEP:COST: O(text bytes).
// CEP:EVIDENCE: #[effects(io)] and #[effects(io, alloc)] cases in the parser tests.
auto effects_mask_from_text(const std::string_view text) noexcept -> std::uint32_t {
    std::uint32_t mask = 0U;
    std::size_t index = 0U;
    while (index < text.size()) {
        while (index < text.size() && (text[index] == ' ' || text[index] == ',')) {
            index += 1U;
        }
        const std::size_t start = index;
        while (index < text.size() && text[index] != ' ' && text[index] != ',') {
            index += 1U;
        }
        mask |= effect_bit_for(text.substr(start, index - start));
    }
    return mask;
}

}

// CEP:WHAT: Maps a lifetime name to its canonical names.hpp id ('a..'f), falling back to the interned id.
// CEP:WHY: Sema recognizes lifetime ids through builtin::is_lifetime_id, so canonical names must map deterministically; external linkage because parse_lifetime (parser_expr.cpp) shares the mapping.
// CEP:STATUS: complete
// CEP:FAILURE: none; non-canonical names keep their interned id.
// CEP:ASSUMES: the view came from a lifetime_quote token over the ASCII identifier alphabet.
// CEP:COST: O(1) text compare per call.
// CEP:EVIDENCE: lifetime-parameter and scope-block cases in the parser tests.
auto canonical_lifetime_id(const std::string_view name, const std::uint32_t text_id) noexcept -> std::uint32_t {
    // Lifetime spellings carry the leading quote so single-letter identifiers
    // never collide with the compiler-vocabulary ids (TTH-002-OQ-002).
    if (name.size() == 2U && name[0U] == '\'' && name[1U] >= 'a' && name[1U] <= 'f') {
        return builtin::kLifetimeA + static_cast<std::uint32_t>(name[1U] - 'a');
    }
    return text_id;
}

// CEP:ID: PARSER-101
// CEP:WHAT: Seeds the canonical compiler vocabulary so every names.hpp constant resolves to its declared id and user text interns at kFirstUserNameId or above.
// CEP:WHY: Sema compares declaration, lifetime, and attribute ids against names.hpp constants, so the parser's own interner must reproduce the pipeline seeding contract exactly. External linkage because the Parser constructor (parser.cpp) calls it.
// CEP:STATUS: complete
// CEP:FAILURE: intern failures surface through later interner exhaustion reporting; each slot receives exactly one entry because a duplicate spelling returns an earlier id and its slot is refilled with an unreachable placeholder.
// CEP:ASSUMES: the interner was reserved with capacity for at least kFirstUserNameId entries before this call.
// CEP:COST: O(kFirstUserNameId * table size) startup scans plus one intern per slot; placeholders use bytes that valid source text can never contain.
// CEP:EVIDENCE: parser_test asserts the first user identifier interns at exactly builtin::kFirstUserNameId and that builtin spellings resolve to their names.hpp ids.
auto parser_seed_vocabulary(Interner& interner, BumpArena& arena) noexcept -> void {
    char buffer[16];
    for (std::uint32_t id = 1U; id < builtin::kFirstUserNameId; ++id) {
        const char* text = seed_text_for(id);
        if (text == nullptr) {
            buffer[0] = static_cast<char>(0x80);
            buffer[1] = static_cast<char>(0x81);
            std::uint32_t value = id;
            std::size_t length = 2U;
            while (value != 0U) {
                buffer[length] = static_cast<char>('0' + (value % 10U));
                value /= 10U;
                length += 1U;
            }
            text = buffer;
        }
        if (interner.intern(text, arena) != id) {
            buffer[0] = static_cast<char>(0x80);
            buffer[1] = static_cast<char>(0x82);
            std::uint32_t value = id;
            std::size_t length = 2U;
            while (value != 0U) {
                buffer[length] = static_cast<char>('0' + (value % 10U));
                value /= 10U;
                length += 1U;
            }
            static_cast<void>(interner.intern(buffer, arena));
        }
    }
}


// CEP:WHAT: Interns the '::'-joined text of two ids, preserving full path spellings in one id.
// CEP:WHY: Paths a::b::c are stored as a single interned spelling because Expr carries one name field.
// CEP:STATUS: complete
// CEP:FAILURE: returns the joined id or a partial id when interning fails (arena exhaustion is reported separately).
// CEP:ASSUMES: each identifier fits k_max_ident_bytes so the 530-byte buffer cannot overflow.
// CEP:COST: one buffer copy plus one interner insertion per join.
// CEP:EVIDENCE: path, use, and visibility tests.
auto Parser::make_joined_id(std::uint32_t left, std::uint32_t right) noexcept -> std::uint32_t {
    const std::string_view a = interner_.view(left);
    const std::string_view b = interner_.view(right);
    char buffer[k_join_buffer_bytes];
    std::size_t total = 0;
    std::memcpy(buffer + total, a.data(), a.size());
    total += a.size();
    buffer[total] = ':';
    buffer[total + 1] = ':';
    total += 2;
    std::memcpy(buffer + total, b.data(), b.size());
    total += b.size();
    return interner_.intern(std::string_view(buffer, total), *arena_);
}

// CEP:WHAT: Interns a prefixed spelling such as the 'dyn Trait' form.
// CEP:WHY: Constructs without a dedicated AST field keep their exact source text in one interned id.
// CEP:STATUS: complete
// CEP:FAILURE: returns the input id when interning fails.
// CEP:ASSUMES: prefix plus identifier fits the 530-byte buffer.
// CEP:COST: one buffer copy plus one interner insertion.
// CEP:EVIDENCE: dyn type cases in the parser tests.
auto Parser::make_prefixed_id(const char* prefix, std::uint32_t id) noexcept -> std::uint32_t {
    const std::string_view text = interner_.view(id);
    char buffer[k_join_buffer_bytes];
    std::size_t total = 0;
    const std::size_t prefix_length = std::strlen(prefix);
    std::memcpy(buffer, prefix, prefix_length);
    total += prefix_length;
    std::memcpy(buffer + total, text.data(), text.size());
    total += text.size();
    return interner_.intern(std::string_view(buffer, total), *arena_);
}


// CEP:ID: PARSER-102
// CEP:WHAT: Parses the `#[name]` / `#[name(args)]` attribute list, maps names to canonical ids, lowers #[derive(Copy)] to the bare kAttrCopy form, and rejects the `@` dialect and unknown names.
// CEP:WHY: Dialect canonicalization C-01 and TTH-002-OQ-007 make the hash form the only attribute syntax and the registry closed at parse time.
// CEP:STATUS: complete
// CEP:FAILURE: an `@` form, unknown name, or malformed bracket emits parse_invalid_attribute and the offending attribute is skipped; well-formed attributes are still collected.
// CEP:ASSUMES: attribute arguments are skipped by bracket/brace/paren depth and preserved as interned raw source slices.
// CEP:COST: O(attribute tokens) with one interner insertion per argument slice.
// CEP:EVIDENCE: PAR-008, @-rejection, repr/derive/non_exhaustive/effects/contract-attribute cases in the parser tests.
auto Parser::parse_attributes() noexcept -> AttributeList {
    NodeListBuilder builder;
    while (current_.kind == TokenKind::hash) {
        const Token hash = current_;
        advance();
        if (!accept(TokenKind::bracket_l)) {
            emit(DiagId::parse_invalid_attribute, hash);
            skip_to_recovery_point();
            break;
        }
        const bool name_ok = current_.kind == TokenKind::identifier
            || current_.kind == TokenKind::keyword_copy
            || current_.kind == TokenKind::keyword_effects;
        if (!name_ok) {
            emit(DiagId::parse_invalid_attribute, current_);
            while (!at_end() && current_.kind != TokenKind::bracket_r && current_.kind != TokenKind::semicolon) {
                advance();
            }
            accept(TokenKind::bracket_r);
            continue;
        }
        // Keyword tokens carry no interned text, so keyword-spelled attribute
        // names are mapped by kind; identifier names come from the interner.
        std::string_view name;
        if (current_.kind == TokenKind::identifier) {
            name = view(current_.text_id);
        } else if (current_.kind == TokenKind::keyword_copy) {
            name = "copy";
        } else {
            name = "effects";
        }
        advance();
        std::uint32_t args_id = 0U;
        bool has_args = false;
        if (current_.kind == TokenKind::paren_l) {
            const Token open = current_;
            advance();
            std::uint32_t end_offset = 0U;
            if (!skip_attribute_args(end_offset)) {
                emit(DiagId::parse_invalid_attribute, open);
                break;
            }
            const std::uint32_t begin_offset = open.range.end.offset;
            if (end_offset > begin_offset && end_offset <= source_.size()) {
                args_id = interner_.intern(source_.substr(begin_offset, end_offset - begin_offset), *arena_);
            }
            has_args = true;
        }
        if (!expect(TokenKind::bracket_r, DiagId::parse_invalid_attribute)) {
            while (!at_end() && current_.kind != TokenKind::bracket_r && current_.kind != TokenKind::semicolon) {
                advance();
            }
            accept(TokenKind::bracket_r);
            continue;
        }
        if (name == "derive") {
            if (has_args && view(args_id) == "Copy") {
                has_args = false;
                args_id = 0U;
            } else {
                emit(DiagId::parse_invalid_attribute, hash);
                continue;
            }
        }
        std::uint32_t name_id = attribute_id_for(name);
        if (name_id == 0U) {
            if (name != "effects") {
                emit(DiagId::parse_invalid_attribute, hash);
                continue;
            }
            name_id = interner_.intern(std::string_view("effects"), *arena_);
        }
        Attribute* attribute = make_node<Attribute>(NodeKind::module, hash.range);
        if (attribute == nullptr) {
            break;
        }
        attribute->name_id = name_id;
        attribute->args_text_id = args_id;
        attribute->has_args = has_args;
        if (!builder.push(*arena_, attribute)) {
            report_capacity();
            break;
        }
    }
    AttributeList list{};
    list.items = builder.finish<Attribute>(*arena_);
    list.count = builder.count();
    if (list.items == nullptr && list.count > 0U) {
        report_capacity();
    }
    return list;
}

// CEP:WHAT: Skips one bracketed attribute argument group and reports the byte offset of its closing parenthesis.
// CEP:WHY: Argument payloads are preserved as raw source text, so scanning must balance nested delimiters without interpreting them.
// CEP:STATUS: complete
// CEP:FAILURE: returns false at end of file with unbalanced delimiters; the caller emits parse_invalid_attribute.
// CEP:ASSUMES: the opening parenthesis was already consumed.
// CEP:COST: O(argument tokens).
// CEP:EVIDENCE: #[repr(packed(1))] and #[effects(io, alloc)] cases.
auto Parser::skip_attribute_args(std::uint32_t& end_offset) noexcept -> bool {
    std::uint32_t depth = 1U;
    while (depth != 0U) {
        if (at_end()) {
            return false;
        }
        if (current_.kind == TokenKind::paren_l || current_.kind == TokenKind::bracket_l
            || current_.kind == TokenKind::brace_l) {
            depth += 1U;
        } else if (current_.kind == TokenKind::paren_r) {
            depth -= 1U;
            if (depth == 0U) {
                end_offset = current_.range.begin.offset;
            }
        } else if (current_.kind == TokenKind::bracket_r || current_.kind == TokenKind::brace_r) {
            depth -= 1U;
        }
        advance();
    }
    return true;
}

// CEP:WHAT: Parses the visibility prefix: pub, pub(crate), pub(super), or pub(in path).
// CEP:WHY: TTH-002-OQ-001 fixes the four visibility forms; the form occupies the low byte of the packed visibility word and the pub(in) path id the upper bits.
// CEP:STATUS: complete
// CEP:FAILURE: a malformed restriction emits parse_expected_token and yields the bare pub form.
// CEP:ASSUMES: the pub keyword is the current token and is consumed here.
// CEP:COST: O(restriction tokens).
// CEP:EVIDENCE: pub(crate), pub(super), and pub(in path) cases in the parser tests.
auto Parser::parse_visibility() noexcept -> std::uint32_t {
    advance();
    if (!accept(TokenKind::paren_l)) {
        return k_visibility_pub;
    }
    std::uint32_t form = k_visibility_pub;
    std::uint32_t path_id = 0U;
    if (current_.kind == TokenKind::identifier && view(current_.text_id) == "crate") {
        form = k_visibility_pub_crate;
        advance();
    } else if (current_.kind == TokenKind::identifier && view(current_.text_id) == "super") {
        form = k_visibility_pub_super;
        advance();
    } else if (current_.kind == TokenKind::keyword_in) {
        form = k_visibility_pub_in;
        path_id = parse_path_id();
    } else {
        emit(DiagId::parse_expected_token, current_);
    }
    expect(TokenKind::paren_r, DiagId::parse_expected_token);
    return form | (path_id << k_visibility_path_shift);
}

// CEP:WHAT: Parses a `a::b::c` path into one joined interned id, with an optional leading `::`.
// CEP:WHY: Use declarations, pub(in path), and reads/modifies footprints share one path form.
// CEP:STATUS: complete
// CEP:FAILURE: a missing identifier emits parse_expected_token and returns zero or the partial path id.
// CEP:ASSUMES: the caller handles path-adjacent constructs such as wildcard imports.
// CEP:COST: one interner insertion per join.
// CEP:EVIDENCE: use-decl and visibility tests.
auto Parser::parse_path_id() noexcept -> std::uint32_t {
    accept(TokenKind::double_colon);
    std::uint32_t id = expect_identifier(DiagId::parse_expected_token);
    while (current_.kind == TokenKind::double_colon && peek().kind == TokenKind::identifier) {
        advance();
        const std::uint32_t segment = expect_identifier(DiagId::parse_expected_token);
        id = make_joined_id(id, segment);
    }
    return id;
}

// CEP:ID: PARSER-103
// CEP:WHAT: Dispatches one attributed, visibility-prefixed item to its declaration parser.
// CEP:WHY: The item keyword is the single decision point of the compilation-unit and mod-body loops.
// CEP:STATUS: complete
// CEP:FAILURE: returns null for a token that cannot start an item without emitting anything; the caller emits parse_expected_token and recovers.
// CEP:ASSUMES: attributes and visibility were consumed by the caller; `unsafe` prefixes are resolved here for fn/trait/impl.
// CEP:COST: O(1) dispatch plus the chosen item's grammar cost.
// CEP:EVIDENCE: every declaration case in the parser tests.
auto Parser::parse_item(AttributeList attributes, std::uint32_t visibility) noexcept -> Node* {
    switch (current_.kind) {
    case TokenKind::keyword_fn:
        return parse_function(current_.range, false, false, false, 0U, attributes, visibility);
    case TokenKind::keyword_struct:
        return parse_struct_decl(attributes, visibility);
    case TokenKind::keyword_enum:
        return parse_enum_decl(attributes, visibility);
    case TokenKind::keyword_union:
        return parse_union_decl(attributes, visibility);
    case TokenKind::keyword_trait:
        return parse_trait_decl(attributes, visibility, false);
    case TokenKind::keyword_impl:
        return parse_impl_decl(attributes, visibility, false);
    case TokenKind::keyword_mod:
        return parse_mod_decl(attributes, visibility);
    case TokenKind::keyword_use:
        return parse_use_decl(attributes, visibility);
    case TokenKind::keyword_type:
        return parse_type_alias(attributes, visibility);
    case TokenKind::keyword_extern: {
        advance();
        std::uint32_t abi_id = 0U;
        if (current_.kind == TokenKind::string_literal) {
            abi_id = current_.text_id;
            advance();
        }
        if (current_.kind == TokenKind::keyword_fn) {
            return parse_function(current_.range, false, true, false, abi_id, attributes, visibility);
        }
        return parse_extern_block(abi_id, attributes);
    }
    case TokenKind::keyword_const: {
        if (peek().kind == TokenKind::keyword_fn) {
            return parse_function(current_.range, false, false, true, 0U, attributes, visibility);
        }
        return parse_var_decl(attributes, true, false);
    }
    case TokenKind::keyword_static:
        return parse_var_decl(attributes, false, true);
    case TokenKind::keyword_unsafe: {
        const Token keyword = current_;
        advance();
        bool is_fn = false;
        bool is_trait = false;
        bool is_impl = false;
        std::uint32_t authorities = 0U;
        if (peek().kind == TokenKind::keyword_fn) {
            is_fn = true;
        } else if (peek().kind == TokenKind::keyword_trait) {
            is_trait = true;
        } else if (peek().kind == TokenKind::keyword_impl) {
            is_impl = true;
        } else if (peek().kind == TokenKind::paren_l) {
            advance();
            const std::uint32_t bit = effect_bit_for(view(expect_identifier(DiagId::parse_expected_token)));
            authorities = bit & k_authority_mask_all;
            expect(TokenKind::paren_r, DiagId::parse_expected_token);
            if (current_.kind == TokenKind::keyword_fn) {
                is_fn = true;
            }
        }
        if (is_fn) {
            Node* fn_node = parse_function(keyword.range, true, false, false, 0U, attributes, visibility);
            if (fn_node != nullptr) {
                static_cast<FnDecl*>(fn_node)->unsafe_authorities_mask = authorities;
            }
            return fn_node;
        }
        if (is_trait) {
            return parse_trait_decl(attributes, visibility, true);
        }
        if (is_impl) {
            return parse_impl_decl(attributes, visibility, true);
        }
        emit(DiagId::parse_expected_token, keyword);
        return nullptr;
    }
    default:
        return nullptr;
    }
}

// CEP:ID: PARSER-104
// CEP:WHAT: Parses a mod declaration body or file reference, including nested attributed items.
// CEP:WHY: Inline modules recurse through the same item grammar as the compilation unit.
// CEP:STATUS: complete
// CEP:FAILURE: a missing brace or semicolon emits parse_missing_block_brace or parse_expected_token; nested items recover at item boundaries.
// CEP:ASSUMES: attributes and visibility were consumed by the caller.
// CEP:COST: O(items) dispatch inside the module body.
// CEP:EVIDENCE: mod-decl cases in the parser tests.
auto Parser::parse_mod_decl(AttributeList attributes, std::uint32_t visibility) noexcept -> Node* {
    const Token keyword = current_;
    advance();
    ModDecl* decl = make_node<ModDecl>(NodeKind::mod_decl, keyword.range);
    if (decl == nullptr) {
        return nullptr;
    }
    decl->name_id = expect_identifier(DiagId::parse_expected_token);
    decl->attributes = attributes;
    decl->visibility = visibility;
    if (accept(TokenKind::semicolon)) {
        decl->is_file_referenced = true;
        return decl;
    }
    if (!accept(TokenKind::brace_l)) {
        emit(DiagId::parse_missing_block_brace, current_);
        return decl;
    }
    NodeListBuilder items;
    while (!at_end() && current_.kind != TokenKind::brace_r) {
        if (arena_exhausted_) {
            break;
        }
        AttributeList inner = parse_attributes();
        std::uint32_t inner_visibility = k_visibility_private;
        if (current_.kind == TokenKind::keyword_pub) {
            inner_visibility = parse_visibility();
        }
        if (current_.kind == TokenKind::at_sign) {
            emit(DiagId::parse_invalid_attribute, current_);
            skip_to_recovery_point();
            continue;
        }
        Node* item = parse_item(inner, inner_visibility);
        if (item != nullptr) {
            if (!items.push(*arena_, item)) {
                report_capacity();
            }
        } else if (!at_end()) {
            emit(DiagId::parse_expected_token, current_);
            skip_to_recovery_point();
        }
    }
    decl->items = items.finish<Node>(*arena_);
    decl->item_count = items.count();
    if (decl->items == nullptr && items.count() > 0U) {
        report_capacity();
    }
    expect(TokenKind::brace_r, DiagId::parse_missing_block_brace);
    return decl;
}

// CEP:ID: PARSER-105
// CEP:WHAT: Parses a use declaration into one joined path id and rejects the reserved wildcard form.
// CEP:WHY: TTH-017 section 16 keeps 0.1 imports flat; `::*` is a reserved construct, not a tree import.
// CEP:STATUS: complete
// CEP:FAILURE: a malformed path emits parse_expected_token, a wildcard emits parse_reserved_construct, and a missing semicolon emits parse_missing_semicolon.
// CEP:ASSUMES: attributes and visibility were consumed by the caller.
// CEP:COST: one interner insertion per path join.
// CEP:EVIDENCE: use-decl and wildcard-rejection cases in the parser tests.
auto Parser::parse_use_decl(AttributeList attributes, std::uint32_t visibility) noexcept -> Node* {
    const Token keyword = current_;
    advance();
    UseDecl* decl = make_node<UseDecl>(NodeKind::use_decl, keyword.range);
    if (decl == nullptr) {
        return nullptr;
    }
    decl->attributes = attributes;
    decl->visibility = visibility;
    decl->path_id = parse_path_id();
    if (current_.kind == TokenKind::double_colon && peek().kind == TokenKind::star) {
        emit(DiagId::parse_reserved_construct, current_);
        advance();
        advance();
    }
    expect(TokenKind::semicolon, DiagId::parse_missing_semicolon);
    return decl;
}

// CEP:WHAT: Parses a type alias declaration with optional generic parameters.
// CEP:WHY: Aliases are nominal-transparent declarations consumed by sema (TTH-003).
// CEP:STATUS: complete
// CEP:FAILURE: a missing `=` emits parse_expected_token and the alias target stays null; a missing semicolon emits parse_missing_semicolon.
// CEP:ASSUMES: attributes and visibility were consumed by the caller.
// CEP:COST: O(alias tokens).
// CEP:EVIDENCE: type-alias case in the parser tests.
auto Parser::parse_type_alias(AttributeList attributes, std::uint32_t visibility) noexcept -> Node* {
    const Token keyword = current_;
    advance();
    TypeAliasDecl* decl = make_node<TypeAliasDecl>(NodeKind::type_alias, keyword.range);
    if (decl == nullptr) {
        return nullptr;
    }
    decl->name_id = expect_identifier(DiagId::parse_expected_token);
    decl->attributes = attributes;
    decl->visibility = visibility;
    std::uint32_t generic_count = 0U;
    decl->generics = parse_generic_params(generic_count);
    decl->generic_count = generic_count;
    if (!accept(TokenKind::assign)) {
        emit(DiagId::parse_expected_token, current_);
        return decl;
    }
    decl->target = parse_type_expr();
    expect(TokenKind::semicolon, DiagId::parse_missing_semicolon);
    return decl;
}

// CEP:ID: PARSER-106
// CEP:WHAT: Parses struct declarations in brace and tuple form, including fields with attributes, visibility, and mutability.
// CEP:WHY: TTH-002 section 9 fixes the two struct forms and the field grammar shared with unions.
// CEP:STATUS: complete
// CEP:FAILURE: a missing name, colon, or type emits the corresponding parse_* diagnostic; a missing body brace emits parse_missing_block_brace.
// CEP:ASSUMES: attributes and visibility were consumed by the caller; field parsing stops at the closing brace.
// CEP:COST: O(fields) with one node per field and one interner id per name.
// CEP:EVIDENCE: struct-decl and tuple-struct cases in the parser tests.
auto Parser::parse_struct_decl(AttributeList attributes, std::uint32_t visibility) noexcept -> Node* {
    const Token keyword = current_;
    advance();
    StructDecl* decl = make_node<StructDecl>(NodeKind::struct_decl, keyword.range);
    if (decl == nullptr) {
        return nullptr;
    }
    decl->name_id = expect_identifier(DiagId::parse_expected_token);
    decl->attributes = attributes;
    decl->visibility = visibility;
    std::uint32_t generic_count = 0U;
    decl->generics = parse_generic_params(generic_count);
    decl->generic_count = generic_count;
    if (current_.kind == TokenKind::paren_l) {
        decl->is_tuple_struct = true;
        advance();
        std::uint32_t field_count = 0U;
        decl->fields = parse_field_list(field_count);
        decl->field_count = field_count;
        expect(TokenKind::paren_r, DiagId::parse_expected_token);
        expect(TokenKind::semicolon, DiagId::parse_missing_semicolon);
        return decl;
    }
    decl->is_tuple_struct = false;
    if (accept(TokenKind::semicolon)) {
        return decl;
    }
    if (!accept(TokenKind::brace_l)) {
        emit(DiagId::parse_missing_block_brace, current_);
        return decl;
    }
    std::uint32_t field_count = 0U;
    decl->fields = parse_field_list(field_count);
    decl->field_count = field_count;
    expect(TokenKind::brace_r, DiagId::parse_missing_block_brace);
    return decl;
}

// CEP:ID: PARSER-107
// CEP:WHAT: Parses enum declarations with payload-bearing variants and optional explicit discriminants.
// CEP:WHY: Variant tables drive match exhaustiveness (TTH-016), so payloads and discriminants must survive parsing intact.
// CEP:STATUS: complete
// CEP:FAILURE: a malformed variant emits parse_expected_token and keeps the partially filled variant; a missing brace emits parse_missing_block_brace.
// CEP:ASSUMES: discriminants are non-negative integer literals in 0.1.
// CEP:COST: O(variants + payload types).
// CEP:EVIDENCE: enum-decl case in the parser tests.
auto Parser::parse_enum_decl(AttributeList attributes, std::uint32_t visibility) noexcept -> Node* {
    const Token keyword = current_;
    advance();
    EnumDecl* decl = make_node<EnumDecl>(NodeKind::enum_decl, keyword.range);
    if (decl == nullptr) {
        return nullptr;
    }
    decl->name_id = expect_identifier(DiagId::parse_expected_token);
    decl->attributes = attributes;
    decl->visibility = visibility;
    std::uint32_t generic_count = 0U;
    decl->generics = parse_generic_params(generic_count);
    decl->generic_count = generic_count;
    if (!accept(TokenKind::brace_l)) {
        emit(DiagId::parse_missing_block_brace, current_);
        return decl;
    }
    NodeListBuilder variants;
    while (!at_end() && current_.kind != TokenKind::brace_r) {
        EnumVariant* variant = make_node<EnumVariant>(NodeKind::enum_variant, current_.range);
        if (variant == nullptr) {
            break;
        }
        variant->name_id = expect_identifier(DiagId::parse_expected_token);
        if (accept(TokenKind::paren_l)) {
            NodeListBuilder payloads;
            while (!at_end() && current_.kind != TokenKind::paren_r) {
                TypeExpr* payload = parse_type_expr();
                if (payload == nullptr || !payloads.push(*arena_, payload)) {
                    report_capacity();
                    break;
                }
                if (!accept(TokenKind::comma)) {
                    break;
                }
            }
            variant->payload_types = payloads.finish<TypeExpr>(*arena_);
            variant->payload_count = payloads.count();
            if (variant->payload_types == nullptr && payloads.count() > 0U) {
                report_capacity();
            }
            expect(TokenKind::paren_r, DiagId::parse_expected_token);
        }
        if (accept(TokenKind::assign)) {
            Expr* discriminant = parse_expression(k_prec_lowest, false);
            if (discriminant != nullptr && discriminant->kind == NodeKind::expr_literal
                && discriminant->literal_kind != 0U) {
                variant->discriminant = discriminant->integer_value;
                variant->discriminant_explicit = true;
            }
        }
        if (!variants.push(*arena_, variant)) {
            report_capacity();
            break;
        }
        if (!accept(TokenKind::comma)) {
            break;
        }
    }
    decl->variants = variants.finish<EnumVariant>(*arena_);
    decl->variant_count = variants.count();
    if (decl->variants == nullptr && variants.count() > 0U) {
        report_capacity();
    }
    expect(TokenKind::brace_r, DiagId::parse_missing_block_brace);
    return decl;
}

// CEP:WHAT: Parses union declarations over the shared field grammar.
// CEP:WHY: Unions are untagged layout declarations; sema validates field-level constraints (TTH-003).
// CEP:STATUS: complete
// CEP:FAILURE: a missing brace or field component emits the corresponding parse_* diagnostic.
// CEP:ASSUMES: attributes and visibility were consumed by the caller.
// CEP:COST: O(fields).
// CEP:EVIDENCE: union-decl case in the parser tests.
auto Parser::parse_union_decl(AttributeList attributes, std::uint32_t visibility) noexcept -> Node* {
    const Token keyword = current_;
    advance();
    UnionDecl* decl = make_node<UnionDecl>(NodeKind::union_decl, keyword.range);
    if (decl == nullptr) {
        return nullptr;
    }
    decl->name_id = expect_identifier(DiagId::parse_expected_token);
    decl->attributes = attributes;
    decl->visibility = visibility;
    if (!accept(TokenKind::brace_l)) {
        emit(DiagId::parse_missing_block_brace, current_);
        return decl;
    }
    std::uint32_t field_count = 0U;
    decl->fields = parse_field_list(field_count);
    decl->field_count = field_count;
    expect(TokenKind::brace_r, DiagId::parse_missing_block_brace);
    return decl;
}

// CEP:WHAT: Parses trait declarations with optional supertraits and method members.
// CEP:WHY: Trait methods share the function grammar and may omit bodies (prototypes).
// CEP:STATUS: complete
// CEP:FAILURE: a missing brace emits parse_missing_block_brace; malformed methods recover at the next fn keyword.
// CEP:ASSUMES: attributes and visibility were consumed by the caller; is_unsafe came from the unsafe prefix.
// CEP:COST: O(methods).
// CEP:EVIDENCE: trait-decl case in the parser tests.
auto Parser::parse_trait_decl(AttributeList attributes, std::uint32_t visibility, bool is_unsafe) noexcept -> Node* {
    const Token keyword = current_;
    advance();
    TraitDecl* decl = make_node<TraitDecl>(NodeKind::trait_decl, keyword.range);
    if (decl == nullptr) {
        return nullptr;
    }
    decl->name_id = expect_identifier(DiagId::parse_expected_token);
    decl->attributes = attributes;
    decl->visibility = visibility;
    decl->is_unsafe = is_unsafe;
    std::uint32_t generic_count = 0U;
    decl->generics = parse_generic_params(generic_count);
    decl->generic_count = generic_count;
    if (accept(TokenKind::colon)) {
        NodeListBuilder supertraits;
        while (!at_end() && current_.kind != TokenKind::brace_l) {
            TypeExpr* supertrait = parse_type_expr();
            if (supertrait == nullptr || !supertraits.push(*arena_, supertrait)) {
                report_capacity();
                break;
            }
            if (!accept(TokenKind::plus)) {
                break;
            }
        }
        decl->supertraits = supertraits.finish<TypeExpr>(*arena_);
        decl->supertrait_count = supertraits.count();
        if (decl->supertraits == nullptr && supertraits.count() > 0U) {
            report_capacity();
        }
    }
    if (!accept(TokenKind::brace_l)) {
        emit(DiagId::parse_missing_block_brace, current_);
        return decl;
    }
    std::uint32_t method_count = 0U;
    decl->methods = parse_fn_members(method_count);
    decl->method_count = method_count;
    expect(TokenKind::brace_r, DiagId::parse_missing_block_brace);
    return decl;
}

// CEP:WHAT: Parses impl declarations for inherent and trait impls, with generics, where clauses, and methods.
// CEP:WHY: TTH-002 section 11 fixes both impl forms; trait impls carry the trait name separately from the target type.
// CEP:STATUS: complete
// CEP:FAILURE: a missing type emits a type_error slot; a missing brace emits parse_missing_block_brace.
// CEP:ASSUMES: attributes and visibility were consumed by the caller; is_unsafe came from the unsafe prefix.
// CEP:COST: O(methods + where predicates).
// CEP:EVIDENCE: impl-decl cases in the parser tests.
auto Parser::parse_impl_decl(AttributeList attributes, std::uint32_t visibility, bool is_unsafe) noexcept -> Node* {
    const Token keyword = current_;
    advance();
    ImplDecl* decl = make_node<ImplDecl>(NodeKind::impl_decl, keyword.range);
    if (decl == nullptr) {
        return nullptr;
    }
    decl->attributes = attributes;
    decl->visibility = visibility;
    decl->is_unsafe = is_unsafe;
    std::uint32_t generic_count = 0U;
    decl->generics = parse_generic_params(generic_count);
    decl->generic_count = generic_count;
    TypeExpr* first_type = parse_type_expr();
    if (accept(TokenKind::keyword_for)) {
        decl->has_trait = true;
        decl->trait_name_id = first_type != nullptr ? first_type->name_id : 0U;
        decl->target_type = parse_type_expr();
    } else {
        decl->target_type = first_type;
    }
    if (accept(TokenKind::keyword_where)) {
        NodeListBuilder predicates;
        while (!at_end() && current_.kind != TokenKind::brace_l) {
            TypeExpr* predicate = parse_type_expr();
            if (predicate != nullptr && accept(TokenKind::colon)) {
                NodeListBuilder bounds;
                while (!at_end() && current_.kind != TokenKind::comma && current_.kind != TokenKind::brace_l) {
                    TypeExpr* bound = parse_type_expr();
                    if (bound == nullptr || !bounds.push(*arena_, bound)) {
                        report_capacity();
                        break;
                    }
                    if (!accept(TokenKind::plus)) {
                        break;
                    }
                }
                predicate->args = bounds.finish<TypeExpr>(*arena_);
                predicate->arg_count = bounds.count();
                if (predicate->args == nullptr && bounds.count() > 0U) {
                    report_capacity();
                }
            }
            if (predicate == nullptr || !predicates.push(*arena_, predicate)) {
                report_capacity();
                break;
            }
            if (!accept(TokenKind::comma)) {
                break;
            }
        }
        decl->where_clauses = predicates.finish<TypeExpr>(*arena_);
        decl->where_count = predicates.count();
        if (decl->where_clauses == nullptr && predicates.count() > 0U) {
            report_capacity();
        }
    }
    if (!accept(TokenKind::brace_l)) {
        emit(DiagId::parse_missing_block_brace, current_);
        return decl;
    }
    std::uint32_t method_count = 0U;
    decl->methods = parse_fn_members(method_count);
    decl->method_count = method_count;
    expect(TokenKind::brace_r, DiagId::parse_missing_block_brace);
    return decl;
}

// CEP:ID: PARSER-108
// CEP:WHAT: Parses an extern block into a container of external function declarations with their ABI string.
// CEP:WHY: TTH-002 section 13.8 fixes `extern "abi" { fn ...; }`; there is no dedicated extern-block AST node, so the block is a mod_decl container whose name id is the interned ABI text. The extern keyword and ABI string are consumed by parse_item.
// CEP:STATUS: complete
// CEP:FAILURE: a missing ABI string emits parse_expected_token; missing function semicolons emit parse_missing_fn_body; a missing brace emits parse_missing_block_brace.
// CEP:ASSUMES: the caller consumed the extern keyword and optional ABI string; attributes on the block were consumed by the caller.
// CEP:COST: O(external functions).
// CEP:EVIDENCE: extern-block case in the parser tests.
auto Parser::parse_extern_block(std::uint32_t abi_id, AttributeList attributes) noexcept -> Node* {
    if (abi_id == 0U) {
        emit(DiagId::parse_expected_token, current_);
    }
    ModDecl* block = make_node<ModDecl>(NodeKind::mod_decl, current_.range);
    if (block == nullptr) {
        return nullptr;
    }
    block->name_id = abi_id;
    block->attributes = attributes;
    if (!accept(TokenKind::brace_l)) {
        emit(DiagId::parse_missing_block_brace, current_);
        return block;
    }
    NodeListBuilder functions;
    while (!at_end() && current_.kind != TokenKind::brace_r) {
        if (current_.kind != TokenKind::keyword_fn) {
            emit(DiagId::parse_expected_token, current_);
            skip_to_recovery_point();
            continue;
        }
        AttributeList fn_attributes = parse_attributes();
        Node* fn_node = parse_function(current_.range, false, true, false, abi_id, fn_attributes,
                                       k_visibility_private);
        if (fn_node == nullptr || !functions.push(*arena_, fn_node)) {
            report_capacity();
            break;
        }
    }
    block->items = functions.finish<Node>(*arena_);
    block->item_count = functions.count();
    if (block->items == nullptr && functions.count() > 0U) {
        report_capacity();
    }
    expect(TokenKind::brace_r, DiagId::parse_missing_block_brace);
    return block;
}

// CEP:ID: PARSER-109
// CEP:WHAT: Parses one full function declaration: name, generics, parameters, return type, effects clause or #[effects(...)] attribute, contracts, and body or prototype.
// CEP:WHY: TTH-002 section 13.4 makes the effects clause mandatory (PAR-003) and the attribute form an accepted normalization into FnDecl::effects_mask.
// CEP:STATUS: complete
// CEP:FAILURE: a missing arrow emits parse_missing_return_type, a missing effects clause emits parse_missing_effects, a missing body brace emits parse_missing_fn_body; each failure leaves an explicitly null or error slot.
// CEP:ASSUMES: the fn keyword is current; unsafe/const/extern flags and the ABI id arrive from the caller; attribute-supplied effects merge into the mask.
// CEP:COST: O(signature + body) with one node per param, generic, and contract.
// CEP:EVIDENCE: PAR-002, PAR-003, full-signature, extern, and #[effects(...)] cases in the parser tests.
auto Parser::parse_function(SourceRange keyword_range, bool is_unsafe, bool is_extern,
                            bool is_const, std::uint32_t abi_id,
                            AttributeList attributes, std::uint32_t visibility) noexcept -> Node* {
    advance();
    FnDecl* decl = make_node<FnDecl>(NodeKind::function_decl, keyword_range);
    if (decl == nullptr) {
        return nullptr;
    }
    decl->name_id = expect_identifier(DiagId::parse_expected_token);
    decl->attributes = attributes;
    decl->visibility = visibility;
    decl->is_unsafe = is_unsafe;
    decl->is_extern = is_extern;
    decl->is_const = is_const;
    decl->extern_abi_id = abi_id;
    std::uint32_t generic_count = 0U;
    decl->generics = parse_generic_params(generic_count);
    decl->generic_count = generic_count;
    std::uint32_t param_count = 0U;
    decl->params = parse_param_list(param_count);
    decl->param_count = param_count;
    if (!accept(TokenKind::arrow)) {
        emit(DiagId::parse_missing_return_type, current_);
    } else {
        decl->return_type = parse_type_expr();
    }
    std::uint32_t mask = 0U;
    for (std::uint32_t index = 0U; index < attributes.count; ++index) {
        const Attribute* attribute = attributes.items[index];
        if (attribute != nullptr && attribute->has_args && view(attribute->name_id) == "effects") {
            mask |= effects_mask_from_text(view(attribute->args_text_id));
        }
    }
    if (current_.kind == TokenKind::keyword_effects) {
        mask |= parse_effects_clause();
    } else if (mask == 0U) {
        emit(DiagId::parse_missing_effects, current_);
    }
    decl->effects_mask = mask;
    std::uint32_t contract_count = 0U;
    decl->contracts = parse_contract_clauses(contract_count);
    decl->contract_count = contract_count;
    if (current_.kind == TokenKind::brace_l) {
        // parse_block consumes the opening brace itself; consuming it here as well
        // would make the block parser read the closing brace as its opener.
        decl->body = parse_block();
    } else if (accept(TokenKind::semicolon)) {
        decl->body = nullptr;
    } else {
        emit(DiagId::parse_missing_fn_body, current_);
    }
    return decl;
}

// CEP:WHAT: Parses the fn member list shared by traits and impls, tolerating prototype methods.
// CEP:WHY: Trait and impl bodies contain only functions in 0.1, so one loop serves both.
// CEP:STATUS: complete
// CEP:FAILURE: a non-fn token emits parse_expected_token and recovery skips to the closing brace.
// CEP:ASSUMES: the caller consumed the opening brace.
// CEP:COST: O(methods).
// CEP:EVIDENCE: trait-decl and impl-decl cases.
auto Parser::parse_fn_members(std::uint32_t& count) noexcept -> FnDecl** {
    NodeListBuilder builder;
    while (!at_end() && current_.kind != TokenKind::brace_r) {
        if (current_.kind != TokenKind::keyword_fn) {
            emit(DiagId::parse_expected_token, current_);
            skip_to_recovery_point();
            continue;
        }
        AttributeList attributes = parse_attributes();
        Node* method = parse_function(current_.range, false, false, false, 0U, attributes,
                                      k_visibility_private);
        if (method == nullptr || !builder.push(*arena_, method)) {
            report_capacity();
            break;
        }
    }
    count = builder.count();
    FnDecl** methods = builder.finish<FnDecl>(*arena_);
    if (methods == nullptr && count > 0U) {
        report_capacity();
    }
    return methods;
}

// CEP:ID: PARSER-110
// CEP:WHAT: Parses let, stack let, const, and static declarations with pattern or plain bindings, mandatory type annotations, and initializers.
// CEP:WHY: Tether has no inference (TTH-003), so a missing `: Type` is the PAR-001 conformance case; `stack let` records stack storage through the static flag.
// CEP:STATUS: complete
// CEP:FAILURE: a missing annotation emits parse_missing_type_annotation and a type_error slot; a missing semicolon emits parse_missing_semicolon; const/static without an initializer emit parse_expected_token.
// CEP:ASSUMES: the let/const/static keyword is current and consumed here; statement attributes arrive from the caller.
// CEP:COST: O(declaration tokens) plus the initializer expression.
// CEP:EVIDENCE: PAR-001, stack-let, const, static, and pattern-binding cases in the parser tests.
auto Parser::parse_var_decl(AttributeList attributes, bool is_const, bool is_static) noexcept -> Node* {
    const Token keyword = current_;
    advance();
    const NodeKind kind = is_const ? NodeKind::const_decl
        : (is_static ? NodeKind::static_decl : NodeKind::let_stmt);
    VarDecl* decl = make_node<VarDecl>(kind, keyword.range);
    if (decl == nullptr) {
        return nullptr;
    }
    decl->attributes = attributes;
    decl->is_const = is_const;
    decl->is_static = is_static;
    if (accept(TokenKind::keyword_mut)) {
        decl->is_mut = true;
    }
    if (current_.kind == TokenKind::keyword_underscore) {
        decl->is_let_underscore = true;
        advance();
    } else if (current_.kind == TokenKind::identifier && peek().kind != TokenKind::at_sign
               && peek().kind != TokenKind::paren_l && peek().kind != TokenKind::brace_l) {
        decl->name_id = current_.text_id;
        advance();
    } else {
        decl->pattern = parse_pattern();
    }
    if (!accept(TokenKind::colon)) {
        emit(DiagId::parse_missing_type_annotation, current_);
        decl->declared_type = make_error_type();
    } else {
        decl->declared_type = parse_type_expr();
    }
    if (accept(TokenKind::assign)) {
        decl->initializer = parse_expression(k_prec_lowest, true);
    } else if (is_const || is_static) {
        emit(DiagId::parse_expected_token, current_);
    }
    expect(TokenKind::semicolon, DiagId::parse_missing_semicolon);
    return decl;
}

// CEP:ID: PARSER-111
// CEP:WHAT: Parses the generic parameter list: type parameters with `+`-separated bounds, lifetime parameters, and const parameters.
// CEP:WHY: TTH-002 section 13.5 fixes the three parameter kinds; lifetime ids must land on the canonical names.hpp lifetime range for sema.
// CEP:STATUS: complete
// CEP:FAILURE: a malformed parameter emits parse_invalid_generic_argument and recovers at a comma or closing angle; nested `>>` is split by expect_gt.
// CEP:ASSUMES: the caller consumed nothing; the list is optional and returns null when absent.
// CEP:COST: O(generic parameters + bounds).
// CEP:EVIDENCE: generic-parameter cases in the parser tests.
auto Parser::parse_generic_params(std::uint32_t& count) noexcept -> GenericParam** {
    count = 0U;
    if (current_.kind != TokenKind::lt) {
        return nullptr;
    }
    advance();
    NodeListBuilder builder;
    while (!at_end() && current_.kind != TokenKind::gt && current_.kind != TokenKind::shift_right) {
        GenericParam* param = make_node<GenericParam>(NodeKind::module, current_.range);
        if (param == nullptr) {
            break;
        }
        if (current_.kind == TokenKind::lifetime_quote) {
            param->name_id = canonical_lifetime_id(view(current_.text_id), current_.text_id);
            advance();
        } else if (current_.kind == TokenKind::keyword_const) {
            param->is_const = true;
            advance();
            param->name_id = expect_identifier(DiagId::parse_invalid_generic_argument);
            if (expect(TokenKind::colon, DiagId::parse_invalid_generic_argument)) {
                param->const_type = parse_type_expr();
            }
        } else {
            param->name_id = expect_identifier(DiagId::parse_invalid_generic_argument);
            if (accept(TokenKind::colon)) {
                NodeListBuilder bounds;
                while (!at_end() && current_.kind != TokenKind::comma
                       && current_.kind != TokenKind::gt && current_.kind != TokenKind::shift_right) {
                    TypeExpr* bound = parse_type_expr();
                    if (bound == nullptr || !bounds.push(*arena_, bound)) {
                        report_capacity();
                        break;
                    }
                    if (!accept(TokenKind::plus)) {
                        break;
                    }
                }
                param->bounds = bounds.finish<TypeExpr>(*arena_);
                param->bound_count = bounds.count();
                if (param->bounds == nullptr && bounds.count() > 0U) {
                    report_capacity();
                }
            }
        }
        if (!builder.push(*arena_, param)) {
            report_capacity();
            break;
        }
        if (!accept(TokenKind::comma)) {
            break;
        }
    }
    if (!expect_gt()) {
        while (!at_end() && current_.kind != TokenKind::gt) {
            advance();
        }
        accept(TokenKind::gt);
    }
    count = builder.count();
    GenericParam** generics = builder.finish<GenericParam>(*arena_);
    if (generics == nullptr && count > 0U) {
        report_capacity();
    }
    return generics;
}

// CEP:WHAT: Maps a lifetime name to its canonical names.hpp id ('a..'f), falling back to the interned id.
// CEP:WHY: Sema recognizes lifetime ids through builtin::is_lifetime_id, so canonical names must map deterministically.
// CEP:STATUS: complete
// CEP:FAILURE: none; non-canonical names keep their interned id.
// CEP:ASSUMES: the id came from a lifetime_quote token over the ASCII identifier alphabet.
// CEP:COST: O(1) text compare per call.
// CEP:EVIDENCE: lifetime-parameter cases in the parser tests.

// CEP:ID: PARSER-112
// CEP:WHAT: Parses the parameter list of a function declaration, including bare, shared, and mutable self receivers.
// CEP:WHY: TTH-002 section 13.4 fixes `identifier : type` parameters; receiver encodings ride Param::self_kind for sema.
// CEP:STATUS: complete
// CEP:FAILURE: a missing name or annotation emits parse_expected_token or parse_missing_type_annotation with a type_error slot; the list recovers at commas.
// CEP:ASSUMES: the opening parenthesis is current and consumed here.
// CEP:COST: O(parameters).
// CEP:EVIDENCE: parameter-list and self-receiver cases in the parser tests.
auto Parser::parse_param_list(std::uint32_t& count) noexcept -> Param** {
    count = 0U;
    if (!expect(TokenKind::paren_l, DiagId::parse_expected_token)) {
        return nullptr;
    }
    if (accept(TokenKind::paren_r)) {
        return nullptr;
    }
    NodeListBuilder builder;
    while (!at_end()) {
        Param* param = make_node<Param>(NodeKind::param, current_.range);
        if (param == nullptr) {
            break;
        }
        if (accept(TokenKind::amp)) {
            const bool mutable_receiver = accept(TokenKind::keyword_mut);
            if (expect(TokenKind::keyword_self, DiagId::parse_expected_token)) {
                param->is_self = true;
                param->self_kind = mutable_receiver ? k_self_kind_mutable : k_self_kind_shared;
            }
        } else if (accept(TokenKind::keyword_self)) {
            param->is_self = true;
            param->self_kind = k_self_kind_bare;
        } else {
            if (accept(TokenKind::keyword_mut)) {
                param->is_mut = true;
            }
            param->name_id = expect_identifier(DiagId::parse_expected_token);
            if (!accept(TokenKind::colon)) {
                emit(DiagId::parse_missing_type_annotation, current_);
                param->type = make_error_type();
            } else {
                param->type = parse_type_expr();
            }
        }
        if (!builder.push(*arena_, param)) {
            report_capacity();
            break;
        }
        if (!accept(TokenKind::comma)) {
            break;
        }
    }
    expect(TokenKind::paren_r, DiagId::parse_expected_token);
    count = builder.count();
    Param** params = builder.finish<Param>(*arena_);
    if (params == nullptr && count > 0U) {
        report_capacity();
    }
    return params;
}

// CEP:ID: PARSER-113
// CEP:WHAT: Parses the trailing `effects { ... }` clause into the closed effect-bit mask.
// CEP:WHY: TTH-007-OQ-001 closes the effect vocabulary; unknown names are reported rather than masked in.
// CEP:STATUS: complete
// CEP:FAILURE: a missing keyword, brace, or known effect name emits parse_expected_token; the mask keeps the recognized bits.
// CEP:ASSUMES: the caller checked for the effects keyword; the keyword is consumed here.
// CEP:COST: O(effect names).
// CEP:EVIDENCE: PAR-003 and effects-clause cases in the parser tests.
auto Parser::parse_effects_clause() noexcept -> std::uint32_t {
    advance();
    if (!expect(TokenKind::brace_l, DiagId::parse_expected_token)) {
        return 0U;
    }
    std::uint32_t mask = 0U;
    while (!at_end() && current_.kind != TokenKind::brace_r) {
        const std::uint32_t bit = current_.kind == TokenKind::identifier
            ? effect_bit_for(view(current_.text_id)) : 0U;
        if (bit == 0U) {
            emit(DiagId::parse_expected_token, current_);
        }
        mask |= bit;
        advance();
        if (!accept(TokenKind::comma)) {
            break;
        }
    }
    expect(TokenKind::brace_r, DiagId::parse_expected_token);
    return mask;
}

// CEP:ID: PARSER-114
// CEP:WHAT: Parses trailing contract clauses: requires/ensures/decreases expressions and reads/modifies footprint lists.
// CEP:WHY: TTH-002 section 13.4 and TTH-010 fix the clause forms; clause payload text is preserved as interned slices for proof tooling.
// CEP:STATUS: complete
// CEP:FAILURE: a missing expression or semicolon emits parse_expected_token or parse_missing_semicolon; unrecognized identifiers end the clause list without consuming.
// CEP:ASSUMES: clauses follow the effects clause; kind ids 1 and 2 come from names.hpp and 3..5 are parser-local encodings.
// CEP:COST: O(clauses + payload expressions).
// CEP:EVIDENCE: full-contract fn case in the parser tests.
auto Parser::parse_contract_clauses(std::uint32_t& count) noexcept -> ContractClause** {
    count = 0U;
    NodeListBuilder builder;
    while (current_.kind == TokenKind::identifier) {
        const std::string_view name = view(current_.text_id);
        if (!is_contract_clause_name(name)) {
            break;
        }
        const Token keyword = current_;
        advance();
        ContractClause* clause = make_node<ContractClause>(NodeKind::module, keyword.range);
        if (clause == nullptr) {
            break;
        }
        clause->kind_id = name == "requires" ? builtin::kContractRequires
            : name == "ensures" ? builtin::kContractEnsures
            : name == "reads" ? k_contract_reads
            : name == "modifies" ? k_contract_modifies : k_contract_decreases;
        if (clause->kind_id == k_contract_reads || clause->kind_id == k_contract_modifies) {
            const Token open = current_;
            if (expect(TokenKind::brace_l, DiagId::parse_expected_token)) {
                const std::uint32_t begin = current_.range.begin.offset;
                while (!at_end() && current_.kind != TokenKind::brace_r) {
                    advance();
                }
                const std::uint32_t end = current_.range.begin.offset;
                if (end > begin && end <= source_.size()) {
                    clause->text_id = interner_.intern(source_.substr(begin, end - begin), *arena_);
                }
                expect(TokenKind::brace_r, DiagId::parse_expected_token);
                static_cast<void>(open);
            }
        } else {
            const std::uint32_t begin = current_.range.begin.offset;
            static_cast<void>(parse_expression(k_prec_lowest, false));
            const std::uint32_t end = current_.range.begin.offset;
            if (end > begin && end <= source_.size()) {
                clause->text_id = interner_.intern(source_.substr(begin, end - begin), *arena_);
            }
        }
        expect(TokenKind::semicolon, DiagId::parse_missing_semicolon);
        if (!builder.push(*arena_, clause)) {
            report_capacity();
            break;
        }
    }
    count = builder.count();
    ContractClause** clauses = builder.finish<ContractClause>(*arena_);
    if (clauses == nullptr && count > 0U) {
        report_capacity();
    }
    return clauses;
}

// CEP:WHAT: Parses struct and union field lists over the shared field grammar with attributes, visibility, and mutability.
// CEP:WHY: Structs and unions differ only in layout semantics, not field syntax.
// CEP:STATUS: complete
// CEP:FAILURE: a missing name, colon, or type emits the corresponding parse_* diagnostic; the list recovers at commas and the closing brace.
// CEP:ASSUMES: the opening brace was consumed by the caller.
// CEP:COST: O(fields).
// CEP:EVIDENCE: struct-decl and union-decl cases.
auto Parser::parse_field_list(std::uint32_t& count) noexcept -> Field** {
    count = 0U;
    NodeListBuilder builder;
    while (!at_end() && current_.kind != TokenKind::brace_r && current_.kind != TokenKind::paren_r) {
        AttributeList attributes = parse_attributes();
        // Field-level visibility is parsed for grammar tolerance but ast::Field
        // has no visibility slot in 0.1; the form is accepted and discarded.
        if (current_.kind == TokenKind::keyword_pub) {
            static_cast<void>(parse_visibility());
        }
        Field* field = make_node<Field>(NodeKind::field, current_.range);
        if (field == nullptr) {
            break;
        }
        field->attributes = attributes;
        field->is_mut = accept(TokenKind::keyword_mut);
        field->name_id = expect_identifier(DiagId::parse_expected_token);
        if (!accept(TokenKind::colon)) {
            emit(DiagId::parse_missing_type_annotation, current_);
            field->type = make_error_type();
        } else {
            field->type = parse_type_expr();
        }
        if (!builder.push(*arena_, field)) {
            report_capacity();
            break;
        }
        if (!accept(TokenKind::comma)) {
            break;
        }
    }
    count = builder.count();
    Field** fields = builder.finish<Field>(*arena_);
    if (fields == nullptr && count > 0U) {
        report_capacity();
    }
    return fields;
}

}

// CEP:ID: PARSER-091

namespace tether::ast {

// CEP:WHAT: Classifies node kinds for declaration, expression, and pattern dispatch.
// CEP:WHY: Semantic analysis and lowering share one classifier instead of repeating kind ranges per stage.
// CEP:STATUS: complete
// CEP:FAILURE: none.
// CEP:ASSUMES: the AST lists expression kinds contiguously from expr_literal to expr_block and pattern kinds from pattern_literal to pattern_at.
// CEP:COST: O(1) comparisons.
// CEP:EVIDENCE: exercised by every semantic walk and the TIR statement dispatcher.
auto is_decl(NodeKind kind) noexcept -> bool {
    return kind == NodeKind::mod_decl || kind == NodeKind::use_decl || kind == NodeKind::type_alias
        || kind == NodeKind::struct_decl || kind == NodeKind::enum_decl || kind == NodeKind::union_decl
        || kind == NodeKind::trait_decl || kind == NodeKind::impl_decl || kind == NodeKind::function_decl;
}

auto is_expression(NodeKind kind) noexcept -> bool {
    return kind >= NodeKind::expr_literal && kind <= NodeKind::expr_block;
}

auto is_pattern(NodeKind kind) noexcept -> bool {
    return kind >= NodeKind::pattern_literal && kind <= NodeKind::pattern_at;
}

}

// CEP:ID: PARSER-091
