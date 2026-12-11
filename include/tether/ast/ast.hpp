// CEP:FILE: include/tether/ast/ast.hpp
// CEP:WHAT: Arena-allocated syntax tree declarations for Tether 0.1 (TTH-002, amended by TTH-017 section 16).
// CEP:WHY: The parser must preserve every declaration, annotation, attribute, contract clause, and source location for semantic analysis (TTH-002 section 15.1).
// CEP:CLASS: CC
// CEP:STATUS: complete
// CEP:FAILURE: none; node constructors are trivial; allocation failure is reported by the arena and surfaced as driver_capacity_exceeded.
// CEP:ASSUMES: nodes live inside a BumpArena that outlives all downstream analysis; child lists are arena-backed.
// CEP:COST: one bump allocation per node; no hidden copies; children referenced by raw pointers into the same arena.
// CEP:EVIDENCE: parser conformance tests PAR-001 through PAR-010 and SYN-001 through SYN-003.

#pragma once

#include "tether/core/source.hpp"
#include "tether/lexer/token.hpp"

namespace tether::ast {

using tether::core::SourceRange;

enum class NodeKind : std::uint8_t {
    module, mod_decl, use_decl, type_alias, struct_decl, enum_decl, union_decl,
    trait_decl, impl_decl, function_decl, param, field, enum_variant,
    var_decl, const_decl, static_decl,
    block, let_stmt, expr_stmt, defer_stmt,
    // Types.
    type_path, type_ref, type_ptr, type_array, type_slice, type_tuple,
    type_fn_ptr, type_generic, type_unit, type_never, type_error,
    // Expressions.
    expr_literal, expr_ident, expr_path, expr_call, expr_method_call,
    expr_field, expr_index, expr_unary, expr_binary, expr_assign,
    expr_cast, expr_conversion, expr_if, expr_match, expr_loop,
    expr_while, expr_for, expr_break, expr_continue, expr_return,
    expr_unsafe, expr_closure, expr_question, expr_copy, expr_drop,
    expr_undeclared, expr_error,
    expr_struct, expr_tuple, expr_array, expr_range, expr_const_block,
    expr_block,
    // Patterns.
    pattern_literal, pattern_binding, pattern_wildcard, pattern_tuple,
    pattern_struct, pattern_path, pattern_range, pattern_or,
    pattern_reference, pattern_at,
};

enum class UnaryOp : std::uint8_t { neg = 0, not_, deref, addr_of, move_ };
enum class LiteralKind : std::uint32_t {
    unit = 0, integer, floating, char_, string, boolean_true, boolean_false, null_,
};
enum class BinaryOp : std::uint8_t {
    add = 0, sub, mul, div, rem, bit_and, bit_or, bit_xor, shl, shr,
    lt, le, gt, ge, eq, not_equal, and_and, or_or,
};
enum class AssignOp : std::uint8_t { plain = 0, add, sub, mul, div, rem, bit_and, bit_or, bit_xor, shl, shr };
enum class CaptureMode : std::uint8_t { copy = 0, move_, ref_, ref_mut };

struct Node {
    NodeKind kind = NodeKind::module;
    SourceRange range{};
};

using NodeList = Node**;

struct Attribute : Node {
    std::uint32_t name_id = 0;
    std::uint32_t args_text_id = 0;
    bool has_args = false;
};

struct AttributeList {
    Attribute** items = nullptr;
    std::uint32_t count = 0;
};

struct Expr;

struct TypeExpr : Node {
    std::uint32_t name_id = 0;
    TypeExpr* element = nullptr;
    TypeExpr** args = nullptr;
    std::uint32_t arg_count = 0;
    std::uint64_t const_value = 0;
    Expr* size_expr = nullptr;
    bool is_mut = false;
    bool has_lifetime = false;
    std::uint32_t lifetime_id = 0;
    std::uint32_t effects_mask = 0;
};

struct GenericParam : Node {
    std::uint32_t name_id = 0;
    bool is_const = false;
    TypeExpr* const_type = nullptr;
    TypeExpr** bounds = nullptr;
    std::uint32_t bound_count = 0;
};

struct ContractClause : Node {
    std::uint32_t kind_id = 0;
    std::uint32_t text_id = 0;
    // The payload expression tree as parsed by the shared parser grammar; the
    // preserved text_id stays the source of record, the tree is the single
    // semantic reading the type checker and the verification engine share.
    Expr* payload = nullptr;
};

struct Pattern : Node {
    std::uint32_t name_id = 0;
    std::uint64_t integer_value = 0;
    double float_value = 0.0;
    std::uint32_t char_value = 0;
    Pattern* left = nullptr;
    Pattern* right = nullptr;
    Pattern** fields = nullptr;
    std::uint32_t field_count = 0;
    std::uint32_t* field_names = nullptr;
    TypeExpr* pattern_type = nullptr;
    bool is_mut = false;
    bool is_negative = false;
    bool has_guard = false;
};

struct MatchArm : Node {
    Pattern* pattern = nullptr;
    Expr* guard = nullptr;
    Expr* body = nullptr;
    std::uint32_t guard_effects_mask = 0;
};

struct Expr : Node {
    union {
        std::uint64_t integer_value = 0;
        double float_value;
        std::uint32_t char_value;
    };
    std::uint32_t name_id = 0;
    Expr* callee = nullptr;
    Expr** args = nullptr;
    std::uint32_t arg_count = 0;
    Expr* lhs = nullptr;
    Expr* rhs = nullptr;
    TypeExpr* as_type = nullptr;
    Pattern* bind_pattern = nullptr;
    MatchArm** arms = nullptr;
    std::uint32_t arm_count = 0;
    void* body = nullptr;
    std::uint32_t literal_kind = 0;
    std::uint32_t flags = 0;
    std::uint8_t unary_op = 0;
    std::uint8_t binary_op = 0;
    std::uint8_t assign_op = 0;
    CaptureMode* capture_modes = nullptr;
    std::uint32_t* capture_names = nullptr;
    std::uint32_t capture_count = 0;
    bool is_mut = false;
    bool has_label = false;
    std::uint32_t label_id = 0;
};

struct Param : Node {
    std::uint32_t name_id = 0;
    TypeExpr* type = nullptr;
    bool is_mut = false;
    bool is_self = false;
    std::uint8_t self_kind = 0;
};

struct VarDecl : Node {
    std::uint32_t name_id = 0;
    Pattern* pattern = nullptr;
    TypeExpr* declared_type = nullptr;
    Expr* initializer = nullptr;
    AttributeList attributes{};
    bool is_mut = false;
    bool is_static = false;
    bool is_const = false;
    bool is_let_underscore = false;
};

struct DeferStmt : Node {
    Expr* action = nullptr;
    CaptureMode* capture_modes = nullptr;
    std::uint32_t* capture_names = nullptr;
    std::uint32_t capture_count = 0;
};

struct Block : Node {
    Node** statements = nullptr;
    std::uint32_t statement_count = 0;
    Expr* tail_expr = nullptr;
};

struct FnDecl : Node {
    std::uint32_t name_id = 0;
    Param** params = nullptr;
    std::uint32_t param_count = 0;
    TypeExpr* return_type = nullptr;
    GenericParam** generics = nullptr;
    std::uint32_t generic_count = 0;
    TypeExpr** where_clauses = nullptr;
    std::uint32_t where_count = 0;
    Block* body = nullptr;
    AttributeList attributes{};
    ContractClause** contracts = nullptr;
    std::uint32_t contract_count = 0;
    std::uint32_t visibility = 0;
    bool is_unsafe = false;
    bool is_extern = false;
    bool is_const = false;
    std::uint32_t effects_mask = 0;
    std::uint32_t unsafe_authorities_mask = 0;
    std::uint32_t extern_abi_id = 0;
};

struct Field : Node {
    std::uint32_t name_id = 0;
    TypeExpr* type = nullptr;
    AttributeList attributes{};
    bool is_mut = false;
};

struct EnumVariant : Node {
    std::uint32_t name_id = 0;
    TypeExpr** payload_types = nullptr;
    std::uint32_t payload_count = 0;
    std::uint64_t discriminant = 0;
    bool discriminant_explicit = false;
};

struct StructDecl : Node {
    std::uint32_t name_id = 0;
    Field** fields = nullptr;
    std::uint32_t field_count = 0;
    GenericParam** generics = nullptr;
    std::uint32_t generic_count = 0;
    AttributeList attributes{};
    std::uint32_t visibility = 0;
    bool is_tuple_struct = false;
};

struct EnumDecl : Node {
    std::uint32_t name_id = 0;
    EnumVariant** variants = nullptr;
    std::uint32_t variant_count = 0;
    GenericParam** generics = nullptr;
    std::uint32_t generic_count = 0;
    TypeExpr* discriminant_type = nullptr;
    AttributeList attributes{};
    std::uint32_t visibility = 0;
};

struct UnionDecl : Node {
    std::uint32_t name_id = 0;
    Field** fields = nullptr;
    std::uint32_t field_count = 0;
    AttributeList attributes{};
    std::uint32_t visibility = 0;
};

struct TraitDecl : Node {
    std::uint32_t name_id = 0;
    FnDecl** methods = nullptr;
    std::uint32_t method_count = 0;
    TypeExpr** supertraits = nullptr;
    std::uint32_t supertrait_count = 0;
    GenericParam** generics = nullptr;
    std::uint32_t generic_count = 0;
    AttributeList attributes{};
    std::uint32_t visibility = 0;
    bool is_unsafe = false;
};

struct ImplDecl : Node {
    std::uint32_t trait_name_id = 0;
    TypeExpr* target_type = nullptr;
    FnDecl** methods = nullptr;
    std::uint32_t method_count = 0;
    GenericParam** generics = nullptr;
    std::uint32_t generic_count = 0;
    TypeExpr** where_clauses = nullptr;
    std::uint32_t where_count = 0;
    AttributeList attributes{};
    std::uint32_t visibility = 0;
    bool has_trait = false;
    bool is_unsafe = false;
};

struct ModDecl : Node {
    std::uint32_t name_id = 0;
    Node** items = nullptr;
    std::uint32_t item_count = 0;
    AttributeList attributes{};
    bool is_file_referenced = false;
    std::uint32_t visibility = 0;
};

struct UseDecl : Node {
    std::uint32_t path_id = 0;
    AttributeList attributes{};
    std::uint32_t visibility = 0;
};

struct TypeAliasDecl : Node {
    std::uint32_t name_id = 0;
    TypeExpr* target = nullptr;
    GenericParam** generics = nullptr;
    std::uint32_t generic_count = 0;
    AttributeList attributes{};
    std::uint32_t visibility = 0;
};

struct Module : Node {
    std::uint32_t name_id = 0;
    Node** items = nullptr;
    std::uint32_t item_count = 0;
    bool has_errors = false;
    // TTH-002 sections 2.3 and 13.2: the optional module declaration (at most
    // one, first) and the import declarations that precede every item. The
    // module path is one joined interned id ("a::b"); imports are UseDecl
    // nodes kept out of the item list so item walks never see them.
    std::uint32_t module_path_id = 0;
    core::SourceRange module_range{};
    UseDecl** imports = nullptr;
    std::uint32_t import_count = 0;
};

[[nodiscard]] auto is_decl(NodeKind kind) noexcept -> bool;
[[nodiscard]] auto is_expression(NodeKind kind) noexcept -> bool;
[[nodiscard]] auto is_pattern(NodeKind kind) noexcept -> bool;

}

// CEP:ID: AST-005
