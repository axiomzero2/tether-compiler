// CEP:FILE: include/tether/parser/parser.hpp
// CEP:WHAT: Recursive-descent parser with bounded depth over the token stream (TTH-002 section 15, amended by TTH-017 section 16).
// CEP:WHY: The compiler requires deterministic parsing, error recovery with explicit invalid nodes, and complete source-position tracking.
// CEP:CLASS: CC
// CEP:STATUS: complete
// CEP:FAILURE: emits parse_* diagnostics and produces nodes marked expr_error / type_error / has_errors; recovery never fabricates valid semantics.
// CEP:ASSUMES: token stream comes from the tether lexer; arena capacity is reserved before parsing starts; the parser constructor reserves its own interner.
// CEP:COST: O(tokens) time, O(depth) stack bounded by k_max_parse_depth; arena allocation per node and per list cell.
// CEP:EVIDENCE: conformance tests PAR-001 through PAR-010 in tests/unit/parser/parser_test.cpp.

#pragma once

#include <cstdint>
#include <optional>
#include <string_view>

#include "tether/ast/ast.hpp"
#include "tether/core/arena.hpp"
#include "tether/core/diag.hpp"
#include "tether/lexer/lexer.hpp"
#include "tether/lexer/token.hpp"

namespace tether::parser {

// CEP:WHAT: Arena-backed growable list of AST nodes; two-pass builder with no reallocation.
// CEP:WHY: CEP-0 forbids std::vector in hot code; parser child lists are variable length and must remain arena-owned.
// CEP:CLASS: CC
// CEP:STATUS: complete
// CEP:FAILURE: push returns false on arena exhaustion; finish returns null for an empty list or a failed array reservation.
// CEP:ASSUMES: every stored object derives tether::ast::Node so Node* round-trips through T* with static_cast.
// CEP:COST: one 16-byte cell per push plus one pointer array per finish; O(n) finish pass.
// CEP:EVIDENCE: exercised by every parser unit test that builds child lists (items, fields, patterns, arms).
class NodeListBuilder {
public:
    auto push(tether::core::BumpArena& arena, tether::ast::Node* item) noexcept -> bool;
    template <typename T>
    [[nodiscard]] auto finish(tether::core::BumpArena& arena) noexcept -> T** {
        if (count_ == 0) {
            return nullptr;
        }
        void* raw = arena.allocate(static_cast<std::size_t>(count_) * sizeof(T*), alignof(T*));
        if (raw == nullptr) {
            return nullptr;
        }
        T** out = static_cast<T**>(raw);
        Cell* cell = head_;
        for (std::uint32_t index = 0; index < count_; ++index) {
            out[index] = static_cast<T*>(cell->item);
            cell = cell->next;
        }
        return out;
    }
    [[nodiscard]] auto count() const noexcept -> std::uint32_t { return count_; }

private:
    struct Cell {
        tether::ast::Node* item = nullptr;
        Cell* next = nullptr;
    };
    Cell* head_ = nullptr;
    Cell* tail_ = nullptr;
    std::uint32_t count_ = 0;
};

// CEP:WHAT: Value bundle produced by capture-list parsing for closures and defer statements.
// CEP:WHY: Capture lists carry parallel name and mode arrays that the AST stores as separate fields.
// CEP:CLASS: CC
// CEP:STATUS: complete
// CEP:FAILURE: none; value type; null arrays when the list is absent or arena allocation failed (capacity is reported by the parser).
// CEP:ASSUMES: arrays are arena-allocated and live as long as the parse tree.
// CEP:COST: two fixed-size local buffers during parsing, two arena arrays on completion.
// CEP:EVIDENCE: closure and defer capture cases in tests/unit/parser/parser_test.cpp.
struct CaptureList {
    tether::ast::CaptureMode* modes = nullptr;
    std::uint32_t* names = nullptr;
    std::uint32_t count = 0;
};

class Parser {
public:
    Parser(std::string_view source, tether::core::BumpArena& arena,
           tether::core::DiagSink& sink) noexcept;

    // Multi-file construction (TTH-002 section 3.3 file identity): file_id is
    // stamped into every token position; a non-null external interner shares
    // the program-wide identifier space because seeding interns equal text to
    // the same id (see parser_decls.cpp vocabulary contract).
    Parser(std::string_view source, tether::core::BumpArena& arena,
           tether::core::DiagSink& sink, std::uint32_t file_id,
           tether::lexer::Interner* external_interner) noexcept;

    [[nodiscard]] auto parse_unit() noexcept -> tether::ast::Module*;

    [[nodiscard]] auto error_count() const noexcept -> std::uint32_t;

    // The parser owns the interner and seeds the canonical vocabulary before
    // lexing; downstream stages resolve interned ids through this accessor.
    [[nodiscard]] auto interner() noexcept -> tether::lexer::Interner& { return interner_; }

private:
    using Token = tether::lexer::Token;

    // Visibility forms (TTH-002-OQ-001): form occupies the low byte; pub(in path)
    // stores the interned path id above it.
    static constexpr std::uint32_t k_visibility_private = 0U;
    static constexpr std::uint32_t k_visibility_pub = 1U;
    static constexpr std::uint32_t k_visibility_pub_crate = 2U;
    static constexpr std::uint32_t k_visibility_pub_super = 3U;
    static constexpr std::uint32_t k_visibility_pub_in = 4U;
    static constexpr std::uint32_t k_visibility_form_mask = 0xFFU;
    static constexpr std::uint32_t k_visibility_path_shift = 8U;

    // Closed effect vocabulary (TTH-007-OQ-001) as a bitmask.
    static constexpr std::uint32_t k_effect_io = 0x001U;
    static constexpr std::uint32_t k_effect_alloc = 0x002U;
    static constexpr std::uint32_t k_effect_panic = 0x004U;
    static constexpr std::uint32_t k_effect_atomic = 0x008U;
    static constexpr std::uint32_t k_effect_volatile = 0x010U;
    static constexpr std::uint32_t k_effect_block = 0x020U;
    static constexpr std::uint32_t k_effect_unsafe = 0x040U;
    static constexpr std::uint32_t k_effect_authority_memory = 0x080U;
    static constexpr std::uint32_t k_effect_authority_hardware = 0x100U;
    static constexpr std::uint32_t k_effect_authority_privileged = 0x200U;

    // unsafe(authority) block authorities (stored in Expr::flags).
    static constexpr std::uint32_t k_block_authority_memory = 0x1U;
    static constexpr std::uint32_t k_block_authority_hardware = 0x2U;
    static constexpr std::uint32_t k_block_authority_privileged = 0x4U;
    static constexpr std::uint32_t k_range_inclusive_flag = 0x8U;

    // Receiver encodings (Param::self_kind).
    static constexpr std::uint8_t k_self_kind_bare = 0U;
    static constexpr std::uint8_t k_self_kind_shared = 1U;
    static constexpr std::uint8_t k_self_kind_mutable = 2U;

    // Binary precedence levels (TTH-002 section 12); larger binds tighter.
    static constexpr int k_prec_lowest = 1;
    static constexpr int k_prec_assign = 2;
    static constexpr int k_prec_or_or = 4;
    static constexpr int k_prec_and_and = 6;
    static constexpr int k_prec_bit_or = 8;
    static constexpr int k_prec_bit_xor = 10;
    static constexpr int k_prec_bit_and = 12;
    static constexpr int k_prec_equality = 14;
    static constexpr int k_prec_relational = 16;
    static constexpr int k_prec_shift = 18;
    static constexpr int k_prec_additive = 20;
    static constexpr int k_prec_multiplicative = 22;
    static constexpr int k_prec_cast = 24;

    static constexpr std::size_t k_join_buffer_bytes = 530U;
    static constexpr std::size_t k_capture_list_limit = 256U;
    static constexpr std::uint32_t k_match_arm_soft_cap = 4096U;

    // --- token plumbing.
    auto advance() noexcept -> const Token&;
    [[nodiscard]] auto peek() noexcept -> const Token&;
    auto accept(tether::lexer::TokenKind kind) noexcept -> bool;
    auto expect(tether::lexer::TokenKind kind, tether::core::DiagId on_error) noexcept -> bool;
    auto expect_gt() noexcept -> bool;
    auto split_shift_right() noexcept -> void;
    [[nodiscard]] auto at_end() const noexcept -> bool;
    auto skip_to_recovery_point() noexcept -> void;
    [[nodiscard]] auto view(std::uint32_t id) const noexcept -> std::string_view;
    [[nodiscard]] auto make_joined_id(std::uint32_t left, std::uint32_t right) noexcept -> std::uint32_t;
    [[nodiscard]] auto make_prefixed_id(const char* prefix, std::uint32_t id) noexcept -> std::uint32_t;

    // --- diagnostics, bounds, and node factories.
    auto emit(tether::core::DiagId id, const Token& at) noexcept -> void;
    auto report_capacity() noexcept -> void;
    auto enter_depth() noexcept -> bool;
    auto exit_depth() noexcept -> void;
    template <typename T>
    [[nodiscard]] auto make_node(tether::ast::NodeKind kind, tether::core::SourceRange range) noexcept -> T* {
        T* node = arena_->template make<T>();
        if (node == nullptr) {
            report_capacity();
            return nullptr;
        }
        node->kind = kind;
        node->range = range;
        return node;
    }
    template <typename T>
    [[nodiscard]] auto make_array(std::uint32_t count) noexcept -> T** {
        if (count == 0) {
            return nullptr;
        }
        void* raw = arena_->allocate(static_cast<std::size_t>(count) * sizeof(T*), alignof(T*));
        if (raw == nullptr) {
            report_capacity();
            return nullptr;
        }
        return static_cast<T**>(raw);
    }
    [[nodiscard]] auto make_error_expr() noexcept -> tether::ast::Expr*;
    [[nodiscard]] auto make_error_type() noexcept -> tether::ast::TypeExpr*;

    // --- items and declarations (parser_decl.cpp).
    [[nodiscard]] auto parse_item(tether::ast::AttributeList attributes, std::uint32_t visibility) noexcept -> tether::ast::Node*;
    [[nodiscard]] auto parse_item_sequence(tether::core::SourceRange open_range) noexcept -> tether::ast::Node**;
    [[nodiscard]] auto parse_visibility() noexcept -> std::uint32_t;
    [[nodiscard]] auto parse_attributes() noexcept -> tether::ast::AttributeList;
    auto skip_attribute_args(std::uint32_t& end_offset) noexcept -> bool;
    [[nodiscard]] auto parse_mod_decl(tether::ast::AttributeList attributes, std::uint32_t visibility) noexcept -> tether::ast::Node*;
    [[nodiscard]] auto parse_use_decl(tether::ast::AttributeList attributes, std::uint32_t visibility) noexcept -> tether::ast::Node*;
    [[nodiscard]] auto parse_import_decl() noexcept -> tether::ast::Node*;
    [[nodiscard]] auto parse_type_alias(tether::ast::AttributeList attributes, std::uint32_t visibility) noexcept -> tether::ast::Node*;
    [[nodiscard]] auto parse_struct_decl(tether::ast::AttributeList attributes, std::uint32_t visibility) noexcept -> tether::ast::Node*;
    [[nodiscard]] auto parse_enum_decl(tether::ast::AttributeList attributes, std::uint32_t visibility) noexcept -> tether::ast::Node*;
    [[nodiscard]] auto parse_union_decl(tether::ast::AttributeList attributes, std::uint32_t visibility) noexcept -> tether::ast::Node*;
    [[nodiscard]] auto parse_trait_decl(tether::ast::AttributeList attributes, std::uint32_t visibility, bool is_unsafe) noexcept -> tether::ast::Node*;
    [[nodiscard]] auto parse_impl_decl(tether::ast::AttributeList attributes, std::uint32_t visibility, bool is_unsafe) noexcept -> tether::ast::Node*;
    [[nodiscard]] auto parse_extern_block(std::uint32_t abi_id, tether::ast::AttributeList attributes) noexcept -> tether::ast::Node*;
    [[nodiscard]] auto parse_function(tether::core::SourceRange keyword_range, bool is_unsafe, bool is_extern,
                                      bool is_const, std::uint32_t abi_id,
                                      tether::ast::AttributeList attributes, std::uint32_t visibility) noexcept -> tether::ast::Node*;
    [[nodiscard]] auto parse_fn_members(std::uint32_t& count) noexcept -> tether::ast::FnDecl**;
    [[nodiscard]] auto parse_var_decl(tether::ast::AttributeList attributes, bool is_const, bool is_static) noexcept -> tether::ast::Node*;
    [[nodiscard]] auto parse_path_id() noexcept -> std::uint32_t;
    [[nodiscard]] auto parse_generic_params(std::uint32_t& count) noexcept -> tether::ast::GenericParam**;
    [[nodiscard]] auto parse_generic_param_one() noexcept -> tether::ast::GenericParam*;
    [[nodiscard]] auto parse_bound_list(std::uint32_t& count) noexcept -> tether::ast::TypeExpr**;
    [[nodiscard]] auto parse_where_clause_list(std::uint32_t& count) noexcept -> tether::ast::TypeExpr**;
    [[nodiscard]] auto parse_where_predicate() noexcept -> tether::ast::TypeExpr*;
    [[nodiscard]] auto parse_param_list(std::uint32_t& count) noexcept -> tether::ast::Param**;
    [[nodiscard]] auto parse_param_one() noexcept -> tether::ast::Param*;
    [[nodiscard]] auto parse_effects_clause() noexcept -> std::uint32_t;
    [[nodiscard]] auto parse_contract_clauses(std::uint32_t& count) noexcept -> tether::ast::ContractClause**;
    [[nodiscard]] auto parse_field_list(std::uint32_t& count) noexcept -> tether::ast::Field**;
    [[nodiscard]] auto parse_field_one() noexcept -> tether::ast::Field*;
    [[nodiscard]] auto parse_variant_list(std::uint32_t& count) noexcept -> tether::ast::EnumVariant**;
    [[nodiscard]] auto parse_variant_one() noexcept -> tether::ast::EnumVariant*;
    [[nodiscard]] auto expect_identifier(tether::core::DiagId on_error) noexcept -> std::uint32_t;

    // --- types (parser_type.cpp).
    [[nodiscard]] auto parse_type_expr() noexcept -> tether::ast::TypeExpr*;
    [[nodiscard]] auto parse_type_path() noexcept -> tether::ast::TypeExpr*;
    [[nodiscard]] auto parse_generic_argument() noexcept -> tether::ast::TypeExpr*;
    [[nodiscard]] auto parse_generic_argument_list(std::uint32_t& count) noexcept -> tether::ast::TypeExpr**;
    [[nodiscard]] auto parse_lifetime() noexcept -> std::uint32_t;
    [[nodiscard]] auto parse_array_size() noexcept -> tether::ast::TypeExpr*;
    [[nodiscard]] auto parse_type_list(std::uint32_t& count) noexcept -> tether::ast::TypeExpr**;

    // --- statements, blocks, and control flow (parser_stmt.cpp).
    [[nodiscard]] auto parse_block() noexcept -> tether::ast::Block*;
    [[nodiscard]] auto parse_statement() noexcept -> tether::ast::Node*;
    [[nodiscard]] auto parse_if_expr() noexcept -> tether::ast::Expr*;
    [[nodiscard]] auto parse_match_expr() noexcept -> tether::ast::Expr*;
    [[nodiscard]] auto parse_match_arm() noexcept -> tether::ast::MatchArm*;
    auto recover_match_arm() noexcept -> void;
    [[nodiscard]] auto parse_loop_expr(bool has_label, std::uint32_t label_id) noexcept -> tether::ast::Expr*;
    [[nodiscard]] auto parse_loop_label() noexcept -> std::uint32_t;
    [[nodiscard]] auto parse_break_expr() noexcept -> tether::ast::Expr*;
    [[nodiscard]] auto parse_continue_expr() noexcept -> tether::ast::Expr*;
    [[nodiscard]] auto parse_return_expr() noexcept -> tether::ast::Expr*;
    [[nodiscard]] auto parse_defer_stmt() noexcept -> tether::ast::Node*;
    [[nodiscard]] auto parse_unsafe_expr() noexcept -> tether::ast::Expr*;
    [[nodiscard]] auto parse_const_block_expr() noexcept -> tether::ast::Expr*;

    // --- expressions (parser_expr.cpp).
    [[nodiscard]] auto parse_expression(int min_precedence, bool allow_struct_literal) noexcept -> tether::ast::Expr*;
    [[nodiscard]] auto parse_unary(bool allow_struct_literal) noexcept -> tether::ast::Expr*;
    [[nodiscard]] auto parse_postfix(bool allow_struct_literal) noexcept -> tether::ast::Expr*;
    [[nodiscard]] auto parse_primary(bool allow_struct_literal) noexcept -> tether::ast::Expr*;
    [[nodiscard]] auto parse_literal_expr(tether::lexer::Token token) noexcept -> tether::ast::Expr*;
    [[nodiscard]] auto parse_call_args(std::uint32_t& count) noexcept -> tether::ast::Expr**;
    [[nodiscard]] auto parse_struct_literal(tether::ast::Expr* path_expr) noexcept -> tether::ast::Expr*;
    [[nodiscard]] auto parse_tuple_or_paren() noexcept -> tether::ast::Expr*;
    [[nodiscard]] auto parse_array_expr() noexcept -> tether::ast::Expr*;
    [[nodiscard]] auto parse_range_expr(tether::ast::Expr* begin, bool inclusive) noexcept -> tether::ast::Expr*;
    [[nodiscard]] auto parse_closure_expr() noexcept -> tether::ast::Expr*;
    [[nodiscard]] auto parse_capture_list() noexcept -> CaptureList;
    [[nodiscard]] auto parse_self_expr() noexcept -> tether::ast::Expr*;
    [[nodiscard]] auto parse_copy_drop_expr(bool is_copy) noexcept -> tether::ast::Expr*;

    // --- patterns (parser_pattern.cpp).
    [[nodiscard]] auto parse_pattern() noexcept -> tether::ast::Pattern*;
    [[nodiscard]] auto parse_pattern_atom() noexcept -> tether::ast::Pattern*;
    [[nodiscard]] auto parse_pattern_endpoint() noexcept -> tether::ast::Pattern*;
    [[nodiscard]] auto parse_struct_pattern_fields(std::uint32_t& count, std::uint32_t** names) noexcept -> tether::ast::Pattern**;
    [[nodiscard]] auto pattern_is_irrefutable(const tether::ast::Pattern* pattern) const noexcept -> bool;

    tether::core::BumpArena* arena_ = nullptr;
    tether::core::DiagSink* sink_ = nullptr;
    std::string_view source_;
    // The owning fallback interner for single-file construction; interner_
    // binds to the external interner when a program shares one so every
    // view and intern goes through the same identifier space.
    std::optional<tether::lexer::Interner> owned_interner_{};
    tether::lexer::Interner& interner_;
    tether::lexer::Lexer lexer_;
    Token current_{};
    Token peeked_{};
    bool has_peeked_ = false;
    bool pending_gt_ = false;
    bool arena_exhausted_ = false;
    bool depth_reported_ = false;
    bool capacity_reported_ = false;
    std::uint32_t depth_ = 0;
    std::uint32_t errors_ = 0;
};

}

// CEP:ID: PARSER-006
