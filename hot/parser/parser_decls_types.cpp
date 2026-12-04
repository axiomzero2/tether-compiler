// CEP:FILE: hot/parser/parser_decls_types.cpp
// CEP:WHAT: Aggregate and nominal type declarations of the parser: the prefixed-id form for constructed spellings, generic parameter lists, struct declarations in brace and tuple form, enum declarations with payload variants and discriminants, unions, trait declarations with supertraits, and inherent and trait impls with where clauses.
// CEP:WHY: TTH-002 sections 9 through 11 and 13.5 fix the aggregate grammar; isolating the aggregate forms keeps every parser declaration unit under the CEP-0 line bound.
// CEP:CLASS: CEP-0
// CEP:STATUS: complete
// CEP:FAILURE: a missing name, brace, colon, or type emits the corresponding parse_* diagnostic; a malformed generic parameter emits parse_invalid_generic_argument and recovers at a comma or closing angle; recovery never fabricates valid semantics.
// CEP:ASSUMES: attributes and visibility were consumed by parse_item (parser_decls.cpp); the field-list, member-list, type-expression, and bound parsers are Parser members defined in sibling units.
// CEP:COST: O(fields + variants + methods + where predicates); one arena bump per node and per list cell; no heap, no exceptions.
// CEP:EVIDENCE: struct, enum, union, trait, impl, and generic-parameter cases of tests/unit/parser/parser_test.cpp.

#include <cstddef>
#include <cstdint>
#include <cstring>

#include "tether/parser/parser.hpp"
#include "tether/sema/names.hpp"

namespace tether::parser {

using namespace tether::ast;
using namespace tether::lexer;
using namespace tether::core;
namespace builtin = tether::sema::builtin;

// Defined in hot/parser/parser_decls.cpp; maps 'a..'f onto the canonical
// names.hpp lifetime ids so sema recognizes lifetimes by id.
auto canonical_lifetime_id(const std::string_view name, std::uint32_t text_id) noexcept -> std::uint32_t;

// CEP:WHAT: Interns a prefixed spelling such as the 'dyn Trait' form.
// CEP:WHY: Constructs without a dedicated AST field keep their exact source text in one interned id; the dyn type form is built by parse_type_path (parser_types.cpp), so the helper lives with the type grammar.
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

// CEP:ID: PARSER-119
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

// CEP:ID: PARSER-120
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

// CEP:ID: PARSER-121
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

}
