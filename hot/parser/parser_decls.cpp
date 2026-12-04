// CEP:FILE: hot/parser/parser_decls.cpp
// CEP:WHAT: Parser declaration core: canonical vocabulary seeding, lifetime-id mapping, interned-path joins, visibility, path, and use forms, attributed item dispatch, and the AST kind classifiers shared by sema and lowering.
// CEP:WHY: TTH-002 sections 8 through 11 with the TTH-017 amendments define a closed attributed item grammar; the seeding contract (names.hpp ids 1..kFirstUserNameId) and the dispatch table belong to the parser core, and keeping them here with the shared effect-name table leaves every sibling declaration unit under the CEP-0 line bound.
// CEP:CLASS: CEP-0
// CEP:STATUS: complete
// CEP:FAILURE: each malformed form emits a parse_* diagnostic and yields an explicitly invalid node (type_error / null slot / zero id); arena exhaustion reports driver_capacity_exceeded once; recovery never fabricates valid semantics; the classifiers are pure and cannot fail.
// CEP:ASSUMES: the core constructor reserved the interner; canonical spellings seed ids 1..255 so user identifiers intern at sema::builtin::kFirstUserNameId and above (names.hpp contract); the item form parsers, the aggregate declarations, and the function signature grammar are Parser members defined in parser_decls_items.cpp, parser_decls_types.cpp, and parser_decls_fns.cpp.
// CEP:COST: O(tokens) per item; one arena bump per node and per list cell; no heap, no exceptions, no virtual calls.
// CEP:EVIDENCE: tests/unit/parser/parser_test.cpp PAR-001..PAR-010 plus the declaration-shape, visibility, and path cases.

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

struct SeedEntry {
    std::uint32_t id;
    const char* text;
};

// Arith offsets from kArithMethodBase (names.hpp prefix*8+op) and seeder/join scratch constants.
constexpr std::uint32_t k_arith_base = builtin::kArithMethodBase, k_w_mul = 2U, k_w_div = 3U,
    k_w_rem = 4U, k_w_shl = 5U, k_w_shr = 6U, k_c_add = 8U, k_c_sub = 9U, k_c_mul = 10U,
    k_c_div = 11U, k_c_rem = 12U, k_c_shl = 13U, k_c_shr = 14U, k_s_add = 16U, k_s_sub = 17U,
    k_s_mul = 18U, k_s_div = 19U, k_s_rem = 20U, k_s_shl = 21U, k_s_shr = 22U, k_o_add = 24U,
    k_o_sub = 25U, k_o_mul = 26U, k_o_div = 27U, k_o_rem = 28U, k_o_shl = 29U, k_o_shr = 30U,
    k_seed_scratch_bytes = 16U, k_seed_radix = 10U, k_marker_lead = 0x80U,
    k_marker_unseeded = 0x81U, k_marker_dup = 0x82U, k_marker_bytes = 2U, k_join_sep = 2U;

auto write_seed_marker(char* buffer, char tail, std::uint32_t id) noexcept -> const char* {
    buffer[0] = static_cast<char>(k_marker_lead);
    buffer[1] = tail;
    std::size_t length = k_marker_bytes;
    for (std::uint32_t value = id; value != 0U; value /= k_seed_radix) {
        buffer[length] = static_cast<char>('0' + (value % k_seed_radix));
        length += 1U;
    }
    return buffer;
}

// Canonical vocabulary in names.hpp declaration order; ids 130..132 (attributes)
// are absent because attribute text maps directly to those constants.
constexpr SeedEntry k_seed_entries[] = {
    {builtin::kTypeU8, "u8"}, {builtin::kTypeU16, "u16"}, {builtin::kTypeU32, "u32"},
    {builtin::kTypeU64, "u64"}, {builtin::kTypeUsize, "usize"}, {builtin::kTypeI8, "i8"},
    {builtin::kTypeI16, "i16"}, {builtin::kTypeI32, "i32"}, {builtin::kTypeI64, "i64"},
    {builtin::kTypeIsize, "isize"}, {builtin::kTypeF32, "f32"}, {builtin::kTypeF64, "f64"},
    {builtin::kTypeBool, "bool"}, {builtin::kTypeChar, "char"}, {builtin::kTypeRawPtr, "raw_ptr"},
    {builtin::kTypeSelf, "Self"}, {builtin::kValueSelf, "self"},
    {builtin::kValueResult, "result"},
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
    {k_arith_base + k_w_mul, "wrapping_mul"}, {k_arith_base + k_w_div, "wrapping_div"},
    {k_arith_base + k_w_rem, "wrapping_rem"}, {k_arith_base + k_w_shl, "wrapping_shl"},
    {k_arith_base + k_w_shr, "wrapping_shr"},
    {k_arith_base + k_c_add, "checked_add"}, {k_arith_base + k_c_sub, "checked_sub"},
    {k_arith_base + k_c_mul, "checked_mul"}, {k_arith_base + k_c_div, "checked_div"},
    {k_arith_base + k_c_rem, "checked_rem"}, {k_arith_base + k_c_shl, "checked_shl"},
    {k_arith_base + k_c_shr, "checked_shr"},
    {k_arith_base + k_s_add, "saturating_add"}, {k_arith_base + k_s_sub, "saturating_sub"},
    {k_arith_base + k_s_mul, "saturating_mul"}, {k_arith_base + k_s_div, "saturating_div"},
    {k_arith_base + k_s_rem, "saturating_rem"}, {k_arith_base + k_s_shl, "saturating_shl"},
    {k_arith_base + k_s_shr, "saturating_shr"},
    {k_arith_base + k_o_add, "overflowing_add"}, {k_arith_base + k_o_sub, "overflowing_sub"},
    {k_arith_base + k_o_mul, "overflowing_mul"}, {k_arith_base + k_o_div, "overflowing_div"},
    {k_arith_base + k_o_rem, "overflowing_rem"}, {k_arith_base + k_o_shl, "overflowing_shl"},
    {k_arith_base + k_o_shr, "overflowing_shr"},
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

auto seed_text_for(std::uint32_t id) noexcept -> const char* {
    for (const SeedEntry& entry : k_seed_entries) {
        if (entry.id == id) {
            return entry.text;
        }
    }
    return nullptr;
}

struct NameBit {
    std::string_view text;
    std::uint32_t bit;
};

// Closed effect vocabulary (TTH-007-OQ-001) in the names.hpp mask layout; the
// mask is written into FnDecl and consumed by sema, so the names.hpp layout is
// authoritative. Duplicated in parser_decls_fns.cpp beside the effects-clause
// and #[effects] parsers; anonymous-namespace tables cannot cross units.
constexpr NameBit k_effect_bits[] = {
    {"io", 0x001U}, {"alloc", 0x002U}, {"panic", 0x004U},
    {"atomic", 0x008U}, {"volatile", 0x010U}, {"block", 0x020U},
    {"unsafe", builtin::kEffectBareUnsafeBit}, {"memory", builtin::kEffectAuthorityMemoryBit},
    {"hardware", builtin::kEffectAuthorityHardwareBit}, {"privileged", builtin::kEffectAuthorityPrivilegedBit},
};

constexpr std::uint32_t k_authority_mask_all = builtin::kEffectAuthorityMemoryBit
    | builtin::kEffectAuthorityHardwareBit | builtin::kEffectAuthorityPrivilegedBit;

auto effect_bit_for(std::string_view name) noexcept -> std::uint32_t {
    for (const NameBit& entry : k_effect_bits) {
        if (entry.text == name) {
            return entry.bit;
        }
    }
    return 0U;
}

}

// CEP:WHAT: Maps a lifetime name to its canonical names.hpp id ('a..'f), falling back to the interned id.
// CEP:WHY: Sema recognizes lifetime ids through builtin::is_lifetime_id, so canonical names must map deterministically; external linkage because parse_lifetime (parser_expr.cpp) and the loop-label parsers (parser_control.cpp) share the mapping.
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
    char buffer[k_seed_scratch_bytes];
    for (std::uint32_t id = 1U; id < builtin::kFirstUserNameId; ++id) {
        const char* text = seed_text_for(id);
        if (text == nullptr) {
            text = write_seed_marker(buffer, static_cast<char>(k_marker_unseeded), id);
        }
        if (interner.intern(text, arena) != id) {
            write_seed_marker(buffer, static_cast<char>(k_marker_dup), id);
            static_cast<void>(interner.intern(buffer, arena));
        }
    }
}

// CEP:ID: PARSER-115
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
    total += k_join_sep;
    std::memcpy(buffer + total, b.data(), b.size());
    total += b.size();
    return interner_.intern(std::string_view(buffer, total), *arena_);
}

// CEP:ID: PARSER-117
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
