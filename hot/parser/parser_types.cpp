// CEP:FILE: hot/parser/parser_types.cpp
// CEP:WHAT: Type grammar of the parser: reference, raw pointer, array, slice, tuple, unit, never, function-pointer, dyn, and Self types, paths with generic argument lists in both `<...>` and `::<...>` form, lifetimes, array sizes, and the shared type lists.
// CEP:WHY: TTH-002 section 13.9 fixes the closed type grammar; isolating it from the former parser_expr.cpp unit keeps every hot translation unit under the CEP-0 line bound while all Parser members stay declared once in parser.hpp.
// CEP:CLASS: CEP-0
// CEP:STATUS: complete
// CEP:FAILURE: an unknown type start emits parse_expected_token and returns a type_error slot; malformed generic lists surface parse_invalid_generic_argument through expect_gt; a missing array bracket or fn-type arrow emits the matching parse_* diagnostic so no failure yields a silent default.
// CEP:ASSUMES: the parser core seeded the interner so builtin spellings carry names.hpp ids; canonical_lifetime_id is defined in hot/parser/parser_decls.cpp and declared here; parse_path_id, make_prefixed_id, and parse_effects_clause are Parser members defined in sibling units.
// CEP:COST: O(type tokens) with recursion bounded by k_max_parse_depth; one arena node per type and one cell per list member; no heap traffic.
// CEP:EVIDENCE: type-shape, lifetime, array-size, and nested-generic cases of tests/unit/parser/parser_test.cpp.

#include <cstdint>
#include <string_view>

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

// CEP:ID: PARSER-201
// CEP:WHAT: Parses any type expression: reference, raw pointer, array, slice, tuple, unit, never, function type with effects, dyn trait, Self, and paths with generic arguments.
// CEP:WHY: TTH-002 section 13.9 fixes the closed type grammar; missing components yield type_error slots, never silent defaults.
// CEP:STATUS: complete
// CEP:FAILURE: an unknown type start emits parse_expected_token and returns type_error; a missing array bracket or fn-type effects emits the matching parse_* diagnostic.
// CEP:ASSUMES: generic arguments after a type path use `<...>` or the postfix `::<...>` form; both are accepted and documented.
// CEP:COST: O(type tokens); recursion bounded by k_max_parse_depth.
// CEP:EVIDENCE: type-shape cases in tests/unit/parser/parser_test.cpp.
auto Parser::parse_type_expr() noexcept -> TypeExpr* {
    if (!enter_depth()) {
        return make_error_type();
    }
    TypeExpr* type = nullptr;
    switch (current_.kind) {
    case TokenKind::amp: {
        const Token at = current_;
        advance();
        type = make_node<TypeExpr>(NodeKind::type_ref, at.range);
        if (type == nullptr) {
            break;
        }
        if (current_.kind == TokenKind::lifetime_quote) {
            type->lifetime_id = parse_lifetime();
            type->has_lifetime = true;
        }
        type->is_mut = accept(TokenKind::keyword_mut);
        type->element = parse_type_expr();
        break;
    }
    case TokenKind::star: {
        const Token at = current_;
        advance();
        type = make_node<TypeExpr>(NodeKind::type_ptr, at.range);
        if (type == nullptr) {
            break;
        }
        if (accept(TokenKind::keyword_const)) {
            type->is_mut = false;
        } else if (accept(TokenKind::keyword_mut)) {
            type->is_mut = true;
        } else {
            emit(DiagId::parse_expected_token, current_);
        }
        type->element = parse_type_expr();
        break;
    }
    case TokenKind::bracket_l: {
        const Token at = current_;
        advance();
        TypeExpr* element = parse_type_expr();
        if (accept(TokenKind::semicolon)) {
            type = make_node<TypeExpr>(NodeKind::type_array, at.range);
            if (type != nullptr) {
                type->element = element;
                TypeExpr* size = parse_array_size();
                if (size != nullptr) {
                    type->const_value = size->const_value;
                    type->size_expr = size->size_expr;
                }
            }
        } else {
            type = make_node<TypeExpr>(NodeKind::type_slice, at.range);
            if (type != nullptr) {
                type->element = element;
            }
        }
        expect(TokenKind::bracket_r, DiagId::parse_expected_token);
        break;
    }
    case TokenKind::paren_l: {
        const Token at = current_;
        advance();
        if (accept(TokenKind::paren_r)) {
            type = make_node<TypeExpr>(NodeKind::type_unit, at.range);
            break;
        }
        std::uint32_t count = 0U;
        TypeExpr** members = parse_type_list(count);
        expect(TokenKind::paren_r, DiagId::parse_expected_token);
        type = make_node<TypeExpr>(NodeKind::type_tuple, at.range);
        if (type != nullptr) {
            type->args = members;
            type->arg_count = count;
        }
        break;
    }
    case TokenKind::bang: {
        type = make_node<TypeExpr>(NodeKind::type_never, current_.range);
        advance();
        break;
    }
    case TokenKind::keyword_fn: {
        const Token at = current_;
        advance();
        expect(TokenKind::paren_l, DiagId::parse_expected_token);
        std::uint32_t count = 0U;
        TypeExpr** params = parse_type_list(count);
        expect(TokenKind::paren_r, DiagId::parse_expected_token);
        if (!expect(TokenKind::arrow, DiagId::parse_missing_return_type)) {
            break;
        }
        TypeExpr* ret = parse_type_expr();
        type = make_node<TypeExpr>(NodeKind::type_fn_ptr, at.range);
        if (type != nullptr) {
            type->args = params;
            type->arg_count = count;
            type->element = ret;
            type->effects_mask = current_.kind == TokenKind::keyword_effects ? parse_effects_clause() : 0U;
        }
        break;
    }
    case TokenKind::keyword_dyn: {
        const Token at = current_;
        advance();
        const std::uint32_t trait_id = parse_path_id();
        type = make_node<TypeExpr>(NodeKind::type_path, at.range);
        if (type != nullptr) {
            type->name_id = make_prefixed_id("dyn ", trait_id);
        }
        break;
    }
    case TokenKind::keyword_self: {
        type = make_node<TypeExpr>(NodeKind::type_path, current_.range);
        if (type != nullptr) {
            type->name_id = builtin::kTypeSelf;
        }
        advance();
        break;
    }
    case TokenKind::identifier: {
        type = parse_type_path();
        break;
    }
    default:
        emit(DiagId::parse_expected_token, current_);
        type = make_error_type();
        break;
    }
    exit_depth();
    return type;
}

// CEP:ID: PARSER-237-parse-type-path
// CEP:WHAT: Parses a type path with optional generic arguments in `<...>` or postfix `::<...>` form.
// CEP:WHY: Nominal paths are stored as one joined interned id with the argument list in TypeExpr::args.
// CEP:STATUS: complete
// CEP:FAILURE: a malformed argument list emits parse_invalid_generic_argument and yields the path without arguments.
// CEP:ASSUMES: parse_path_id stopped before the argument bracket.
// CEP:COST: O(path segments + arguments).
// CEP:EVIDENCE: generic type cases in tests/unit/parser/parser_test.cpp.
auto Parser::parse_type_path() noexcept -> TypeExpr* {
    const Token at = current_;
    const std::uint32_t path_id = parse_path_id();
    TypeExpr* type = make_node<TypeExpr>(NodeKind::type_path, at.range);
    if (type == nullptr) {
        return nullptr;
    }
    type->name_id = path_id;
    if (current_.kind == TokenKind::lt) {
        std::uint32_t count = 0U;
        type->args = parse_generic_argument_list(count);
        type->arg_count = count;
    } else if (current_.kind == TokenKind::double_colon && peek().kind == TokenKind::lt) {
        advance();
        std::uint32_t count = 0U;
        type->args = parse_generic_argument_list(count);
        type->arg_count = count;
    }
    return type;
}

// CEP:ID: PARSER-238-parse-generic-argument
// CEP:WHAT: Parses one generic argument: a lifetime, a type, or a constant expression.
// CEP:WHY: TTH-002 section 13.14 closes the argument forms; constant arguments ride TypeExpr::size_expr.
// CEP:STATUS: complete
// CEP:FAILURE: an unknown start emits parse_expected_token and returns type_error.
// CEP:ASSUMES: expression arguments are parsed without struct literals to keep `{` unambiguous.
// CEP:COST: O(argument tokens).
// CEP:EVIDENCE: generic-call and array-size cases in the parser tests.
auto Parser::parse_generic_argument() noexcept -> TypeExpr* {
    if (current_.kind == TokenKind::lifetime_quote) {
        const Token at = current_;
        const std::uint32_t id = parse_lifetime();
        TypeExpr* arg = make_node<TypeExpr>(NodeKind::type_generic, at.range);
        if (arg != nullptr) {
            arg->lifetime_id = id;
            arg->has_lifetime = true;
        }
        return arg;
    }
    if (current_.kind == TokenKind::identifier || current_.kind == TokenKind::amp
        || current_.kind == TokenKind::star || current_.kind == TokenKind::bracket_l
        || current_.kind == TokenKind::paren_l || current_.kind == TokenKind::keyword_fn
        || current_.kind == TokenKind::keyword_dyn || current_.kind == TokenKind::keyword_self) {
        return parse_type_expr();
    }
    const Token at = current_;
    Expr* value = parse_expression(k_prec_lowest, false);
    TypeExpr* arg = make_node<TypeExpr>(NodeKind::type_generic, at.range);
    if (arg != nullptr) {
        arg->size_expr = value;
        if (value != nullptr && value->kind == NodeKind::expr_literal
            && builtin::literal_base(value->literal_kind) == builtin::kLiteralBaseInteger) {
            arg->const_value = value->integer_value;
        }
    }
    return arg;
}

// CEP:ID: PARSER-239-parse-generic-argument-list
// CEP:WHAT: Parses a `<...>` generic argument list, splitting `>>` on close.
// CEP:WHY: generic argument lists close one angle bracket at a time and split adjacent '>>' tokens, so the list owns its own recovery loop instead of every caller repeating it.
// CEP:STATUS: complete
// CEP:FAILURE: a malformed close emits parse_expected_token through expect_gt and returns the collected arguments.
// CEP:ASSUMES: the caller checked for the opening `<`.
// CEP:COST: O(arguments).
// CEP:EVIDENCE: PAR-009 nested-generic cases.
auto Parser::parse_generic_argument_list(std::uint32_t& count) noexcept -> TypeExpr** {
    count = 0U;
    if (!expect(TokenKind::lt, DiagId::parse_invalid_generic_argument)) {
        return nullptr;
    }
    NodeListBuilder builder;
    while (!at_end() && current_.kind != TokenKind::gt && current_.kind != TokenKind::shift_right) {
        TypeExpr* argument = parse_generic_argument();
        if (argument == nullptr || !builder.push(*arena_, argument)) {
            report_capacity();
            break;
        }
        if (!accept(TokenKind::comma)) {
            break;
        }
    }
    expect_gt();
    count = builder.count();
    TypeExpr** args = builder.finish<TypeExpr>(*arena_);
    if (args == nullptr && count > 0U) {
        report_capacity();
    }
    return args;
}

// CEP:WHAT: Parses one lifetime quote and canonicalizes its name to the names.hpp id.
// CEP:WHY: lifetime quotes canonicalize onto the fixed names.hpp ids so sema can recognize lifetimes by id comparison alone.
// CEP:STATUS: complete
// CEP:FAILURE: a missing lifetime emits parse_expected_token and returns zero.
// CEP:ASSUMES: the interner holds the lifetime name without the quote.
// CEP:COST: O(1).
// CEP:EVIDENCE: reference-type and scope-block cases.
auto Parser::parse_lifetime() noexcept -> std::uint32_t {
    if (current_.kind != TokenKind::lifetime_quote) {
        emit(DiagId::parse_expected_token, current_);
        return 0U;
    }
    const std::uint32_t id = canonical_lifetime_id(view(current_.text_id), current_.text_id);
    advance();
    return id;
}

// CEP:WHAT: Parses an array size: a suffixed integer literal or a constant expression.
// CEP:WHY: array sizes carry either a constant value or an expression slot, and the distinction must survive into the type node for layout.
// CEP:STATUS: complete
// CEP:FAILURE: a non-literal size yields an expression node without a constant value; an unknown start emits parse_expected_token.
// CEP:ASSUMES: the caller copies const_value / size_expr onto the array type node.
// CEP:COST: O(size tokens).
// CEP:EVIDENCE: array-type case in the parser tests.
auto Parser::parse_array_size() noexcept -> TypeExpr* {
    TypeExpr* size = make_node<TypeExpr>(NodeKind::type_generic, current_.range);
    if (size == nullptr) {
        return nullptr;
    }
    if (current_.kind == TokenKind::integer_literal) {
        size->const_value = current_.integer_value;
        advance();
        return size;
    }
    size->size_expr = parse_expression(k_prec_lowest, false);
    return size;
}

// CEP:ID: PARSER-240-parse-type-list
// CEP:WHAT: Parses a comma-separated type list until a closing delimiter.
// CEP:WHY: tuple and fn-pointer types share one comma-separated member list, so a single loop keeps their recovery behavior identical.
// CEP:STATUS: complete
// CEP:FAILURE: a malformed member emits its own diagnostic and stops the list.
// CEP:ASSUMES: the caller consumed the opening delimiter and consumes the closing one.
// CEP:COST: O(members).
// CEP:EVIDENCE: tuple and fn-pointer type cases.
auto Parser::parse_type_list(std::uint32_t& count) noexcept -> TypeExpr** {
    count = 0U;
    NodeListBuilder builder;
    while (!at_end() && current_.kind != TokenKind::paren_r && current_.kind != TokenKind::bracket_r
           && current_.kind != TokenKind::brace_r) {
        TypeExpr* member = parse_type_expr();
        if (member == nullptr || !builder.push(*arena_, member)) {
            report_capacity();
            break;
        }
        if (!accept(TokenKind::comma)) {
            break;
        }
    }
    count = builder.count();
    TypeExpr** members = builder.finish<TypeExpr>(*arena_);
    if (members == nullptr && count > 0U) {
        report_capacity();
    }
    return members;
}
}
