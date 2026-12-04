// CEP:FILE: cold/verify/verify_encode.cpp
// CEP:WHAT: Shared encoder helpers and the statement walk of CEP-SMT-01:
// primitive-sort resolution, SMT-LIB2 name transliteration, overflow-predicate
// assembly, and the FunctionEncoder interpret methods over checker-accepted
// statements.
// CEP:WHY: CEP-SMT-01 section 2 requires one bounded, deterministic encoding
// vocabulary; the helper definitions and the statement walk live in exactly
// one translation unit so the contracts of verify_internal.hpp stay ODR-clean
// across the engine split.
// CEP:CLASS: CEP-1
// CEP:STATUS: complete
// CEP:FAILURE: sorts outside the supported set keep ok false, names outside
// the simple-symbol alphabet become pad characters, and unsupported statement
// forms mark the walk instead of guessing.
// CEP:ASSUMES: the checker accepted the program; every binding is explicitly
// typed (TTH-003), so widths derive from declared type spellings and literal
// suffixes; ASCII source spellings.
// CEP:COST: one bounded walk per contracted function: at most 50 steps and 50
// path conditions per path (CEP-SMT-01 section 2.2 budgets).
// CEP:EVIDENCE: tests/unit/verify/verify_test.cpp; the verification harness
// reports P1 through P4.

#include <utility>

#include "tether/verify/verify_internal.hpp"

namespace tether::verify {

namespace {

constexpr char k_symbol_pad = '_';

}  // namespace

// ---------------------------------------------------------------------------
// Value sorts and names.
// ---------------------------------------------------------------------------

// CEP:WHAT: Parses one primitive type spelling into its symbolic sort.
// CEP:WHY: CEP-SMT-01 step 6 requires integer widths to match the source
// language's actual semantics; Tether fixes every width explicitly.
// CEP:STATUS: complete
// CEP:FAILURE: ok stays false for sorts the engine does not encode; the caller
// records a translation failure instead of a wrong sort.
// CEP:ASSUMES: usize and isize are the 64-bit platform scalars of the pinned
// target.
// CEP:COST: O(1).
// CEP:EVIDENCE: verify unit tests sort cases.
// CEP:ID: VERIFY-113
auto sort_for(const char* spelling) noexcept -> SortInfo {
    SortInfo info{};
    const std::string name(spelling);
    if (name == "bool") {
        info.is_bool = true;
        info.ok = true;
        return info;
    }
    struct WidthEntry {
        const char* text;
        std::uint32_t width;
        bool is_signed;
    };
    static constexpr WidthEntry k_widths[] = {
        {"i8", 8U, true}, {"i16", 16U, true}, {"i32", 32U, true},
        {"i64", 64U, true}, {"isize", 64U, true},
        {"u8", 8U, false}, {"u16", 16U, false}, {"u32", 32U, false},
        {"u64", 64U, false}, {"usize", 64U, false},
    };
    for (const WidthEntry& entry : k_widths) {
        if (name == entry.text) {
            info.width = entry.width;
            info.is_signed = entry.is_signed;
            info.ok = true;
            return info;
        }
    }
    return info;
}

// CEP:WHAT: Resolves one interned id to display text through the installed
// resolver.
// CEP:WHY: Obligation ids and query comments must show the programmer's
// spelling; unresolved ids still need a deterministic synthetic name.
// CEP:STATUS: complete
// CEP:FAILURE: returns _id<n> when no resolver is installed or the id does not
// resolve.
// CEP:ASSUMES: the resolver context outlives the call.
// CEP:COST: O(1) resolver call plus text copy.
// CEP:EVIDENCE: verify unit tests encode cases.
auto display_name(void* context, ir::NameTextResolver resolver, std::uint32_t id) noexcept
    -> std::string {
    if (resolver != nullptr) {
        std::string_view text;
        if (resolver(context, id, &text) && !text.empty()) {
            return std::string(text);
        }
    }
    return "_id" + std::to_string(static_cast<unsigned long long>(id));
}

// CEP:WHAT: Restricts a raw name to an SMT-LIB simple symbol.
// CEP:WHY: Simple symbols are letters, digits, and underscores with a non-digit
// head; anything else must be transliterated so queries stay parseable.
// CEP:STATUS: complete
// CEP:FAILURE: none; every byte either passes or becomes a pad character.
// CEP:ASSUMES: ASCII source spellings.
// CEP:COST: O(name bytes).
// CEP:EVIDENCE: verify unit tests symbol cases.
auto smt_symbol(const std::string& raw) noexcept -> std::string {
    std::string symbol;
    symbol.reserve(raw.size() + 1U);
    for (const char c : raw) {
        const bool letter = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z');
        symbol.push_back(letter || c == '_' || (c >= '0' && c <= '9') ? c : k_symbol_pad);
    }
    if (symbol.empty() || (symbol[0] >= '0' && symbol[0] <= '9')) {
        symbol.insert(symbol.begin(), 'p');
    }
    return symbol;
}

// CEP:WHAT: Renders one bitvector literal of the given width.
// CEP:WHY: Query literals must be width-explicit so solver type checking
// matches the declared sorts (CEP-SMT-01 step 6).
// CEP:STATUS: complete
// CEP:FAILURE: none; the value is rendered as an unsigned bv literal of the
// requested width.
// CEP:ASSUMES: width comes from a resolved sort.
// CEP:COST: O(digits).
// CEP:EVIDENCE: verify unit tests encode cases.
auto bit_literal(std::uint32_t width, std::uint64_t value) noexcept -> std::string {
    return "(_ bv" + std::to_string(static_cast<unsigned long long>(value)) + " "
        + std::to_string(width) + ")";
}

// ---------------------------------------------------------------------------
// Overflow predicates: the single semantics source shared with the harness.
// ---------------------------------------------------------------------------

// CEP:WHAT: Spells the harness-shared name of one overflow predicate for a
// sort and operation.
// CEP:WHY: The query text and the define-fun declarations must reference the
// same deterministic predicate names.
// CEP:STATUS: complete
// CEP:FAILURE: none; the name is derived mechanically from the sort width and
// signedness.
// CEP:ASSUMES: callers pass supported operations (add, sub, mul, div, shl).
// CEP:COST: O(1) text assembly.
// CEP:EVIDENCE: verification harness property P1.
auto overflow_name(const SortInfo& sort, const char* op) noexcept -> std::string {
    return std::string("tether_ovf_") + op + (sort.is_signed ? "_s" : "_u")
        + std::to_string(sort.width);
}

// CEP:WHAT: Emits the define-fun of one overflow or trap predicate over two
// same-sort operands.
// CEP:WHY: The checked-arithmetic panic protocol (TIR contract,
// llvm.sadd.with.overflow selection in cold/codegen) needs one faithful
// definition per operation and sort; the harness re-proves these definitions
// against canonical semantics in property P1.
// CEP:STATUS: complete
// CEP:FAILURE: none; callers only request supported operation and sort pairs.
// CEP:ASSUMES: two's-complement bitvector semantics of SMT-LIB BitVec; the
// widened-product definition covers signed and unsigned multiply uniformly.
// CEP:COST: constant text per definition.
// CEP:EVIDENCE: verification harness property P1; codegen checked-arithmetic
// tests.
// CEP:ID: VERIFY-114
auto overflow_definition(const PredicateUse& use) noexcept -> std::string {
    const SortInfo& sort = use.sort;
    const std::string w = std::to_string(sort.width);
    const std::string op = use.op;
    const std::string msb = "((_ extract " + std::to_string(sort.width - 1U) + " "
        + std::to_string(sort.width - 1U) + ")";
    std::string body;
    const std::string sign_a = msb + " a)";
    const std::string sign_b = msb + " b)";
    const std::string sign_r = msb + " r)";
    if (op == "add") {
        body = sort.is_signed
            ? "(let ((r (bvadd a b))) (and (= " + sign_a + " " + sign_b
                + ") (not (= " + sign_a + " " + sign_r + "))))"
            : "(let ((r (bvadd a b))) (bvult r a))";
    } else if (op == "sub") {
        body = sort.is_signed
            ? "(let ((r (bvsub a b))) (and (not (= " + sign_a + " " + sign_b
                + ")) (not (= " + sign_a + " " + sign_r + "))))"
            : "(let ((r (bvsub a b))) (bvult a b))";
    } else if (op == "mul") {
        const std::string ext = sort.is_signed ? "sign_extend" : "zero_extend";
        const std::string pad = std::to_string(sort.width);
        const std::string low = "((_ extract " + std::to_string(sort.width - 1U) + " 0) p)";
        // The widened product overflows exactly when it is not the extension
        // of its low half: high == 0 for zero-extension (unsigned), high ==
        // sign of the low msb for sign-extension (signed). The previous text
        // extended #b1 by the full width and compared it against a (2w)-bit
        // zero, which no solver could type-check (caught by harness P1).
        body = "(let ((p (bvmul ((_ " + ext + " " + pad + ") a) ((_ " + ext + " " + pad
            + ") b)))) (not (= p ((_ " + ext + " " + pad + ") " + low + "))))";
    } else if (op == "div") {
        body = "(= b (_ bv0 " + w + "))";
    } else {
        body = "(bvuge b (_ bv" + w + " " + w + "))";
    }
    return "(define-fun " + use.name + " ((a (_ BitVec " + w + ")) (b (_ BitVec " + w
        + "))) Bool " + body + ")";
}

// ---------------------------------------------------------------------------
// The bounded statement walk of one function body.
// ---------------------------------------------------------------------------

// CEP:WHAT: Walks one block's statements in declaration order.
// CEP:WHY: Statement order fixes the symbolic environment, so obligations see
// exactly the bindings the body defined.
// CEP:STATUS: complete
// CEP:FAILURE: stops at the first bounded, unsupported, or closed state.
// CEP:ASSUMES: statements are checker-accepted nodes.
// CEP:COST: bounded by the walk budgets.
// CEP:EVIDENCE: verify unit tests walk cases.
auto FunctionEncoder::interpret_block(Walk& walk, const ast::Block& block) noexcept -> void {
    if (walk.bounded || walk.unsupported || walk.closed) {
        return;
    }
    for (std::uint32_t index = 0U; index < block.statement_count; index += 1U) {
        if (walk.bounded || walk.unsupported || walk.closed) {
            return;
        }
        const ast::Node* statement = block.statements[index];
        if (statement != nullptr) {
            interpret_statement(walk, *statement);
        }
    }
}

// CEP:WHAT: Interprets one statement: bindings with initializers, expression
// and assignment statements, nested blocks, conditionals, bounded-out loops,
// and returns.
// CEP:WHY: The walk must mirror the checker-accepted statement forms exactly;
// loops are bounded out in 0.1 and recorded as a limitation instead of
// pretending an unrolled prefix proves the contract.
// CEP:STATUS: complete
// CEP:FAILURE: marks the walk unsupported for binding patterns, missing
// initializers, and statement forms outside the supported subset; closes the
// path on return.
// CEP:ASSUMES: every binding is explicitly typed (TTH-003); match lowering is
// outside the 0.1 encoding subset.
// CEP:COST: bounded by the walk budgets.
// CEP:EVIDENCE: bounded-walk and return-path unit cases.
// CEP:ID: VERIFY-110
auto FunctionEncoder::interpret_statement(Walk& walk, const ast::Node& node) noexcept -> void {
    switch (node.kind) {
    case ast::NodeKind::var_decl:
    case ast::NodeKind::let_stmt:
    case ast::NodeKind::const_decl:
    case ast::NodeKind::static_decl: {
        const auto& decl = static_cast<const ast::VarDecl&>(node);
        if (!bind_step(walk)) {
            return;
        }
        std::uint32_t bind_id = 0U;
        if (decl.pattern != nullptr
            && decl.pattern->kind == ast::NodeKind::pattern_binding) {
            bind_id = decl.pattern->name_id;
        } else if (decl.pattern == nullptr) {
            bind_id = decl.name_id;
        }
        if (bind_id == 0U) {
            fail_unsupported(walk, "binding pattern outside the supported subset");
            return;
        }
        if (decl.initializer == nullptr) {
            fail_unsupported(walk, "let without an initializer");
            return;
        }
        const SymValue value = encode(walk, *decl.initializer);
        if (value.ok) {
            walk.env[name_of(bind_id)] = value;
        }
        return;
    }
    case ast::NodeKind::expr_stmt:
        interpret_expression_statement(walk, static_cast<const ast::Expr&>(node));
        return;
    case ast::NodeKind::expr_assign:
        interpret_expression_statement(walk, static_cast<const ast::Expr&>(node));
        return;
    case ast::NodeKind::block:
        if (bind_step(walk)) {
            interpret_block(walk, static_cast<const ast::Block&>(node));
        }
        return;
    case ast::NodeKind::expr_if:
        if (bind_step(walk)) {
            interpret_if(walk, static_cast<const ast::Expr&>(node));
        }
        return;
    case ast::NodeKind::expr_while:
        // Loops are bounded out in 0.1: the walk records the limitation
        // instead of pretending an unrolled prefix proves the contract.
        if (bind_step(walk)) {
            walk.has_loop = true;
        }
        return;
    case ast::NodeKind::expr_return: {
        const auto& ret = static_cast<const ast::Expr&>(node);
        if (!bind_step(walk)) {
            return;
        }
        ReturnPath closed;
        closed.path = walk.path;
        if (ret.rhs != nullptr) {
            closed.value = encode(walk, *ret.rhs);
            if (!closed.value.ok) {
                return;
            }
        }
        walk.returns.push_back(std::move(closed));
        walk.closed = true;
        return;
    }
    default:
        fail_unsupported(walk, "statement form outside the supported subset");
        return;
    }
}

// CEP:WHAT: Interprets one expression statement, unwrapping expr_stmt nodes
// and handling assignment targets.
// CEP:WHY: Assignments update the symbolic environment in place; every other
// expression is encoded for effect only.
// CEP:STATUS: complete
// CEP:FAILURE: marks the walk unsupported for assignment targets and values
// outside the supported subset.
// CEP:ASSUMES: expr_stmt nodes wrap their inner expression in lhs.
// CEP:COST: bounded by the walk budgets.
// CEP:EVIDENCE: assignment unit cases.
// CEP:ID: VERIFY-111
void FunctionEncoder::interpret_expression_statement(Walk& walk, const ast::Expr& expr) noexcept {
    // expr_stmt nodes wrap their inner expression in lhs; unwrap before
    // dispatching so the walker sees the real expression kind.
    const ast::Expr* inner = &expr;
    if (expr.kind == ast::NodeKind::expr_stmt) {
        inner = expr.lhs;
        if (inner == nullptr) {
            return;
        }
    }
    const ast::Expr& statement = *inner;
    if (statement.kind == ast::NodeKind::expr_return) {
        interpret_statement(walk, statement);
        return;
    }
    if (!bind_step(walk)) {
        return;
    }
    if (statement.kind == ast::NodeKind::expr_assign) {
        if (statement.lhs == nullptr || statement.lhs->kind != ast::NodeKind::expr_ident) {
            fail_unsupported(walk, "assignment target outside the supported subset");
            return;
        }
        if (statement.rhs == nullptr) {
            fail_unsupported(walk, "assignment without a value");
            return;
        }
        const SymValue value = encode(walk, *statement.rhs);
        if (value.ok) {
            walk.env[name_of(statement.lhs->name_id)] = value;
        }
        return;
    }
    static_cast<void>(encode(walk, statement));
}

// CEP:WHAT: Walks one conditional: the taken branch under the condition, the
// fall-through path under its negation, and else chains.
// CEP:WHY: Both branch outcomes must contribute their return paths and path
// conditions so every obligation covers the paths the body admits.
// CEP:STATUS: complete
// CEP:FAILURE: marks the walk unsupported for missing or non-bool conditions
// and else forms outside the supported subset; bounded walks propagate.
// CEP:ASSUMES: conditions are Bool terms; branch bodies are checker-accepted
// blocks.
// CEP:COST: bounded by the walk budgets across branches.
// CEP:EVIDENCE: branch and return-path unit cases.
// CEP:ID: VERIFY-112
void FunctionEncoder::interpret_if(Walk& walk, const ast::Expr& if_expr) noexcept {
    if (if_expr.lhs == nullptr) {
        fail_unsupported(walk, "if without a condition");
        return;
    }
    const SymValue condition = encode(walk, *if_expr.lhs);
    if (!condition.ok || !condition.sort.is_bool) {
        if (!walk.unsupported && !walk.bounded) {
            fail_unsupported(walk, "if condition is not a bool expression");
        }
        return;
    }
    Walk taken = walk;
    taken.path.push_back(condition.text);
    if (taken.path.size() > k_max_path_conditions) {
        taken.bounded = true;
    }
    if (if_expr.body != nullptr) {
        interpret_block(taken, *static_cast<const ast::Block*>(if_expr.body));
    }
    for (ReturnPath& path : taken.returns) {
        walk.returns.push_back(std::move(path));
    }
    if (taken.unsupported) {
        fail_unsupported(walk, taken.why);
        return;
    }
    if (taken.bounded) {
        walk.bounded = true;
    }
    if (walk.closed) {
        return;
    }
    note_path(walk, "(not " + condition.text + ")");
    if (walk.bounded) {
        return;
    }
    if (if_expr.rhs != nullptr) {
        const ast::Expr& else_branch = *if_expr.rhs;
        if (else_branch.kind == ast::NodeKind::expr_block
            && else_branch.body != nullptr) {
            interpret_block(walk, *static_cast<const ast::Block*>(else_branch.body));
        } else if (else_branch.kind == ast::NodeKind::expr_if) {
            interpret_if(walk, else_branch);
        } else {
            fail_unsupported(walk, "else branch outside the supported subset");
        }
    }
}

}  // namespace tether::verify
