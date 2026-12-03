// CEP:FILE: include/tether/parser/parser.hpp
// CEP:WHAT: Recursive-descent parser with bounded depth over the token stream (TTH-002 section 15).
// CEP:WHY: The compiler requires deterministic parsing, error recovery with explicit invalid nodes, and complete source-position tracking.
// CEP:CLASS: CC
// CEP:STATUS: complete
// CEP:FAILURE: emits parse_* diagnostics and produces nodes marked expr_error / has_errors; recovery never fabricates valid semantics.
// CEP:ASSUMES: token stream comes from the tether lexer; arena capacity is reserved before parsing starts.
// CEP:COST: O(tokens) time, O(depth) stack bounded by k_max_parse_depth; arena allocation per node.
// CEP:EVIDENCE: conformance tests PAR-001 through PAR-010; bench benches/hot/parser_bench.cpp.

#pragma once

#include <string_view>

#include "tether/ast/ast.hpp"
#include "tether/core/arena.hpp"
#include "tether/core/diag.hpp"
#include "tether/lexer/lexer.hpp"
#include "tether/lexer/token.hpp"

namespace tether::parser {

class Parser {
public:
    Parser(std::string_view source, tether::core::BumpArena& arena,
           tether::core::DiagSink& sink) noexcept;

    [[nodiscard]] auto parse_unit() noexcept -> tether::ast::Module*;

    [[nodiscard]] auto error_count() const noexcept -> std::uint32_t;

private:
    using Token = tether::lexer::Token;

    auto advance() noexcept -> const Token&;
    auto expect(tether::lexer::TokenKind kind, tether::core::DiagId on_error) noexcept -> bool;
    auto skip_to_recovery_point() noexcept -> void;
    auto enter_depth() noexcept -> bool;
    auto exit_depth() noexcept -> void;
    auto emit(tether::core::DiagId id, const Token& at) noexcept -> void;

    [[nodiscard]] auto parse_mod_decl() noexcept -> tether::ast::Node*;
    [[nodiscard]] auto parse_use_decl() noexcept -> tether::ast::Node*;
    [[nodiscard]] auto parse_type_alias() noexcept -> tether::ast::Node*;
    [[nodiscard]] auto parse_struct_decl() noexcept -> tether::ast::Node*;
    [[nodiscard]] auto parse_enum_decl() noexcept -> tether::ast::Node*;
    [[nodiscard]] auto parse_union_decl() noexcept -> tether::ast::Node*;
    [[nodiscard]] auto parse_trait_decl() noexcept -> tether::ast::Node*;
    [[nodiscard]] auto parse_impl_decl() noexcept -> tether::ast::Node*;
    [[nodiscard]] auto parse_function() noexcept -> tether::ast::Node*;
    [[nodiscard]] auto parse_var_decl(bool is_const, bool is_static) noexcept -> tether::ast::Node*;
    [[nodiscard]] auto parse_attributes() noexcept -> tether::ast::AttributeList;
    [[nodiscard]] auto parse_type_expr() noexcept -> tether::ast::TypeExpr*;
    [[nodiscard]] auto parse_generic_params() noexcept -> tether::ast::Node**;
    [[nodiscard]] auto parse_block() noexcept -> tether::ast::Block*;
    [[nodiscard]] auto parse_statement() noexcept -> tether::ast::Node*;
    [[nodiscard]] auto parse_expression(int min_precedence) noexcept -> tether::ast::Expr*;
    [[nodiscard]] auto parse_unary() noexcept -> tether::ast::Expr*;
    [[nodiscard]] auto parse_primary() noexcept -> tether::ast::Expr*;
    [[nodiscard]] auto parse_pattern() noexcept -> tether::ast::Pattern*;

    tether::lexer::Lexer lexer_;
    tether::core::BumpArena* arena_ = nullptr;
    tether::core::DiagSink* sink_ = nullptr;
    Token current_{};
    Token peeked_{};
    bool has_peeked_ = false;
    std::uint32_t depth_ = 0;
    std::uint32_t errors_ = 0;
    bool arena_exhausted_ = false;
};

}

// CEP:ID: PARSER-006
