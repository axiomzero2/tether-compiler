// CEP:FILE: hot/parser/parser_decls_items.cpp
// CEP:WHAT: Attribute grammar and container item forms of the parser: the #[...] attribute list with its id registry, argument skipping, mod declarations with nested items, use declarations, type aliases, extern blocks, and the shared struct and union field list.
// CEP:WHY: TTH-002-OQ-007 and sections 8 through 13.8 fix the closed attribute registry and the container forms; isolating them beside the attribute tables keeps every parser declaration unit under the CEP-0 line bound.
// CEP:CLASS: CEP-0
// CEP:STATUS: complete
// CEP:FAILURE: an invalid attribute emits parse_invalid_attribute and skips the offending entry; missing delimiters emit parse_missing_block_brace, parse_missing_semicolon, or parse_expected_token; recovery never fabricates valid semantics.
// CEP:ASSUMES: the item dispatch (parse_item in parser_decls.cpp) consumed nothing of these forms; the attribute-kind constants 1 and 2 come from names.hpp and the parser-local contract encodings 3..9 are defined below; the same contract spellings are re-encoded beside their consumer in parser_decls_fns.cpp because anonymous-namespace tables cannot cross translation units.
// CEP:COST: O(tokens) per item; one arena bump per node and per list cell; no heap, no exceptions.
// CEP:EVIDENCE: PAR-008, PAR-010, mod, use, type-alias, extern-block, and field cases of tests/unit/parser/parser_test.cpp.

#include <cstdint>
#include <string_view>

#include "tether/parser/parser.hpp"
#include "tether/sema/names.hpp"

namespace tether::parser {

using namespace tether::ast;
using namespace tether::lexer;
using namespace tether::core;
namespace builtin = tether::sema::builtin;

namespace {

// Parser-local contract-kind encodings (names.hpp names only requires/ensures);
// duplicated beside the clause parser in parser_decls_fns.cpp.
// The shared encoding set stays byte-exact beside its consumer in
// parser_decls_fns.cpp; the reads kind itself is consumed there only.
[[maybe_unused]] constexpr std::uint32_t k_contract_reads = 3U;
constexpr std::uint32_t k_contract_modifies = 4U;
constexpr std::uint32_t k_contract_decreases = 5U;
constexpr std::uint32_t k_contract_loop_invariant = 6U;
constexpr std::uint32_t k_contract_terminates = 7U;
constexpr std::uint32_t k_contract_ghost = 8U;
constexpr std::uint32_t k_contract_logic = 9U;
struct NameId {
    std::string_view text;
    std::uint32_t id;
};

// Closed attribute registry: names.hpp ids plus contract spellings (TTH-002-OQ-007, TTH-010).
constexpr NameId k_attribute_ids[] = {
    {"repr", builtin::kAttrRepr}, {"copy", builtin::kAttrCopy},
    {"non_exhaustive", builtin::kAttrNonExhaustive},
    {"requires", builtin::kContractRequires}, {"ensures", builtin::kContractEnsures},
    {"loop_invariant", k_contract_loop_invariant}, {"modifies", k_contract_modifies},
    {"decreases", k_contract_decreases}, {"terminates", k_contract_terminates},
    {"ghost", k_contract_ghost}, {"logic", k_contract_logic},
};

auto attribute_id_for(std::string_view name) noexcept -> std::uint32_t {
    for (const NameId& entry : k_attribute_ids) {
        if (entry.text == name) {
            return entry.id;
        }
    }
    return 0U;
}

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
        // Keyword tokens carry no interned text; keyword-spelled names map by kind.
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

// CEP:ID: PARSER-116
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

// CEP:ID: PARSER-118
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

// CEP:ID: PARSER-123
// CEP:WHAT: Parses struct and union field lists over the shared field grammar with attributes, visibility, and mutability.
// CEP:WHY: Structs and unions differ only in layout semantics, not field syntax; the field loop carries the attribute and visibility forms, so it lives beside the attribute grammar.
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
        // Field-level visibility is accepted and discarded (no ast::Field slot in 0.1).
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
