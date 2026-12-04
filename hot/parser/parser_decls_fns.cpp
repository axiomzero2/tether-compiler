// CEP:FILE: hot/parser/parser_decls_fns.cpp
// CEP:WHAT: Function signature grammar of the parser: full function declarations with effects and contracts, the trait and impl member list, let/const/static variable declarations, parameter lists with self receivers, the trailing effects clause, the #[effects(...)] mask normalization, and trailing contract clauses.
// CEP:WHY: TTH-002 section 13.4 and TTH-010 fix the function signature grammar; isolating it keeps every parser declaration unit under the CEP-0 line bound.
// CEP:CLASS: CEP-0
// CEP:STATUS: complete
// CEP:FAILURE: a missing arrow emits parse_missing_return_type, a missing effects clause emits parse_missing_effects, a missing body brace emits parse_missing_fn_body, a missing annotation emits parse_missing_type_annotation; each failure leaves an explicitly null or error slot.
// CEP:ASSUMES: the fn, let, const, and static keywords are current on entry; the effect-name table and the reads/modifies/decreases contract spellings are re-encoded file-locally because anonymous-namespace tables cannot cross translation units (duplicates of parser_decls.cpp and parser_decls_items.cpp).
// CEP:COST: O(signature + body tokens); one arena bump per node and per list cell; no heap, no exceptions.
// CEP:EVIDENCE: PAR-001, PAR-002, PAR-003, stack-let, const, static, self-receiver, effects-clause, and full-contract cases of tests/unit/parser/parser_test.cpp.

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

// Parser-local contract-kind encodings shared with the attribute registry in
// parser_decls_items.cpp; requires=1 and ensures=2 come from names.hpp and
// stay authoritative. Only the three clause spellings consumed here are kept.
constexpr std::uint32_t k_contract_reads = 3U;
constexpr std::uint32_t k_contract_modifies = 4U;
constexpr std::uint32_t k_contract_decreases = 5U;

// Closed effect vocabulary (TTH-007-OQ-001) in the names.hpp mask layout,
// duplicated from parser_decls.cpp so the effects-clause and attribute-form
// parsers stay beside the function grammar they serve.
struct NameBit {
    std::string_view text;
    std::uint32_t bit;
};

constexpr NameBit k_effect_bits[] = {
    {"io", 0x001U}, {"alloc", 0x002U}, {"panic", 0x004U},
    {"atomic", 0x008U}, {"volatile", 0x010U}, {"block", 0x020U},
    {"unsafe", builtin::kEffectBareUnsafeBit}, {"memory", builtin::kEffectAuthorityMemoryBit},
    {"hardware", builtin::kEffectAuthorityHardwareBit}, {"privileged", builtin::kEffectAuthorityPrivilegedBit},
};

auto effect_bit_for(std::string_view name) noexcept -> std::uint32_t {
    for (const NameBit& entry : k_effect_bits) {
        if (entry.text == name) {
            return entry.bit;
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

// CEP:ID: PARSER-122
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

}
