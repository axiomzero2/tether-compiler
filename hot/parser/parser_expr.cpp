// CEP:FILE: hot/parser/parser_expr.cpp
// CEP:FILE-PARTNER: hot/parser/parser.cpp, hot/parser/parser_decls.cpp
// CEP:WHAT: Type, pattern, statement, and expression grammar of the parser: types and generic arguments, all pattern forms, blocks and control flow (if/match/loop/while/for/break/continue/return/defer/unsafe/scope), closures with explicit captures, the precedence-climbing expression core (TTH-002 section 12), postfix chains, literals with mandatory suffixes, and struct literals.
// CEP:WHY: TTH-002 sections 12 through 13 with the TTH-017 amendments fix a deterministic precedence lattice, explicit invalid nodes, and closed operator/attribute/effect vocabularies; the parser header assigns these productions to this translation unit (the header comments name parser_type/parser_stmt/parser_pattern.cpp, which do not exist as build units, so their productions live here).
// CEP:CLASS: CEP-0
// CEP:STATUS: complete
// CEP:FAILURE: every malformed form emits a parse_* diagnostic and yields an explicitly invalid node (expr_error / type_error / null pattern slot); chained equality/relational/range operators and compound assignments and `??` are rejected as reserved or grouping errors; recovery never fabricates valid semantics.
// CEP:ASSUMES: the core seeded the interner vocabulary so builtin spellings carry names.hpp ids; one token of lookahead suffices; arena capacity was reserved before parsing.
// CEP:COST: O(tokens) with a bounded precedence climb per expression; one arena bump per node; no heap, no exceptions, no virtual calls.
// CEP:EVIDENCE: tests/unit/parser/parser_test.cpp covers PAR-001..PAR-010, precedence and associativity, all pattern forms, closures, generic calls, labeled loops, struct-literal disambiguation, and recovery.

#include <cstddef>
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

namespace {

// Parser-local encodings for string and char literal suffixes stored in the
// high byte of Expr::literal_kind; numeric suffixes use the LiteralSuffix
// enumeration values directly. Sema has no names.hpp constants for these yet
// (contract gap noted in the W1-A report).
constexpr std::uint32_t k_suffix_str = 1U;
constexpr std::uint32_t k_suffix_bytes = 2U;
constexpr std::uint32_t k_suffix_cstr = 3U;
constexpr std::uint32_t k_suffix_char = 1U;

// Contextual statement keywords that are not lexer keywords (TTH-002 13.10).
constexpr std::uint32_t k_context_assert = 0x1U;
constexpr std::uint32_t k_context_assume = 0x2U;
constexpr std::uint32_t k_context_scope = 0x3U;

// Closure flag: `move |...|` transfers every mentioned capture (Expr::flags).
constexpr std::uint32_t k_closure_move_all = 0x10U;

// Self-terminating expression kinds need no trailing semicolon in blocks.
auto is_self_terminating(NodeKind kind) noexcept -> bool {
    return kind == NodeKind::expr_if || kind == NodeKind::expr_match
        || kind == NodeKind::expr_while || kind == NodeKind::expr_for
        || kind == NodeKind::expr_loop || kind == NodeKind::expr_unsafe
        || kind == NodeKind::expr_block || kind == NodeKind::expr_const_block;
}

// CEP:WHAT: Classifies tokens that can begin an expression, used for optional-value forms (return/break).
auto token_starts_expression(TokenKind kind) noexcept -> bool {
    return kind == TokenKind::identifier || kind == TokenKind::integer_literal
        || kind == TokenKind::float_literal || kind == TokenKind::char_literal
        || kind == TokenKind::string_literal || kind == TokenKind::bool_literal_true
        || kind == TokenKind::bool_literal_false || kind == TokenKind::null_literal
        || kind == TokenKind::paren_l || kind == TokenKind::bracket_l
        || kind == TokenKind::minus || kind == TokenKind::bang || kind == TokenKind::tilde
        || kind == TokenKind::star || kind == TokenKind::amp || kind == TokenKind::pipe
        || kind == TokenKind::or_or || kind == TokenKind::keyword_self
        || kind == TokenKind::keyword_move || kind == TokenKind::keyword_copy
        || kind == TokenKind::keyword_drop || kind == TokenKind::keyword_if
        || kind == TokenKind::keyword_match || kind == TokenKind::keyword_loop
        || kind == TokenKind::keyword_while || kind == TokenKind::keyword_unsafe
        || kind == TokenKind::keyword_const || kind == TokenKind::keyword_break
        || kind == TokenKind::keyword_continue || kind == TokenKind::keyword_return;
}

// CEP:WHAT: Maps an operator token to its TTH-002 section 12 precedence level; zero means not a binary operator.
// CEP:WHY: The precedence ladder postfix > unary > as > mul > add > shift > relational > equality > & > ^ > | > && > || is data, not nested branches. The level values mirror the private Parser constants in parser.hpp (kept in sync by the precedence tests).
// CEP:STATUS: complete
// CEP:FAILURE: none; assignment (2) and range (2) are handled by the caller before the lattice climb.
// CEP:ASSUMES: levels are even so +2 yields the next level for left associativity.
// CEP:COST: O(1) switch per operator token.
// CEP:EVIDENCE: precedence and associativity cases in tests/unit/parser/parser_test.cpp.
constexpr int k_level_assign = 2;
constexpr int k_level_or_or = 4;
constexpr int k_level_and_and = 6;
constexpr int k_level_bit_or = 8;
constexpr int k_level_bit_xor = 10;
constexpr int k_level_bit_and = 12;
constexpr int k_level_equality = 14;
constexpr int k_level_relational = 16;
constexpr int k_level_shift = 18;
constexpr int k_level_additive = 20;
constexpr int k_level_multiplicative = 22;
constexpr int k_level_cast = 24;

auto binary_precedence_for(TokenKind kind) noexcept -> int {
    switch (kind) {
    case TokenKind::assign: case TokenKind::dot_dot: case TokenKind::dot_dot_eq: return k_level_assign;
    case TokenKind::or_or: return k_level_or_or;
    case TokenKind::and_and: return k_level_and_and;
    case TokenKind::pipe: return k_level_bit_or;
    case TokenKind::caret: return k_level_bit_xor;
    case TokenKind::amp: return k_level_bit_and;
    case TokenKind::eq: case TokenKind::not_equal: return k_level_equality;
    case TokenKind::lt: case TokenKind::le: case TokenKind::gt: case TokenKind::ge: return k_level_relational;
    case TokenKind::shift_left: case TokenKind::shift_right: return k_level_shift;
    case TokenKind::plus: case TokenKind::minus: return k_level_additive;
    case TokenKind::star: case TokenKind::slash: case TokenKind::percent: return k_level_multiplicative;
    case TokenKind::keyword_as: return k_level_cast;
    default: return 0;
    }
}

// CEP:WHAT: Maps a binary operator token to its AST BinaryOp encoding.
auto binary_op_for(TokenKind kind) noexcept -> std::uint8_t {
    switch (kind) {
    case TokenKind::plus: return static_cast<std::uint8_t>(BinaryOp::add);
    case TokenKind::minus: return static_cast<std::uint8_t>(BinaryOp::sub);
    case TokenKind::star: return static_cast<std::uint8_t>(BinaryOp::mul);
    case TokenKind::slash: return static_cast<std::uint8_t>(BinaryOp::div);
    case TokenKind::percent: return static_cast<std::uint8_t>(BinaryOp::rem);
    case TokenKind::amp: return static_cast<std::uint8_t>(BinaryOp::bit_and);
    case TokenKind::pipe: return static_cast<std::uint8_t>(BinaryOp::bit_or);
    case TokenKind::caret: return static_cast<std::uint8_t>(BinaryOp::bit_xor);
    case TokenKind::shift_left: return static_cast<std::uint8_t>(BinaryOp::shl);
    case TokenKind::shift_right: return static_cast<std::uint8_t>(BinaryOp::shr);
    case TokenKind::lt: return static_cast<std::uint8_t>(BinaryOp::lt);
    case TokenKind::le: return static_cast<std::uint8_t>(BinaryOp::le);
    case TokenKind::gt: return static_cast<std::uint8_t>(BinaryOp::gt);
    case TokenKind::ge: return static_cast<std::uint8_t>(BinaryOp::ge);
    case TokenKind::eq: return static_cast<std::uint8_t>(BinaryOp::eq);
    case TokenKind::not_equal: return static_cast<std::uint8_t>(BinaryOp::not_equal);
    case TokenKind::and_and: return static_cast<std::uint8_t>(BinaryOp::and_and);
    default: return static_cast<std::uint8_t>(BinaryOp::or_or);
    }
}

// CEP:WHAT: Reports whether a token is a reserved compound assignment (TTH-017 section 16 rejects `+=` and friends).
auto is_compound_assign(TokenKind kind) noexcept -> bool {
    switch (kind) {
    case TokenKind::plus_assign: case TokenKind::minus_assign: case TokenKind::star_assign:
    case TokenKind::slash_assign: case TokenKind::percent_assign: case TokenKind::amp_assign:
    case TokenKind::pipe_assign: case TokenKind::caret_assign: case TokenKind::shift_left_assign:
    case TokenKind::shift_right_assign: return true;
    default: return false;
    }
}

// CEP:WHAT: Reports whether a token is a non-associative comparison or range operator (TTH-002 section 12).
auto is_non_associative(TokenKind kind) noexcept -> bool {
    return kind == TokenKind::eq || kind == TokenKind::not_equal
        || kind == TokenKind::lt || kind == TokenKind::le
        || kind == TokenKind::gt || kind == TokenKind::ge
        || kind == TokenKind::dot_dot || kind == TokenKind::dot_dot_eq;
}

// CEP:WHAT: Allocates one arena array of values (not pointers) for parallel capture arrays.
// CEP:WHY: Expr::capture_modes / capture_names are value arrays; NodeListBuilder::finish only produces pointer arrays.
// CEP:STATUS: complete
// CEP:FAILURE: returns null on arena exhaustion; callers report driver_capacity_exceeded once.
// CEP:ASSUMES: count fits the arena reservation.
// CEP:COST: one bump.
// CEP:EVIDENCE: closure and defer capture cases in the parser tests.
template <typename T>
auto allocate_value_array(BumpArena& arena, std::uint32_t count) noexcept -> T* {
    if (count == 0U) {
        return nullptr;
    }
    void* raw = arena.allocate(static_cast<std::size_t>(count) * sizeof(T), alignof(T));
    return static_cast<T*>(raw);
}

// CEP:WHAT: Arena-backed growable list of interned ids used by struct pattern field names.
// CEP:WHY: CEP-0 forbids std containers; pattern field names are variable length.
// CEP:STATUS: complete
// CEP:FAILURE: push returns false on arena exhaustion; finish returns null for an empty list.
// CEP:ASSUMES: same arena for cells and the finished array.
// CEP:COST: one 16-byte bump per push, one array per finish.
// CEP:EVIDENCE: struct-pattern cases in tests/unit/parser/parser_test.cpp.
struct IdListBuilder {
    struct Cell {
        std::uint32_t id = 0U;
        Cell* next = nullptr;
    };
    Cell* head_ = nullptr;
    Cell* tail_ = nullptr;
    std::uint32_t count_ = 0U;

    [[nodiscard]] auto count() const noexcept -> std::uint32_t { return count_; }

    auto push(BumpArena& arena, std::uint32_t id) noexcept -> bool {
        Cell* cell = static_cast<Cell*>(arena.allocate(sizeof(Cell), alignof(Cell)));
        if (cell == nullptr) {
            return false;
        }
        cell->id = id;
        cell->next = nullptr;
        if (tail_ == nullptr) {
            head_ = cell;
        } else {
            tail_->next = cell;
        }
        tail_ = cell;
        count_ += 1U;
        return true;
    }
    [[nodiscard]] auto finish(BumpArena& arena) noexcept -> std::uint32_t* {
        if (count_ == 0U) {
            return nullptr;
        }
        void* raw = arena.allocate(static_cast<std::size_t>(count_) * sizeof(std::uint32_t), alignof(std::uint32_t));
        if (raw == nullptr) {
            return nullptr;
        }
        std::uint32_t* out = static_cast<std::uint32_t*>(raw);
        Cell* cell = head_;
        for (std::uint32_t index = 0U; index < count_; ++index) {
            out[index] = cell->id;
            cell = cell->next;
        }
        return out;
    }
};

}

// ---------------------------------------------------------------------------
// Types.
// ---------------------------------------------------------------------------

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

// CEP:WHAT: Parses a `<...>` generic argument list, splitting `>>` on close.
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

// CEP:WHAT: Parses a comma-separated type list until a closing delimiter.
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

// ---------------------------------------------------------------------------
// Patterns.
// ---------------------------------------------------------------------------

// CEP:ID: PARSER-210
// CEP:WHAT: Parses one pattern: or-patterns (top level), literal and range patterns, tuple, struct with field patterns, enum paths with payload, reference and &mut patterns, wildcard, bindings, and `x @ pattern`.
// CEP:WHY: TTH-002 13.11 with the TTH-017 amendments fixes the closed pattern forms; ranges bind tighter than `|`.
// CEP:STATUS: complete
// CEP:FAILURE: an unknown start emits parse_invalid_pattern and returns null without consuming; range patterns over non-endpoints emit parse_invalid_pattern.
// CEP:ASSUMES: an inclusive range is encoded by Pattern::is_mut on pattern_range nodes (parser-local encoding, documented contract gap).
// CEP:COST: O(pattern tokens); recursion bounded by k_max_parse_depth.
// CEP:EVIDENCE: pattern-form cases in tests/unit/parser/parser_test.cpp.
auto Parser::parse_pattern() noexcept -> Pattern* {
    if (!enter_depth()) {
        return nullptr;
    }
    Pattern* pattern = parse_pattern_atom();
    if (pattern != nullptr && (current_.kind == TokenKind::dot_dot || current_.kind == TokenKind::dot_dot_eq)
        && (pattern->kind == NodeKind::pattern_literal || pattern->kind == NodeKind::pattern_path)) {
        const bool inclusive = current_.kind == TokenKind::dot_dot_eq;
        advance();
        Pattern* end = parse_pattern_endpoint();
        Pattern* range = make_node<Pattern>(NodeKind::pattern_range, pattern->range);
        if (range != nullptr) {
            range->left = pattern;
            range->right = end;
            range->is_mut = inclusive;
        }
        pattern = range;
    }
    while (pattern != nullptr && current_.kind == TokenKind::pipe) {
        advance();
        Pattern* right = parse_pattern_atom();
        if (right != nullptr && (current_.kind == TokenKind::dot_dot || current_.kind == TokenKind::dot_dot_eq)
            && (right->kind == NodeKind::pattern_literal || right->kind == NodeKind::pattern_path)) {
            const bool inclusive = current_.kind == TokenKind::dot_dot_eq;
            advance();
            Pattern* end = parse_pattern_endpoint();
            Pattern* range = make_node<Pattern>(NodeKind::pattern_range, right->range);
            if (range != nullptr) {
                range->left = right;
                range->right = end;
                range->is_mut = inclusive;
            }
            right = range;
        }
        Pattern* or_pattern = make_node<Pattern>(NodeKind::pattern_or, pattern->range);
        if (or_pattern == nullptr) {
            break;
        }
        or_pattern->left = pattern;
        or_pattern->right = right;
        pattern = or_pattern;
    }
    exit_depth();
    return pattern;
}

// CEP:ID: PARSER-211
// CEP:WHAT: Parses one pattern atom: wildcard, literal endpoints, tuple, reference, mut binding, identifier paths with variant payload / struct fields / `@` binding.
// CEP:STATUS: complete
// CEP:FAILURE: an unknown start emits parse_invalid_pattern and returns null without consuming (callers guarantee progress); malformed lists recover at their closing delimiter.
// CEP:ASSUMES: struct patterns and variant payloads consume their delimiters here; a single-element parenthesized pattern returns the inner pattern.
// CEP:COST: O(pattern tokens).
// CEP:EVIDENCE: pattern-form cases in the parser tests.
auto Parser::parse_pattern_atom() noexcept -> Pattern* {
    if (!enter_depth()) {
        return nullptr;
    }
    Pattern* pattern = nullptr;
    switch (current_.kind) {
    case TokenKind::keyword_underscore: {
        pattern = make_node<Pattern>(NodeKind::pattern_wildcard, current_.range);
        advance();
        break;
    }
    case TokenKind::paren_l: {
        const Token at = current_;
        advance();
        if (accept(TokenKind::paren_r)) {
            pattern = make_node<Pattern>(NodeKind::pattern_tuple, at.range);
            break;
        }
        Pattern* first = parse_pattern();
        if (!accept(TokenKind::comma)) {
            expect(TokenKind::paren_r, DiagId::parse_invalid_pattern);
            pattern = first;
            break;
        }
        NodeListBuilder fields;
        if (first != nullptr) {
            static_cast<void>(fields.push(*arena_, first));
        }
        while (!at_end() && current_.kind != TokenKind::paren_r) {
            Pattern* member = parse_pattern();
            if (member == nullptr || !fields.push(*arena_, member)) {
                report_capacity();
                break;
            }
            if (!accept(TokenKind::comma)) {
                break;
            }
        }
        expect(TokenKind::paren_r, DiagId::parse_invalid_pattern);
        pattern = make_node<Pattern>(NodeKind::pattern_tuple, at.range);
        if (pattern != nullptr) {
            pattern->fields = fields.finish<Pattern>(*arena_);
            pattern->field_count = fields.count();
            if (pattern->fields == nullptr && fields.count() > 0U) {
                report_capacity();
            }
        }
        break;
    }
    case TokenKind::amp: {
        const Token at = current_;
        advance();
        pattern = make_node<Pattern>(NodeKind::pattern_reference, at.range);
        if (pattern != nullptr) {
            pattern->is_mut = accept(TokenKind::keyword_mut);
            pattern->left = parse_pattern_atom();
        }
        break;
    }
    case TokenKind::keyword_mut: {
        const Token at = current_;
        advance();
        pattern = make_node<Pattern>(NodeKind::pattern_binding, at.range);
        if (pattern != nullptr) {
            pattern->is_mut = true;
            pattern->name_id = expect_identifier(DiagId::parse_invalid_pattern);
        }
        break;
    }
    case TokenKind::identifier: {
        const Token at = current_;
        std::uint32_t path_id = current_.text_id;
        advance();
        while (current_.kind == TokenKind::double_colon && peek().kind == TokenKind::identifier) {
            advance();
            path_id = make_joined_id(path_id, expect_identifier(DiagId::parse_invalid_pattern));
        }
        const bool is_path = at.range.begin.offset != 0U && path_id != at.text_id;
        if (current_.kind == TokenKind::at_sign) {
            advance();
            pattern = make_node<Pattern>(NodeKind::pattern_at, at.range);
            if (pattern != nullptr) {
                pattern->name_id = path_id;
                pattern->left = parse_pattern();
            }
            break;
        }
        if (current_.kind == TokenKind::paren_l) {
            advance();
            NodeListBuilder fields;
            while (!at_end() && current_.kind != TokenKind::paren_r) {
                Pattern* member = parse_pattern();
                if (member == nullptr || !fields.push(*arena_, member)) {
                    report_capacity();
                    break;
                }
                if (!accept(TokenKind::comma)) {
                    break;
                }
            }
            expect(TokenKind::paren_r, DiagId::parse_invalid_pattern);
            pattern = make_node<Pattern>(NodeKind::pattern_path, at.range);
            if (pattern != nullptr) {
                pattern->name_id = path_id;
                pattern->fields = fields.finish<Pattern>(*arena_);
                pattern->field_count = fields.count();
                if (pattern->fields == nullptr && fields.count() > 0U) {
                    report_capacity();
                }
            }
            break;
        }
        if (current_.kind == TokenKind::brace_l) {
            advance();
            pattern = make_node<Pattern>(NodeKind::pattern_struct, at.range);
            if (pattern != nullptr) {
                pattern->name_id = path_id;
                pattern->fields = parse_struct_pattern_fields(pattern->field_count, &pattern->field_names);
            }
            expect(TokenKind::brace_r, DiagId::parse_invalid_pattern);
            break;
        }
        pattern = make_node<Pattern>(is_path ? NodeKind::pattern_path : NodeKind::pattern_binding, at.range);
        if (pattern != nullptr) {
            pattern->name_id = path_id;
        }
        break;
    }
    case TokenKind::minus:
    case TokenKind::integer_literal:
    case TokenKind::float_literal:
    case TokenKind::char_literal:
    case TokenKind::string_literal:
    case TokenKind::bool_literal_true:
    case TokenKind::bool_literal_false:
    case TokenKind::null_literal:
        pattern = parse_pattern_endpoint();
        break;
    default:
        emit(DiagId::parse_invalid_pattern, current_);
        pattern = nullptr;
        break;
    }
    exit_depth();
    return pattern;
}

// CEP:WHAT: Parses a range or literal pattern endpoint: optionally negated literals and constant paths.
// CEP:STATUS: complete
// CEP:FAILURE: an unknown start emits parse_invalid_pattern and returns null without consuming.
// CEP:ASSUMES: negative endpoints keep the absolute value in integer_value with is_negative set.
// CEP:COST: O(endpoint tokens).
// CEP:EVIDENCE: range-pattern cases in the parser tests.
auto Parser::parse_pattern_endpoint() noexcept -> Pattern* {
    bool negative = false;
    if (current_.kind == TokenKind::minus) {
        negative = true;
        advance();
    }
    Pattern* pattern = nullptr;
    switch (current_.kind) {
    case TokenKind::integer_literal:
        pattern = make_node<Pattern>(NodeKind::pattern_literal, current_.range);
        if (pattern != nullptr) {
            pattern->integer_value = current_.integer_value;
            pattern->is_negative = negative;
        }
        advance();
        break;
    case TokenKind::float_literal:
        pattern = make_node<Pattern>(NodeKind::pattern_literal, current_.range);
        if (pattern != nullptr) {
            pattern->float_value = current_.float_value;
            pattern->is_negative = negative;
        }
        advance();
        break;
    case TokenKind::char_literal:
        pattern = make_node<Pattern>(NodeKind::pattern_literal, current_.range);
        if (pattern != nullptr) {
            pattern->char_value = current_.char_value;
        }
        advance();
        break;
    case TokenKind::string_literal:
        pattern = make_node<Pattern>(NodeKind::pattern_literal, current_.range);
        if (pattern != nullptr) {
            pattern->name_id = current_.text_id;
        }
        advance();
        break;
    case TokenKind::bool_literal_true:
    case TokenKind::bool_literal_false:
    case TokenKind::null_literal:
        // Bool and null endpoint patterns carry their truth value in
        // integer_value; the parser has no dedicated slot (documented gap).
        pattern = make_node<Pattern>(NodeKind::pattern_literal, current_.range);
        if (pattern != nullptr) {
            pattern->integer_value = current_.kind == TokenKind::bool_literal_true ? 1U : 0U;
        }
        advance();
        break;
    case TokenKind::identifier: {
        std::uint32_t path_id = current_.text_id;
        pattern = make_node<Pattern>(NodeKind::pattern_path, current_.range);
        advance();
        while (current_.kind == TokenKind::double_colon && peek().kind == TokenKind::identifier) {
            advance();
            path_id = make_joined_id(path_id, expect_identifier(DiagId::parse_invalid_pattern));
        }
        if (pattern != nullptr) {
            pattern->name_id = path_id;
        }
        break;
    }
    default:
        emit(DiagId::parse_invalid_pattern, current_);
        break;
    }
    return pattern;
}

// CEP:WHAT: Parses struct-pattern fields (`name`, `mut name`, or `name : pattern`) into parallel pattern and name arrays.
// CEP:STATUS: complete
// CEP:FAILURE: a malformed field emits parse_invalid_pattern and stops the list; the caller consumes the closing brace.
// CEP:ASSUMES: field shorthand becomes a binding pattern carrying the field name.
// CEP:COST: O(fields).
// CEP:EVIDENCE: struct-pattern case in the parser tests.
auto Parser::parse_struct_pattern_fields(std::uint32_t& count, std::uint32_t** names) noexcept -> Pattern** {
    count = 0U;
    *names = nullptr;
    NodeListBuilder patterns;
    IdListBuilder ids;
    while (!at_end() && current_.kind != TokenKind::brace_r) {
        bool is_mut = accept(TokenKind::keyword_mut);
        const std::uint32_t field_name = expect_identifier(DiagId::parse_invalid_pattern);
        Pattern* value = nullptr;
        if (accept(TokenKind::colon)) {
            value = parse_pattern();
        } else {
            value = make_node<Pattern>(NodeKind::pattern_binding, current_.range);
            if (value != nullptr) {
                value->name_id = field_name;
                value->is_mut = is_mut;
            }
        }
        if (value != nullptr) {
            static_cast<void>(patterns.push(*arena_, value));
        }
        static_cast<void>(ids.push(*arena_, field_name));
        if (!accept(TokenKind::comma)) {
            break;
        }
    }
    count = patterns.count();
    Pattern** fields = patterns.finish<Pattern>(*arena_);
    *names = ids.finish(*arena_);
    if ((fields == nullptr && count > 0U) || (*names == nullptr && count > 0U)) {
        report_capacity();
    }
    return fields;
}

// CEP:WHAT: Reports whether a pattern admits at least one value of its type (irrefutability for let bindings).
// CEP:STATUS: complete
// CEP:FAILURE: none; pure classification.
// CEP:ASSUMES: or-patterns are irrefutable when either side is; nested fields must all be irrefutable.
// CEP:COST: O(pattern size).
// CEP:EVIDENCE: let-with-pattern cases in the parser tests.
auto Parser::pattern_is_irrefutable(const Pattern* pattern) const noexcept -> bool {
    if (pattern == nullptr) {
        return false;
    }
    switch (pattern->kind) {
    case NodeKind::pattern_wildcard:
    case NodeKind::pattern_binding:
        return true;
    case NodeKind::pattern_or:
        return pattern_is_irrefutable(pattern->left) || pattern_is_irrefutable(pattern->right);
    case NodeKind::pattern_reference:
    case NodeKind::pattern_at:
        return pattern_is_irrefutable(pattern->left);
    case NodeKind::pattern_tuple:
    case NodeKind::pattern_struct: {
        for (std::uint32_t index = 0U; index < pattern->field_count; ++index) {
            if (!pattern_is_irrefutable(pattern->fields[index])) {
                return false;
            }
        }
        return true;
    }
    default:
        return false;
    }
}

// ---------------------------------------------------------------------------
// Blocks and statements.
// ---------------------------------------------------------------------------

// CEP:ID: PARSER-220
// CEP:WHAT: Parses a `{ ... }` block: statements plus an optional tail expression; self-terminating control-flow expressions need no semicolon.
// CEP:WHY: TTH-002 13.10 fixes the statement grammar; the tail expression is the block's value.
// CEP:STATUS: complete
// CEP:FAILURE: a missing brace emits parse_missing_block_brace; a non-terminated non-control expression emits parse_missing_semicolon and is kept as an expr_stmt; a no-progress parse emits parse_expected_token and advances one token to guarantee termination.
// CEP:ASSUMES: the depth bound bounds block nesting; struct literals are allowed anywhere in blocks (Rust-style statement rule, see parse_statement).
// CEP:COST: O(statements).
// CEP:EVIDENCE: block, PAR-005, and tail-expression cases in tests/unit/parser/parser_test.cpp.
// CEP:ID: PARSER-221
auto Parser::parse_block() noexcept -> Block* {
    if (!enter_depth()) {
        return nullptr;
    }
    const Token open = current_;
    if (!expect(TokenKind::brace_l, DiagId::parse_missing_block_brace)) {
        exit_depth();
        return nullptr;
    }
    Block* block = make_node<Block>(NodeKind::block, open.range);
    if (block == nullptr) {
        exit_depth();
        return nullptr;
    }
    NodeListBuilder statements;
    Expr* tail = nullptr;
    while (!at_end() && current_.kind != TokenKind::brace_r && !arena_exhausted_) {
        const std::uint32_t before_offset = current_.range.begin.offset;
        Node* stmt = parse_statement();
        if (stmt == nullptr) {
            if (!at_end() && current_.kind != TokenKind::brace_r) {
                emit(DiagId::parse_expected_token, current_);
                skip_to_recovery_point();
            }
            continue;
        }
        Expr* expr = is_expression(stmt->kind) && stmt->kind != NodeKind::expr_stmt
            ? static_cast<Expr*>(stmt) : nullptr;
        if (expr != nullptr && current_.kind == TokenKind::brace_r) {
            tail = expr;
            break;
        }
        if (expr != nullptr && !is_self_terminating(expr->kind)) {
            emit(DiagId::parse_missing_semicolon, current_);
            Expr* wrapper = make_node<Expr>(NodeKind::expr_stmt, expr->range);
            if (wrapper == nullptr) {
                report_capacity();
                break;
            }
            wrapper->lhs = expr;
            stmt = wrapper;
        }
        if (!statements.push(*arena_, stmt)) {
            report_capacity();
            break;
        }
        if (current_.range.begin.offset == before_offset) {
            emit(DiagId::parse_expected_token, current_);
            advance();
        }
    }
    block->range.end = current_.range.end;
    expect(TokenKind::brace_r, DiagId::parse_missing_block_brace);
    exit_depth();
    block->statements = statements.finish<Node>(*arena_);
    block->statement_count = statements.count();
    if (block->statements == nullptr && statements.count() > 0U) {
        report_capacity();
    }
    block->tail_expr = tail;
    return block;
}

// CEP:ID: PARSER-222
// CEP:WHAT: Parses one statement: let/const/static declarations (with `stack let` via parse_var_decl), assignment and expression statements, return, defer, break/continue with optional labels and values, assert/assume (contextual keywords), scope<'a> blocks, unsafe blocks, and the control-flow expressions.
// CEP:WHY: TTH-002 13.10/13.11 plus the TTH-017 binding decisions: `var` is reserved-rejected, compound assignments rejected, `assert`/`assume` are contextual statement heads, `scope<'a> { }` is a lifetime-scoped block.
// CEP:STATUS: complete
// CEP:FAILURE: every malformed form emits its rule-specific parse_* diagnostic; reserved forms emit parse_reserved_construct and mark the statement expr_error.
// CEP:ASSUMES: struct literals are allowed in statement position (deterministic rule documented on parse_struct_literal); match scrutinees and for iterables disallow them so `{` starts the body.
// CEP:COST: O(statement tokens).
// CEP:EVIDENCE: statement, label, scope, assert, and reserved-rejection cases in tests/unit/parser/parser_test.cpp.
auto Parser::parse_statement() noexcept -> Node* {
    AttributeList attributes = parse_attributes();
    // Labeled loops: 'outer: loop { ... }
    if (current_.kind == TokenKind::lifetime_quote && peek().kind == TokenKind::colon) {
        const std::uint32_t label = parse_loop_label();
        if (current_.kind == TokenKind::keyword_loop) {
            return parse_loop_expr(true, label);
        }
        emit(DiagId::parse_expected_token, current_);
        return make_error_expr();
    }
    switch (current_.kind) {
    case TokenKind::keyword_let:
        return parse_var_decl(attributes, false, false);
    case TokenKind::keyword_const:
        return parse_var_decl(attributes, true, false);
    case TokenKind::keyword_static:
        return parse_var_decl(attributes, false, true);
    case TokenKind::keyword_return: {
        Expr* expr = parse_return_expr();
        expect(TokenKind::semicolon, DiagId::parse_missing_semicolon);
        Expr* wrapper = make_node<Expr>(NodeKind::expr_stmt, expr != nullptr ? expr->range : current_.range);
        if (wrapper == nullptr) {
            return nullptr;
        }
        wrapper->lhs = expr;
        return wrapper;
    }
    case TokenKind::keyword_break: {
        Expr* expr = parse_break_expr();
        expect(TokenKind::semicolon, DiagId::parse_missing_semicolon);
        Expr* wrapper = make_node<Expr>(NodeKind::expr_stmt, expr != nullptr ? expr->range : current_.range);
        if (wrapper == nullptr) {
            return nullptr;
        }
        wrapper->lhs = expr;
        return wrapper;
    }
    case TokenKind::keyword_continue: {
        Expr* expr = parse_continue_expr();
        expect(TokenKind::semicolon, DiagId::parse_missing_semicolon);
        Expr* wrapper = make_node<Expr>(NodeKind::expr_stmt, expr != nullptr ? expr->range : current_.range);
        if (wrapper == nullptr) {
            return nullptr;
        }
        wrapper->lhs = expr;
        return wrapper;
    }
    case TokenKind::keyword_defer:
        return parse_defer_stmt();
    case TokenKind::keyword_if:
        return parse_if_expr();
    case TokenKind::keyword_match:
        return parse_match_expr();
    case TokenKind::keyword_loop:
        return parse_loop_expr(false, 0U);
    case TokenKind::keyword_while: {
        const Token at = current_;
        advance();
        expect(TokenKind::paren_l, DiagId::parse_expected_token);
        Expr* condition = parse_expression(k_prec_lowest, false);
        expect(TokenKind::paren_r, DiagId::parse_expected_token);
        Expr* expr = make_node<Expr>(NodeKind::expr_while, at.range);
        if (expr != nullptr) {
            expr->lhs = condition;
            expr->body = parse_block();
        } else {
            static_cast<void>(parse_block());
        }
        return expr;
    }
    case TokenKind::keyword_for: {
        const Token at = current_;
        advance();
        Expr* expr = make_node<Expr>(NodeKind::expr_for, at.range);
        if (expr == nullptr) {
            return nullptr;
        }
        expr->bind_pattern = parse_pattern();
        if (!expect(TokenKind::keyword_in, DiagId::parse_expected_token)) {
            return expr;
        }
        expr->lhs = parse_expression(k_prec_lowest, false);
        expr->body = parse_block();
        return expr;
    }
    case TokenKind::keyword_unsafe:
        return parse_unsafe_expr();
    case TokenKind::brace_l: {
        const Token at = current_;
        Block* body = parse_block();
        Expr* expr = make_node<Expr>(NodeKind::expr_block, at.range);
        if (expr != nullptr) {
            expr->body = body;
        }
        return expr;
    }
    case TokenKind::keyword_var: {
        emit(DiagId::parse_reserved_construct, current_);
        skip_to_recovery_point();
        return make_error_expr();
    }
    case TokenKind::identifier: {
        const std::string_view head = view(current_.text_id);
        if (head == "assert" || head == "assume") {
            const Token at = current_;
            const std::uint32_t kind_flag = head == "assert" ? k_context_assert : k_context_assume;
            advance();
            Expr* value = parse_expression(k_prec_lowest, false);
            expect(TokenKind::semicolon, DiagId::parse_missing_semicolon);
            Expr* wrapper = make_node<Expr>(NodeKind::expr_stmt, at.range);
            if (wrapper == nullptr) {
                return nullptr;
            }
            wrapper->lhs = value;
            wrapper->flags = kind_flag;
            wrapper->name_id = interner_.intern(head, *arena_);
            return wrapper;
        }
        if (head == "scope" && peek().kind == TokenKind::lt) {
            const Token at = current_;
            advance();
            if (!expect(TokenKind::lt, DiagId::parse_expected_token)) {
                return make_error_expr();
            }
            const std::uint32_t lifetime = parse_lifetime();
            expect_gt();
            Block* body = parse_block();
            Expr* expr = make_node<Expr>(NodeKind::expr_block, at.range);
            if (expr != nullptr) {
                expr->has_label = true;
                expr->label_id = lifetime;
                expr->body = body;
            }
            return expr;
        }
        break;
    }
    default:
        break;
    }
    // Expression statement (assignment handled inside the precedence climb).
    Expr* expr = parse_expression(k_prec_lowest, true);
    if (expr == nullptr) {
        return nullptr;
    }
    if (accept(TokenKind::semicolon)) {
        Expr* wrapper = make_node<Expr>(NodeKind::expr_stmt, expr->range);
        if (wrapper == nullptr) {
            return nullptr;
        }
        wrapper->lhs = expr;
        return wrapper;
    }
    return expr;
}

// CEP:ID: PARSER-223
// CEP:WHAT: Parses `if (condition) block [else block | else if ...]` with parenthesized conditions per the EBNF.
// CEP:STATUS: complete
// CEP:FAILURE: a missing paren or brace emits parse_expected_token or parse_missing_block_brace; the else-if chain is depth-bounded.
// CEP:ASSUMES: parenthesized conditions remove the struct-literal ambiguity by construction.
// CEP:COST: O(condition + blocks).
// CEP:EVIDENCE: if/else cases in the parser tests.
auto Parser::parse_if_expr() noexcept -> Expr* {
    if (!enter_depth()) {
        return make_error_expr();
    }
    const Token at = current_;
    advance();
    Expr* expr = make_node<Expr>(NodeKind::expr_if, at.range);
    if (expr == nullptr) {
        exit_depth();
        return nullptr;
    }
    expect(TokenKind::paren_l, DiagId::parse_expected_token);
    expr->lhs = parse_expression(k_prec_lowest, false);
    expect(TokenKind::paren_r, DiagId::parse_expected_token);
    expr->body = parse_block();
    if (accept(TokenKind::keyword_else)) {
        if (current_.kind == TokenKind::keyword_if) {
            expr->rhs = parse_if_expr();
        } else {
            const Token else_at = current_;
            Block* body = parse_block();
            Expr* else_expr = make_node<Expr>(NodeKind::expr_block, else_at.range);
            if (else_expr != nullptr) {
                else_expr->body = body;
            }
            expr->rhs = else_expr;
        }
    }
    exit_depth();
    return expr;
}

// CEP:ID: PARSER-224
// CEP:WHAT: Parses a match expression: scrutinee, `{`, arms with optional `if` guards and block bodies, subject to the soft arm cap.
// CEP:WHY: PAR-006 requires the incomplete-match diagnostic and recovery to the next arm.
// CEP:STATUS: complete
// CEP:FAILURE: a missing brace or arrow emits parse_incomplete_match; beyond k_match_arm_soft_cap emits parse_nested_limit; malformed arms recover via recover_match_arm.
// CEP:ASSUMES: the scrutinee is parsed without struct literals so `{` always starts the arms.
// CEP:COST: O(arms x arm size).
// CEP:EVIDENCE: PAR-006 and match-arm cases in the parser tests.
auto Parser::parse_match_expr() noexcept -> Expr* {
    if (!enter_depth()) {
        return make_error_expr();
    }
    const Token at = current_;
    advance();
    Expr* expr = make_node<Expr>(NodeKind::expr_match, at.range);
    if (expr == nullptr) {
        exit_depth();
        return nullptr;
    }
    expr->lhs = parse_expression(k_prec_lowest, false);
    if (!expect(TokenKind::brace_l, DiagId::parse_incomplete_match)) {
        exit_depth();
        return expr;
    }
    NodeListBuilder arms;
    while (!at_end() && current_.kind != TokenKind::brace_r && !arena_exhausted_) {
        if (arms.count() >= k_match_arm_soft_cap) {
            emit(DiagId::parse_nested_limit, current_);
            break;
        }
        MatchArm* arm = parse_match_arm();
        if (arm == nullptr) {
            recover_match_arm();
            continue;
        }
        if (!arms.push(*arena_, arm)) {
            report_capacity();
            break;
        }
    }
    expect(TokenKind::brace_r, DiagId::parse_incomplete_match);
    exit_depth();
    expr->arms = arms.finish<MatchArm>(*arena_);
    expr->arm_count = arms.count();
    if (expr->arms == nullptr && arms.count() > 0U) {
        report_capacity();
    }
    return expr;
}

// CEP:WHAT: Parses one match arm: pattern, optional `if` guard, `=>`, and block body.
// CEP:STATUS: complete
// CEP:FAILURE: a missing pattern or arrow emits parse_incomplete_match and returns null so the caller recovers.
// CEP:ASSUMES: the block body is wrapped in an expr_block node to fit MatchArm::body.
// CEP:COST: O(arm tokens).
// CEP:EVIDENCE: match-arm and guard cases in the parser tests.
auto Parser::parse_match_arm() noexcept -> MatchArm* {
    Pattern* pattern = parse_pattern();
    if (pattern == nullptr) {
        return nullptr;
    }
    MatchArm* arm = make_node<MatchArm>(NodeKind::module, pattern->range);
    if (arm == nullptr) {
        return nullptr;
    }
    arm->pattern = pattern;
    if (accept(TokenKind::keyword_if)) {
        arm->guard = parse_expression(k_prec_lowest, false);
    }
    if (!expect(TokenKind::fat_arrow, DiagId::parse_incomplete_match)) {
        return nullptr;
    }
    const Token body_at = current_;
    Block* body = parse_block();
    Expr* body_expr = make_node<Expr>(NodeKind::expr_block, body_at.range);
    if (body_expr != nullptr) {
        body_expr->body = body;
    }
    arm->body = body_expr;
    return arm;
}

// CEP:WHAT: Skips tokens to the next plausible match-arm boundary after a malformed arm.
// CEP:STATUS: complete
// CEP:FAILURE: stops at end of file or the closing brace; always consumes at least one token so the caller cannot loop.
// CEP:ASSUMES: pattern-start tokens mark arm starts; nested braces are left balanced to the enclosing parser.
// CEP:COST: O(skipped tokens).
// CEP:EVIDENCE: PAR-006 recovery case.
auto Parser::recover_match_arm() noexcept -> void {
    while (!at_end() && current_.kind != TokenKind::brace_r) {
        const TokenKind kind = current_.kind;
        advance();
        if (kind == TokenKind::identifier || kind == TokenKind::keyword_underscore
            || kind == TokenKind::integer_literal || kind == TokenKind::paren_l
            || kind == TokenKind::amp || kind == TokenKind::minus) {
            return;
        }
    }
}

// CEP:WHAT: Parses `loop` (optionally pre-labeled) into an expr_loop with its block body.
// CEP:STATUS: complete
// CEP:FAILURE: a missing body brace emits parse_missing_block_brace through parse_block.
// CEP:ASSUMES: loop contracts have no AST slot in 0.1 and are not accepted (documented gap).
// CEP:COST: O(body).
// CEP:EVIDENCE: labeled-loop case in the parser tests.
auto Parser::parse_loop_expr(bool has_label, std::uint32_t label_id) noexcept -> Expr* {
    const Token at = current_;
    advance();
    Expr* expr = make_node<Expr>(NodeKind::expr_loop, at.range);
    if (expr == nullptr) {
        return nullptr;
    }
    expr->has_label = has_label;
    expr->label_id = label_id;
    expr->body = parse_block();
    return expr;
}

// CEP:WHAT: Parses an `'outer:` loop label and canonicalizes the name.
// CEP:STATUS: complete
// CEP:FAILURE: a missing colon emits parse_expected_token and returns the name id anyway.
// CEP:ASSUMES: the caller checked lifetime_quote + colon with its one-token lookahead.
// CEP:COST: O(1).
// CEP:EVIDENCE: labeled-loop case.
auto Parser::parse_loop_label() noexcept -> std::uint32_t {
    const std::uint32_t id = canonical_lifetime_id(view(current_.text_id), current_.text_id);
    advance();
    expect(TokenKind::colon, DiagId::parse_expected_token);
    return id;
}

// CEP:WHAT: Parses `break [label] [value]` with an optional loop label and break value.
// CEP:STATUS: complete
// CEP:FAILURE: the caller consumes the terminating semicolon; no value means the loop breaks with unit.
// CEP:ASSUMES: a label is a lifetime quote directly after the keyword.
// CEP:COST: O(break tokens).
// CEP:EVIDENCE: labeled-break case in the parser tests.
auto Parser::parse_break_expr() noexcept -> Expr* {
    const Token at = current_;
    advance();
    Expr* expr = make_node<Expr>(NodeKind::expr_break, at.range);
    if (expr == nullptr) {
        return nullptr;
    }
    if (current_.kind == TokenKind::lifetime_quote) {
        expr->label_id = canonical_lifetime_id(view(current_.text_id), current_.text_id);
        expr->has_label = true;
        advance();
    }
    if (token_starts_expression(current_.kind)) {
        expr->rhs = parse_expression(k_prec_lowest, true);
    }
    return expr;
}

// CEP:WHAT: Parses `continue [label]`.
// CEP:STATUS: complete
// CEP:FAILURE: the caller consumes the terminating semicolon.
// CEP:COST: O(1).
// CEP:EVIDENCE: labeled-continue case in the parser tests.
auto Parser::parse_continue_expr() noexcept -> Expr* {
    const Token at = current_;
    advance();
    Expr* expr = make_node<Expr>(NodeKind::expr_continue, at.range);
    if (expr != nullptr && current_.kind == TokenKind::lifetime_quote) {
        expr->label_id = canonical_lifetime_id(view(current_.text_id), current_.text_id);
        expr->has_label = true;
        advance();
    }
    return expr;
}

// CEP:WHAT: Parses `return [expr]`; a bare return carries no operand and means unit.
// CEP:STATUS: complete
// CEP:FAILURE: the caller consumes the terminating semicolon.
// CEP:ASSUMES: an expression follows only when the next token starts one.
// CEP:COST: O(returned expression).
// CEP:EVIDENCE: bare-return case in the parser tests.
auto Parser::parse_return_expr() noexcept -> Expr* {
    const Token at = current_;
    advance();
    Expr* expr = make_node<Expr>(NodeKind::expr_return, at.range);
    if (expr != nullptr && token_starts_expression(current_.kind)) {
        expr->rhs = parse_expression(k_prec_lowest, true);
    }
    return expr;
}

// CEP:WHAT: Parses `defer [captures] expression ;` into a DeferStmt with its capture arrays.
// CEP:STATUS: complete
// CEP:FAILURE: a missing semicolon emits parse_missing_semicolon; capture-list failures surface through the list parser.
// CEP:ASSUMES: the bracket capture form is unambiguous directly after the defer keyword.
// CEP:COST: O(captures + action).
// CEP:EVIDENCE: defer-capture case in the parser tests.
auto Parser::parse_defer_stmt() noexcept -> Node* {
    const Token at = current_;
    advance();
    DeferStmt* stmt = make_node<DeferStmt>(NodeKind::defer_stmt, at.range);
    if (stmt == nullptr) {
        return nullptr;
    }
    if (current_.kind == TokenKind::bracket_l) {
        const CaptureList captures = parse_capture_list();
        stmt->capture_modes = captures.modes;
        stmt->capture_names = captures.names;
        stmt->capture_count = captures.count;
    }
    stmt->action = parse_expression(k_prec_lowest, true);
    expect(TokenKind::semicolon, DiagId::parse_missing_semicolon);
    return stmt;
}

// CEP:ID: PARSER-225
// CEP:WHAT: Parses an unsafe block with optional authority: unsafe, unsafe(memory), unsafe(hardware), unsafe(privileged); the authority index rides Expr::literal_kind.
// CEP:WHY: TTH-010 names the three authorities; names.hpp fixes the index encoding for sema.
// CEP:STATUS: complete
// CEP:FAILURE: an unknown authority emits parse_expected_token and the block keeps the bare authority; a missing body brace emits parse_missing_block_brace.
// CEP:ASSUMES: the authority word is an identifier compared by text.
// CEP:COST: O(block).
// CEP:EVIDENCE: unsafe-authority cases in the parser tests.
auto Parser::parse_unsafe_expr() noexcept -> Expr* {
    const Token at = current_;
    advance();
    Expr* expr = make_node<Expr>(NodeKind::expr_unsafe, at.range);
    std::uint32_t authority = builtin::kUnsafeAuthorityBare;
    if (current_.kind == TokenKind::paren_l) {
        advance();
        if (current_.kind == TokenKind::identifier) {
            const std::string_view word = view(current_.text_id);
            authority = word == "memory" ? builtin::kUnsafeAuthorityMemory
                : word == "hardware" ? builtin::kUnsafeAuthorityHardware
                : word == "privileged" ? builtin::kUnsafeAuthorityPrivileged
                : builtin::kUnsafeAuthorityBare;
            if (authority == builtin::kUnsafeAuthorityBare) {
                emit(DiagId::parse_expected_token, current_);
            }
        } else {
            emit(DiagId::parse_expected_token, current_);
        }
        expect(TokenKind::paren_r, DiagId::parse_expected_token);
    }
    if (expr != nullptr) {
        expr->literal_kind = authority;
        expr->body = parse_block();
    } else {
        static_cast<void>(parse_block());
    }
    return expr;
}

// CEP:WHAT: Parses a `const { ... }` compile-time block.
// CEP:STATUS: complete
// CEP:FAILURE: a missing body brace emits parse_missing_block_brace through parse_block.
// CEP:ASSUMES: the caller checked const + brace with its one-token lookahead.
// CEP:COST: O(block).
// CEP:EVIDENCE: const-block case in the parser tests.
auto Parser::parse_const_block_expr() noexcept -> Expr* {
    const Token at = current_;
    advance();
    Expr* expr = make_node<Expr>(NodeKind::expr_const_block, at.range);
    if (expr != nullptr) {
        expr->body = parse_block();
    } else {
        static_cast<void>(parse_block());
    }
    return expr;
}

// ---------------------------------------------------------------------------
// Expressions.
// ---------------------------------------------------------------------------

// CEP:ID: PARSER-230
// CEP:WHAT: Precedence-climbing expression core (TTH-002 section 12): right-associative assignment and unary chains, left-associative lattice, `as` casts, ranges, non-associative equality/relational/range with chaining rejection, and reserved compound assignments and `??`.
// CEP:WHY: Deterministic associativity is a conformance obligation; chained comparisons and compound assignment are parse_invalid_operator_grouping and parse_reserved_construct.
// CEP:STATUS: complete
// CEP:FAILURE: chained non-associative operators and reserved operators emit their diagnostic and return an expr_error spanning the rejected chain; the recursion is depth-bounded.
// CEP:ASSUMES: allow_struct_literal flows to the primary parser; ranges bind at assignment level with a tightly bound right side.
// CEP:COST: O(expression tokens); one node per operator.
// CEP:EVIDENCE: precedence, associativity, chained-comparison, and compound-assignment cases in tests/unit/parser/parser_test.cpp.
auto Parser::parse_expression(int min_precedence, bool allow_struct_literal) noexcept -> Expr* {
    if (!enter_depth()) {
        return make_error_expr();
    }
    Expr* left = parse_unary(allow_struct_literal);
    if (left == nullptr) {
        exit_depth();
        return nullptr;
    }
    bool saw_non_associative = false;
    for (;;) {
        const TokenKind kind = current_.kind;
        if (is_compound_assign(kind) || kind == TokenKind::question_question) {
            const Token at = current_;
            emit(DiagId::parse_reserved_construct, at);
            advance();
            static_cast<void>(parse_expression(k_prec_assign, false));
            Expr* error = make_error_expr();
            if (error != nullptr) {
                error->range.begin = left->range.begin;
            }
            exit_depth();
            return error;
        }
        const int precedence = binary_precedence_for(kind);
        if (precedence == 0 || precedence < min_precedence) {
            break;
        }
        const Token at = current_;
        if (is_non_associative(kind)) {
            if (saw_non_associative) {
                emit(DiagId::parse_invalid_operator_grouping, at);
                advance();
                static_cast<void>(parse_expression(precedence + 2, false));
                Expr* error = make_error_expr();
                if (error != nullptr) {
                    error->range.begin = left->range.begin;
                }
                exit_depth();
                return error;
            }
            saw_non_associative = true;
        }
        advance();
        if (kind == TokenKind::keyword_as) {
            TypeExpr* target = parse_type_expr();
            Expr* cast = make_node<Expr>(NodeKind::expr_cast, at.range);
            if (cast == nullptr) {
                exit_depth();
                return left;
            }
            cast->lhs = left;
            cast->as_type = target;
            left = cast;
            continue;
        }
        if (kind == TokenKind::assign) {
            Expr* right = parse_expression(k_prec_assign, allow_struct_literal);
            Expr* assign = make_node<Expr>(NodeKind::expr_assign, at.range);
            if (assign == nullptr) {
                exit_depth();
                return left;
            }
            assign->lhs = left;
            assign->rhs = right;
            left = assign;
            continue;
        }
        if (kind == TokenKind::dot_dot || kind == TokenKind::dot_dot_eq) {
            Expr* range = parse_range_expr(left, kind == TokenKind::dot_dot_eq);
            if (range == nullptr) {
                exit_depth();
                return left;
            }
            left = range;
            continue;
        }
        Expr* right = parse_expression(precedence + 2, allow_struct_literal);
        Expr* binary = make_node<Expr>(NodeKind::expr_binary, at.range);
        if (binary == nullptr || right == nullptr) {
            exit_depth();
            return left;
        }
        binary->lhs = left;
        binary->rhs = right;
        binary->binary_op = binary_op_for(kind);
        left = binary;
    }
    exit_depth();
    return left;
}

// CEP:ID: PARSER-231
// CEP:WHAT: Parses prefix operators: negation, logical not, bitwise-not (collapsed onto UnaryOp::not_, documented gap), dereference, shared and mutable address-of, and move.
// CEP:WHY: Unary operators are right-associative by recursion (TTH-002 section 12).
// CEP:STATUS: complete
// CEP:FAILURE: an operand error propagates as an expr_unary over an expr_error subtree; unknown starts fall through to postfix.
// CEP:ASSUMES: `& mut` maps onto Expr::is_mut; there is no distinct bitwise-not op in the AST.
// CEP:COST: O(1) per prefix.
// CEP:EVIDENCE: right-associative unary and &mut cases in the parser tests.
auto Parser::parse_unary(bool allow_struct_literal) noexcept -> Expr* {
    if (!enter_depth()) {
        return make_error_expr();
    }
    Expr* expr = nullptr;
    std::uint8_t op = 0U;
    switch (current_.kind) {
    case TokenKind::minus:
        op = static_cast<std::uint8_t>(UnaryOp::neg);
        break;
    case TokenKind::bang:
    case TokenKind::tilde:
        op = static_cast<std::uint8_t>(UnaryOp::not_);
        break;
    case TokenKind::star:
        op = static_cast<std::uint8_t>(UnaryOp::deref);
        break;
    case TokenKind::amp:
        op = static_cast<std::uint8_t>(UnaryOp::addr_of);
        break;
    case TokenKind::keyword_move:
        op = static_cast<std::uint8_t>(UnaryOp::move_);
        break;
    default:
        expr = parse_postfix(allow_struct_literal);
        exit_depth();
        return expr;
    }
    const Token at = current_;
    advance();
    expr = make_node<Expr>(NodeKind::expr_unary, at.range);
    if (expr != nullptr) {
        expr->unary_op = op;
        expr->is_mut = op == static_cast<std::uint8_t>(UnaryOp::addr_of) && accept(TokenKind::keyword_mut);
        expr->lhs = parse_unary(allow_struct_literal);
    } else {
        static_cast<void>(parse_unary(allow_struct_literal));
    }
    exit_depth();
    return expr;
}

// CEP:ID: PARSER-232
// CEP:WHAT: Parses postfix chains: calls, index, field and method access, `::<T>` generic arguments (single colon pair), `?` propagation, and reserved `??`.
// CEP:WHY: Postfix binds tighter than every prefix operator; `?` wraps its operand in expr_question.
// CEP:STATUS: complete
// CEP:FAILURE: `??` emits parse_reserved_construct and returns an expr_error; malformed delimiters emit parse_expected_token.
// CEP:ASSUMES: generic argument lists ride Expr::as_type for sema's check_generic_arguments.
// CEP:COST: O(chain length).
// CEP:EVIDENCE: generic-call and question-propagation cases in the parser tests.
auto Parser::parse_postfix(bool allow_struct_literal) noexcept -> Expr* {
    Expr* expr = parse_primary(allow_struct_literal);
    if (expr == nullptr) {
        return nullptr;
    }
    for (;;) {
        switch (current_.kind) {
        case TokenKind::paren_l: {
            const Token at = current_;
            std::uint32_t count = 0U;
            Expr** args = parse_call_args(count);
            Expr* call = make_node<Expr>(NodeKind::expr_call, at.range);
            if (call == nullptr) {
                return expr;
            }
            call->callee = expr;
            call->args = args;
            call->arg_count = count;
            expr = call;
            break;
        }
        case TokenKind::bracket_l: {
            const Token at = current_;
            advance();
            Expr* index = parse_expression(k_prec_lowest, true);
            expect(TokenKind::bracket_r, DiagId::parse_expected_token);
            Expr* node = make_node<Expr>(NodeKind::expr_index, at.range);
            if (node == nullptr) {
                return expr;
            }
            node->lhs = expr;
            node->rhs = index;
            expr = node;
            break;
        }
        case TokenKind::dot: {
            const Token at = current_;
            advance();
            const std::uint32_t name = expect_identifier(DiagId::parse_expected_token);
            if (current_.kind == TokenKind::paren_l) {
                std::uint32_t count = 0U;
                Expr** args = parse_call_args(count);
                Expr* method = make_node<Expr>(NodeKind::expr_method_call, at.range);
                if (method == nullptr) {
                    return expr;
                }
                method->callee = expr;
                method->name_id = name;
                method->args = args;
                method->arg_count = count;
                expr = method;
            } else {
                Expr* field = make_node<Expr>(NodeKind::expr_field, at.range);
                if (field == nullptr) {
                    return expr;
                }
                field->lhs = expr;
                field->name_id = name;
                expr = field;
            }
            break;
        }
        case TokenKind::double_colon: {
            if (peek().kind != TokenKind::lt) {
                return expr;
            }
            advance();
            std::uint32_t count = 0U;
            TypeExpr** args = parse_generic_argument_list(count);
            TypeExpr* argument_list = make_node<TypeExpr>(NodeKind::type_generic, current_.range);
            if (argument_list != nullptr) {
                argument_list->args = args;
                argument_list->arg_count = count;
            }
            expr->as_type = argument_list;
            break;
        }
        case TokenKind::question: {
            const Token at = current_;
            advance();
            Expr* propagated = make_node<Expr>(NodeKind::expr_question, at.range);
            if (propagated == nullptr) {
                return expr;
            }
            propagated->lhs = expr;
            expr = propagated;
            break;
        }
        case TokenKind::question_question: {
            emit(DiagId::parse_reserved_construct, current_);
            advance();
            Expr* error = make_error_expr();
            if (error != nullptr) {
                error->range.begin = expr->range.begin;
            }
            return error;
        }
        default:
            return expr;
        }
    }
}

// CEP:ID: PARSER-233
// CEP:WHAT: Parses primary expressions: literals with mandatory suffixes, self, copy/drop intrinsics, unsafe/const blocks, control flow, closures, tuples/parens, arrays, and identifier paths with struct literals.
// CEP:WHY: The primary layer decides the struct-literal ambiguity and anchors every postfix chain.
// CEP:STATUS: complete
// CEP:FAILURE: an unknown start emits parse_expected_token and returns expr_error without consuming structural delimiters (callers guarantee progress).
// CEP:ASSUMES: struct literals parse only when allow_struct_literal is set (see parse_struct_literal for the deterministic rule).
// CEP:COST: O(1) dispatch plus the chosen form.
// CEP:EVIDENCE: literal, path, tuple, array, and control-flow cases in the parser tests.
auto Parser::parse_primary(bool allow_struct_literal) noexcept -> Expr* {
    if (!enter_depth()) {
        return make_error_expr();
    }
    Expr* expr = nullptr;
    switch (current_.kind) {
    case TokenKind::integer_literal:
    case TokenKind::float_literal:
    case TokenKind::char_literal:
    case TokenKind::string_literal:
    case TokenKind::bool_literal_true:
    case TokenKind::bool_literal_false:
    case TokenKind::null_literal:
        expr = parse_literal_expr(current_);
        break;
    case TokenKind::keyword_self:
        expr = parse_self_expr();
        break;
    case TokenKind::keyword_copy:
        expr = parse_copy_drop_expr(true);
        break;
    case TokenKind::keyword_drop:
        expr = parse_copy_drop_expr(false);
        break;
    case TokenKind::keyword_unsafe:
        expr = parse_unsafe_expr();
        break;
    case TokenKind::keyword_const:
        if (peek().kind == TokenKind::brace_l) {
            expr = parse_const_block_expr();
        } else {
            emit(DiagId::parse_expected_token, current_);
            expr = make_error_expr();
        }
        break;
    case TokenKind::keyword_if:
        expr = parse_if_expr();
        break;
    case TokenKind::keyword_match:
        expr = parse_match_expr();
        break;
    case TokenKind::keyword_loop:
        expr = parse_loop_expr(false, 0U);
        break;
    case TokenKind::keyword_break:
        expr = parse_break_expr();
        break;
    case TokenKind::keyword_continue:
        expr = parse_continue_expr();
        break;
    case TokenKind::keyword_return:
        expr = parse_return_expr();
        break;
    case TokenKind::keyword_move:
        if (peek().kind == TokenKind::or_or || peek().kind == TokenKind::pipe) {
            expr = parse_closure_expr();
        } else {
            expr = parse_unary(allow_struct_literal);
        }
        break;
    case TokenKind::pipe:
    case TokenKind::or_or:
        expr = parse_closure_expr();
        break;
    case TokenKind::paren_l:
        expr = parse_tuple_or_paren();
        break;
    case TokenKind::bracket_l:
        expr = parse_array_expr();
        break;
    case TokenKind::identifier: {
        const Token at = current_;
        std::uint32_t path_id = current_.text_id;
        advance();
        while (current_.kind == TokenKind::double_colon && peek().kind == TokenKind::identifier) {
            advance();
            path_id = make_joined_id(path_id, expect_identifier(DiagId::parse_expected_token));
        }
        expr = make_node<Expr>(NodeKind::expr_path, at.range);
        if (expr != nullptr) {
            expr->name_id = path_id;
            if (allow_struct_literal && current_.kind == TokenKind::brace_l) {
                expr = parse_struct_literal(expr);
            }
        }
        break;
    }
    default:
        emit(DiagId::parse_expected_token, current_);
        expr = make_error_expr();
        break;
    }
    exit_depth();
    return expr;
}

// CEP:ID: PARSER-234
// CEP:WHAT: Builds a literal expression from one token and enforces the mandatory string/char suffix forms (`_str`, `_bytes`, `_cstr`, `_char); numeric suffixes arrive from the lexer's closed set.
// CEP:WHY: TTH-003 forbids untyped literals; the literal_kind encoding is base | suffix << 8 per names.hpp.
// CEP:STATUS: complete
// CEP:FAILURE: a missing or unknown string/char suffix emits parse_invalid_literal_suffix and the literal keeps suffix zero.
// CEP:ASSUMES: the caller passes the current token and this function advances past it.
// CEP:COST: O(1) plus suffix text compare.
// CEP:EVIDENCE: literal-suffix cases in tests/unit/parser/parser_test.cpp.
auto Parser::parse_literal_expr(Token token) noexcept -> Expr* {
    advance();
    std::uint32_t base = builtin::kLiteralBaseInteger;
    std::uint32_t suffix = 0U;
    switch (token.kind) {
    case TokenKind::integer_literal:
        base = builtin::kLiteralBaseInteger;
        suffix = static_cast<std::uint32_t>(token.suffix);
        break;
    case TokenKind::float_literal:
        base = builtin::kLiteralBaseFloat;
        suffix = static_cast<std::uint32_t>(token.suffix);
        break;
    case TokenKind::char_literal:
        base = builtin::kLiteralBaseChar;
        if (current_.kind == TokenKind::identifier && view(current_.text_id) == "_char") {
            suffix = k_suffix_char;
            advance();
        } else {
            emit(DiagId::parse_invalid_literal_suffix, current_);
        }
        break;
    case TokenKind::string_literal:
        base = builtin::kLiteralBaseString;
        if (current_.kind == TokenKind::identifier) {
            const std::string_view name = view(current_.text_id);
            if (name == "_str") {
                suffix = k_suffix_str;
                advance();
            } else if (name == "_bytes") {
                suffix = k_suffix_bytes;
                advance();
            } else if (name == "_cstr") {
                suffix = k_suffix_cstr;
                advance();
            } else {
                emit(DiagId::parse_invalid_literal_suffix, current_);
            }
        } else {
            emit(DiagId::parse_invalid_literal_suffix, current_);
        }
        break;
    case TokenKind::bool_literal_true:
        base = builtin::kLiteralBaseTrue;
        break;
    case TokenKind::bool_literal_false:
        base = builtin::kLiteralBaseFalse;
        break;
    default:
        base = builtin::kLiteralBaseNull;
        break;
    }
    Expr* expr = make_node<Expr>(NodeKind::expr_literal, token.range);
    if (expr == nullptr) {
        return nullptr;
    }
    expr->literal_kind = base | (suffix << builtin::kLiteralKindShift);
    // The value members share one union; only the base-appropriate member is set.
    if (base == builtin::kLiteralBaseInteger) {
        expr->integer_value = token.integer_value;
    } else if (base == builtin::kLiteralBaseFloat) {
        expr->float_value = token.float_value;
    } else if (base == builtin::kLiteralBaseChar) {
        expr->char_value = token.char_value;
    }
    return expr;
}

// CEP:WHAT: Parses a call argument list with optional trailing commas.
// CEP:STATUS: complete
// CEP:FAILURE: a missing closing paren emits parse_expected_token; argument errors stop the list.
// CEP:ASSUMES: the caller saw the opening paren; this function consumes both delimiters.
// CEP:COST: O(arguments).
// CEP:EVIDENCE: call and generic-call cases.
auto Parser::parse_call_args(std::uint32_t& count) noexcept -> Expr** {
    count = 0U;
    if (!expect(TokenKind::paren_l, DiagId::parse_expected_token)) {
        return nullptr;
    }
    NodeListBuilder builder;
    while (!at_end() && current_.kind != TokenKind::paren_r) {
        Expr* argument = parse_expression(k_prec_lowest, true);
        if (argument == nullptr || !builder.push(*arena_, argument)) {
            report_capacity();
            break;
        }
        if (!accept(TokenKind::comma)) {
            break;
        }
    }
    expect(TokenKind::paren_r, DiagId::parse_expected_token);
    count = builder.count();
    Expr** args = builder.finish<Expr>(*arena_);
    if (args == nullptr && count > 0U) {
        report_capacity();
    }
    return args;
}

// CEP:ID: PARSER-235
// CEP:WHAT: Parses a struct literal `Path { field: expr, ... }` after its path was consumed.
// CEP:WHY: The deterministic statement-position rule: brace-literals attach to a preceding path in expression contexts (initializers, arguments, tails); match scrutinees and for iterables pass allow_struct_literal=false so `{` always starts the body — `if`/`while` conditions are parenthesized by the EBNF and therefore never ambiguous.
// CEP:STATUS: complete
// CEP:FAILURE: a missing field name or brace emits parse_expected_token or parse_missing_block_brace; shorthand fields become identifier expressions.
// CEP:ASSUMES: each initializer value carries its field name in Expr::name_id (parser-local encoding, documented gap).
// CEP:COST: O(fields).
// CEP:EVIDENCE: struct-literal and disambiguation cases in tests/unit/parser/parser_test.cpp.
auto Parser::parse_struct_literal(Expr* path_expr) noexcept -> Expr* {
    const Token at = current_;
    Expr* literal = make_node<Expr>(NodeKind::expr_struct, at.range);
    if (literal == nullptr) {
        return nullptr;
    }
    literal->callee = path_expr;
    if (!expect(TokenKind::brace_l, DiagId::parse_missing_block_brace)) {
        return literal;
    }
    NodeListBuilder values;
    while (!at_end() && current_.kind != TokenKind::brace_r) {
        const std::uint32_t field_name = expect_identifier(DiagId::parse_expected_token);
        Expr* value = nullptr;
        if (accept(TokenKind::colon)) {
            value = parse_expression(k_prec_lowest, true);
        } else {
            value = make_node<Expr>(NodeKind::expr_ident, current_.range);
            if (value != nullptr) {
                value->name_id = field_name;
            }
        }
        if (value != nullptr) {
            value->name_id = field_name;
            static_cast<void>(values.push(*arena_, value));
        }
        if (!accept(TokenKind::comma)) {
            break;
        }
    }
    expect(TokenKind::brace_r, DiagId::parse_missing_block_brace);
    literal->args = values.finish<Expr>(*arena_);
    literal->arg_count = values.count();
    if (literal->args == nullptr && values.count() > 0U) {
        report_capacity();
    }
    return literal;
}

// CEP:WHAT: Parses `()`, `(expr)`, or `(a, b, ...)` into a unit literal, the inner expression, or a tuple.
// CEP:STATUS: complete
// CEP:FAILURE: a missing closing paren emits parse_expected_token.
// CEP:ASSUMES: unit is encoded as literal base kLiteralBaseUnit.
// CEP:COST: O(elements).
// CEP:EVIDENCE: tuple and unit cases in the parser tests.
auto Parser::parse_tuple_or_paren() noexcept -> Expr* {
    const Token at = current_;
    advance();
    if (accept(TokenKind::paren_r)) {
        Expr* unit = make_node<Expr>(NodeKind::expr_literal, at.range);
        if (unit != nullptr) {
            unit->literal_kind = builtin::kLiteralBaseUnit << builtin::kLiteralKindShift;
        }
        return unit;
    }
    Expr* first = parse_expression(k_prec_lowest, true);
    if (!accept(TokenKind::comma)) {
        expect(TokenKind::paren_r, DiagId::parse_expected_token);
        return first;
    }
    NodeListBuilder members;
    if (first != nullptr) {
        static_cast<void>(members.push(*arena_, first));
    }
    while (!at_end() && current_.kind != TokenKind::paren_r) {
        Expr* member = parse_expression(k_prec_lowest, true);
        if (member == nullptr || !members.push(*arena_, member)) {
            report_capacity();
            break;
        }
        if (!accept(TokenKind::comma)) {
            break;
        }
    }
    expect(TokenKind::paren_r, DiagId::parse_expected_token);
    Expr* tuple = make_node<Expr>(NodeKind::expr_tuple, at.range);
    if (tuple != nullptr) {
        tuple->args = members.finish<Expr>(*arena_);
        tuple->arg_count = members.count();
        if (tuple->args == nullptr && members.count() > 0U) {
            report_capacity();
        }
    }
    return tuple;
}

// CEP:WHAT: Parses `[a, b, ...]` array expressions with optional trailing commas.
// CEP:STATUS: complete
// CEP:FAILURE: a missing closing bracket emits parse_expected_token.
// CEP:ASSUMES: repeat syntax (`[e; n]`) is not in the 0.1 grammar and is rejected as a malformed element.
// CEP:COST: O(elements).
// CEP:EVIDENCE: array-expression case in the parser tests.
auto Parser::parse_array_expr() noexcept -> Expr* {
    const Token at = current_;
    advance();
    NodeListBuilder members;
    while (!at_end() && current_.kind != TokenKind::bracket_r) {
        Expr* member = parse_expression(k_prec_lowest, true);
        if (member == nullptr || !members.push(*arena_, member)) {
            report_capacity();
            break;
        }
        if (!accept(TokenKind::comma)) {
            break;
        }
    }
    expect(TokenKind::bracket_r, DiagId::parse_expected_token);
    Expr* array = make_node<Expr>(NodeKind::expr_array, at.range);
    if (array != nullptr) {
        array->args = members.finish<Expr>(*arena_);
        array->arg_count = members.count();
        if (array->args == nullptr && members.count() > 0U) {
            report_capacity();
        }
    }
    return array;
}

// CEP:WHAT: Builds a range expression over an already-parsed begin; the caller has consumed the `..` / `..=` operator.
// CEP:STATUS: complete
// CEP:FAILURE: a missing end operand propagates null; the inclusive flag rides Expr::flags bit k_range_inclusive_flag.
// CEP:ASSUMES: the operator token is already consumed; the end binds at logical-or level so comparisons stay inside the end.
// CEP:COST: O(end operand).
// CEP:EVIDENCE: for-in range case in the parser tests.
auto Parser::parse_range_expr(Expr* begin, bool inclusive) noexcept -> Expr* {
    const Token at = current_;
    Expr* end = parse_expression(k_prec_or_or, false);
    Expr* range = make_node<Expr>(NodeKind::expr_range, at.range);
    if (range == nullptr) {
        return nullptr;
    }
    range->lhs = begin;
    range->rhs = end;
    range->flags = inclusive ? k_range_inclusive_flag : 0U;
    return range;
}

// CEP:ID: PARSER-236
// CEP:WHAT: Parses closures with explicit captures: `[move]? `|`` capture-params ``|`` with copy/move/ref/ref-mut modes per item, optional `-> Type`, and a block or expression body.
// CEP:WHY: TTH-002 leaves the closure grammar open (13.12 amendment in TTH-017); 0.1 fixes the Rust-style pipes with mode-prefixed explicit captures, and `move ||` grants the move-all form.
// CEP:STATUS: complete
// CEP:FAILURE: a missing closing pipe emits parse_expected_token; capture-list failures surface through parse_capture_list.
// CEP:ASSUMES: param types after `:` are parsed and discarded (no AST slot, documented gap); the body block is stored void* in Expr::body.
// CEP:COST: O(captures + body).
// CEP:EVIDENCE: closure-with-explicit-captures case in tests/unit/parser/parser_test.cpp.
auto Parser::parse_closure_expr() noexcept -> Expr* {
    if (!enter_depth()) {
        return make_error_expr();
    }
    const Token at = current_;
    Expr* expr = make_node<Expr>(NodeKind::expr_closure, at.range);
    if (expr == nullptr) {
        exit_depth();
        return nullptr;
    }
    if (accept(TokenKind::keyword_move)) {
        // `move |...|` transfers all mentioned captures; the flag rides Expr::flags.
        expr->flags |= k_closure_move_all;
    }
    if (current_.kind == TokenKind::or_or) {
        advance();
    } else if (current_.kind == TokenKind::pipe) {
        advance();
        NodeListBuilder modes;
        NodeListBuilder names;
        while (!at_end() && current_.kind != TokenKind::pipe) {
            std::uint8_t mode = 0U;
            if (accept(TokenKind::keyword_copy)) {
                mode = static_cast<std::uint8_t>(CaptureMode::copy);
            } else if (accept(TokenKind::keyword_move)) {
                mode = static_cast<std::uint8_t>(CaptureMode::move_);
            } else if (accept(TokenKind::keyword_ref)) {
                mode = static_cast<std::uint8_t>(accept(TokenKind::keyword_mut)
                    ? CaptureMode::ref_mut : CaptureMode::ref_);
            } else if (accept(TokenKind::keyword_mut)) {
                mode = static_cast<std::uint8_t>(CaptureMode::ref_mut);
            }
            const std::uint32_t name = expect_identifier(DiagId::parse_expected_token);
            if (accept(TokenKind::colon)) {
                static_cast<void>(parse_type_expr());
            }
            Attribute* mode_node = make_node<Attribute>(NodeKind::module, current_.range);
            Attribute* name_node = make_node<Attribute>(NodeKind::module, current_.range);
            if (mode_node != nullptr) {
                mode_node->name_id = mode;
                static_cast<void>(modes.push(*arena_, mode_node));
            }
            if (name_node != nullptr) {
                name_node->name_id = name;
                static_cast<void>(names.push(*arena_, name_node));
            }
            if (!accept(TokenKind::comma)) {
                break;
            }
        }
        expect(TokenKind::pipe, DiagId::parse_expected_token);
        expr->capture_count = names.count();
        expr->capture_modes = allocate_value_array<CaptureMode>(*arena_, names.count());
        expr->capture_names = allocate_value_array<std::uint32_t>(*arena_, names.count());
        Attribute** mode_nodes = modes.finish<Attribute>(*arena_);
        Attribute** name_nodes = names.finish<Attribute>(*arena_);
        if ((expr->capture_modes == nullptr || expr->capture_names == nullptr
             || mode_nodes == nullptr || name_nodes == nullptr) && names.count() > 0U) {
            report_capacity();
        }
        for (std::uint32_t index = 0U; index < expr->capture_count; ++index) {
            if (expr->capture_modes != nullptr && mode_nodes != nullptr && mode_nodes[index] != nullptr) {
                expr->capture_modes[index] = static_cast<CaptureMode>(mode_nodes[index]->name_id);
            }
            if (expr->capture_names != nullptr && name_nodes != nullptr && name_nodes[index] != nullptr) {
                expr->capture_names[index] = name_nodes[index]->name_id;
            }
        }
    }
    if (accept(TokenKind::arrow)) {
        expr->as_type = parse_type_expr();
    }
    if (current_.kind == TokenKind::brace_l) {
        expr->body = parse_block();
    } else {
        expr->rhs = parse_expression(k_prec_lowest, true);
    }
    exit_depth();
    return expr;
}

// CEP:WHAT: Parses the bracket capture list `[name, move name, ref name, mut name]` used by defer and the move-all closure form.
// CEP:STATUS: complete
// CEP:FAILURE: a malformed item emits parse_expected_token and stops the list; counts above k_capture_list_limit stop with parse_nested_limit.
// CEP:ASSUMES: bare names capture by copy; arrays are arena-allocated parallel arrays.
// CEP:COST: O(captures).
// CEP:EVIDENCE: defer-capture case in the parser tests.
auto Parser::parse_capture_list() noexcept -> CaptureList {
    CaptureList captures{};
    if (!expect(TokenKind::bracket_l, DiagId::parse_expected_token)) {
        return captures;
    }
    IdListBuilder names;
    NodeListBuilder modes;
    while (!at_end() && current_.kind != TokenKind::bracket_r) {
        if (modes.count() >= k_capture_list_limit) {
            emit(DiagId::parse_nested_limit, current_);
            break;
        }
        std::uint8_t mode = 0U;
        if (accept(TokenKind::keyword_move)) {
            mode = static_cast<std::uint8_t>(CaptureMode::move_);
        } else if (accept(TokenKind::keyword_ref)) {
            mode = static_cast<std::uint8_t>(accept(TokenKind::keyword_mut)
                ? CaptureMode::ref_mut : CaptureMode::ref_);
        } else if (accept(TokenKind::keyword_mut)) {
            mode = static_cast<std::uint8_t>(CaptureMode::ref_mut);
        }
        const std::uint32_t name = expect_identifier(DiagId::parse_expected_token);
        Attribute* mode_node = make_node<Attribute>(NodeKind::module, current_.range);
        if (mode_node != nullptr) {
            mode_node->name_id = mode;
            static_cast<void>(modes.push(*arena_, mode_node));
        }
        static_cast<void>(names.push(*arena_, name));
        if (!accept(TokenKind::comma)) {
            break;
        }
    }
    expect(TokenKind::bracket_r, DiagId::parse_expected_token);
    const std::uint32_t count = names.count();
    captures.count = count;
    if (count == 0U) {
        return captures;
    }
    captures.names = allocate_value_array<std::uint32_t>(*arena_, count);
    captures.modes = allocate_value_array<CaptureMode>(*arena_, count);
    Attribute** mode_nodes = modes.finish<Attribute>(*arena_);
    if (captures.modes != nullptr && mode_nodes != nullptr) {
        for (std::uint32_t index = 0U; index < count; ++index) {
            captures.modes[index] = mode_nodes[index] != nullptr
                ? static_cast<CaptureMode>(mode_nodes[index]->name_id) : CaptureMode::copy;
        }
    }
    if (captures.names == nullptr || captures.modes == nullptr || mode_nodes == nullptr) {
        report_capacity();
    }
    return captures;
}

// CEP:WHAT: Parses the `self` value expression with its canonical names.hpp id.
// CEP:STATUS: complete
// CEP:FAILURE: none; the token is guaranteed by the caller.
// CEP:COST: O(1).
// CEP:EVIDENCE: self-expression case in the parser tests.
auto Parser::parse_self_expr() noexcept -> Expr* {
    const Token at = current_;
    advance();
    Expr* expr = make_node<Expr>(NodeKind::expr_ident, at.range);
    if (expr != nullptr) {
        expr->name_id = builtin::kValueSelf;
    }
    return expr;
}

// CEP:WHAT: Parses the `copy(expr)` and `drop(expr)` intrinsic forms.
// CEP:STATUS: complete
// CEP:FAILURE: a missing paren or operand emits parse_expected_token.
// CEP:ASSUMES: the operand binds at the lowest precedence inside the parens.
// CEP:COST: O(operand).
// CEP:EVIDENCE: drop-expression case in the parser tests.
auto Parser::parse_copy_drop_expr(bool is_copy) noexcept -> Expr* {
    const Token at = current_;
    advance();
    Expr* expr = make_node<Expr>(NodeKind::expr_copy, at.range);
    if (expr != nullptr && !is_copy) {
        expr->kind = NodeKind::expr_drop;
    }
    expect(TokenKind::paren_l, DiagId::parse_expected_token);
    if (expr != nullptr) {
        expr->lhs = parse_expression(k_prec_lowest, true);
    } else {
        static_cast<void>(parse_expression(k_prec_lowest, true));
    }
    expect(TokenKind::paren_r, DiagId::parse_expected_token);
    return expr;
}

}

// CEP:ID: PARSER-092
