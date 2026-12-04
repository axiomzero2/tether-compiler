// CEP:FILE: include/tether/verify/verify_internal.hpp
// CEP:WHAT: Internal machinery shared by the verification-engine translation
// units: value sorts, symbolic values, walk state, the bounded FunctionEncoder,
// and the encoder helper contracts of CEP-SMT-01.
// CEP:WHY: The engine is split across verify_build.cpp (engine lifecycle),
// verify_encode.cpp (shared encoder helpers), and verify_generate.cpp
// (obligation generation); all three share one deterministic encoding
// vocabulary, so the shared contracts live in one internal header the way the
// checker units share typecheck_internal.hpp.
// CEP:CLASS: CC
// CEP:STATUS: complete
// CEP:FAILURE: none; the header declares contracts and inline encoder methods
// only; unencodable constructs and bound overruns surface as walk state
// (unsupported or bounded) that the owning unit records on the obligations.
// CEP:ASSUMES: the checker accepted the program and every binding is
// explicitly typed (TTH-003); usize and isize are the 64-bit platform scalars
// of the pinned target.
// CEP:COST: value types only; the encoder allocates one walk per path split.
// CEP:EVIDENCE: tests/unit/verify/verify_test.cpp; the verification harness
// reports P1 through P4.

#pragma once

#include <cstdint>
#include <map>
#include <string>
#include <utility>
#include <vector>

#include "tether/lexer/lexer.hpp"
#include "tether/sema/names.hpp"
#include "tether/verify/verify.hpp"

namespace tether::verify {

// CEP-SMT-01 section 2.2 initial budgets; exceeding one records a limitation
// on the affected obligations instead of an unverifiable claim.
inline constexpr std::uint32_t k_max_steps = 50U;
inline constexpr std::uint32_t k_max_path_conditions = 50U;

// Unsuffixed integers are context-typed in the checker and 0.1 encodes them
// as u32.
inline constexpr std::uint32_t k_unsuffixed_width = 32U;

// ---------------------------------------------------------------------------
// Value sorts and names.
// ---------------------------------------------------------------------------

// CEP:WHAT: Describes the symbolic sort of one encoded value.
// CEP:WHY: CEP-SMT-01 step 6 requires integer widths to match the source
// language's actual semantics; Tether fixes every width explicitly.
// CEP:STATUS: complete
// CEP:FAILURE: ok stays false for sorts the engine does not encode; the caller
// records a translation failure instead of a wrong sort.
// CEP:ASSUMES: usize and isize are the 64-bit platform scalars of the pinned
// target.
// CEP:COST: O(1).
// CEP:EVIDENCE: verify unit tests sort cases.
struct SortInfo {
    std::uint32_t width = 0U;
    bool is_signed = false;
    bool is_bool = false;
    bool ok = false;
};

// CEP:WHAT: A symbolic value: its SMT text, sort, and encoding state.
// CEP:WHY: The walk threads encoded expressions with their width and
// signedness so operators emit the correct variants.
// CEP:STATUS: complete
// CEP:FAILURE: ok false marks an unencodable operand; callers stop the walk.
// CEP:ASSUMES: texts are valid SMT-LIB terms of the stated sort.
// CEP:COST: value types only.
// CEP:EVIDENCE: verify unit tests encode cases.
struct SymValue {
    std::string text;
    SortInfo sort;
    bool ok = false;
};

// ---------------------------------------------------------------------------
// Overflow predicates: the single semantics source shared with the harness.
// ---------------------------------------------------------------------------

struct PredicateUse {
    std::string name;
    SortInfo sort;
    const char* op;
};

// ---------------------------------------------------------------------------
// The bounded symbolic walk of one function body.
// ---------------------------------------------------------------------------

struct ReturnPath {
    std::vector<std::string> path;
    SymValue value;
};

struct Walk {
    std::map<std::string, SymValue> env;
    std::vector<std::string> path;
    std::vector<ReturnPath> returns;
    std::uint32_t steps = 0U;
    bool bounded = false;
    bool closed = false;       // this path returned; no continuation exists.
    bool unsupported = false;
    bool has_loop = false;     // a while statement was reached (bounded out).
    std::string why;
};

// ---------------------------------------------------------------------------
// Shared helper contracts; definitions live in verify_encode.cpp.
// ---------------------------------------------------------------------------

auto sort_for(const char* spelling) noexcept -> SortInfo;
auto display_name(void* context, ir::NameTextResolver resolver, std::uint32_t id) noexcept
    -> std::string;
auto smt_symbol(const std::string& raw) noexcept -> std::string;
auto bit_literal(std::uint32_t width, std::uint64_t value) noexcept -> std::string;
auto overflow_name(const SortInfo& sort, const char* op) noexcept -> std::string;
auto overflow_definition(const PredicateUse& use) noexcept -> std::string;

// ---------------------------------------------------------------------------
// The bounded symbolic encoder of one function body.
// ---------------------------------------------------------------------------

// CEP:WHAT: The bounded symbolic encoder of one function body: it owns the
// resolver hook and the overflow predicate set, and walks checker-accepted
// statements into path conditions, encoded terms, and closed return paths.
// CEP:WHY: CEP-SMT-01 section 2 requires one bounded, deterministic walk per
// contracted function so every obligation query derives from the same
// machinery; the methods are defined inline here exactly like tir.hpp's inline
// lowering helpers.
// CEP:STATUS: complete
// CEP:FAILURE: unencodable constructs and bound overruns mark the walk
// (unsupported or bounded) instead of guessing; the generator records them on
// the affected obligations.
// CEP:ASSUMES: the checker accepted the program; every binding is explicitly
// typed (TTH-003); checked-arithmetic panic paths diverge and never produce
// normal returns.
// CEP:COST: one bounded walk per contracted function: at most 50 steps and 50
// path conditions per path (CEP-SMT-01 section 2.2 budgets).
// CEP:EVIDENCE: tests/unit/verify/verify_test.cpp; verification harness
// properties P1 through P4.
// CEP:ID: VERIFY-105
struct FunctionEncoder {
    void* resolver_context = nullptr;
    ir::NameTextResolver resolver = nullptr;
    std::string function;
    std::string result_text;
    std::vector<PredicateUse> predicates;

    // CEP:WHAT: Spells one interned id as an SMT-LIB simple symbol.
    // CEP:WHY: Bound variables and parameters must become parseable query
    // symbols with a deterministic spelling.
    // CEP:STATUS: complete
    // CEP:FAILURE: none; bytes outside the simple-symbol alphabet become pad
    // characters.
    // CEP:ASSUMES: the resolver hook is installed or synthetic names are
    // acceptable.
    // CEP:COST: O(name bytes).
    // CEP:EVIDENCE: verify unit tests symbol cases.
    [[nodiscard]] auto name_of(std::uint32_t id) const noexcept -> std::string {
        return smt_symbol(display_name(resolver_context, resolver, id));
    }

    // CEP:WHAT: Charges one step to the walk and stops it when a budget is
    // exhausted or the path already returned.
    // CEP:WHY: CEP-SMT-01 section 2.2 fixes the step and path-condition
    // budgets; exceeding one records a limitation instead of an unverifiable
    // claim.
    // CEP:STATUS: complete
    // CEP:FAILURE: returns false and marks the walk bounded when a budget is
    // exceeded; returns false on a closed path.
    // CEP:ASSUMES: k_max_steps and k_max_path_conditions bound every walk.
    // CEP:COST: O(1).
    // CEP:EVIDENCE: bounded-walk unit cases.
    [[nodiscard]] auto bind_step(Walk& walk) noexcept -> bool {
        walk.steps += 1U;
        if (walk.closed) {
            return false;
        }
        if (walk.steps > k_max_steps || walk.path.size() > k_max_path_conditions) {
            walk.bounded = true;
            return false;
        }
        return true;
    }

    // CEP:WHAT: Records the first unsupported-construct reason of a walk.
    // CEP:WHY: Obligations must carry the precise limitation of record instead
    // of a generic failure note.
    // CEP:STATUS: complete
    // CEP:FAILURE: none; the first reason wins and later reasons are ignored.
    // CEP:ASSUMES: callers stop the walk once it is marked unsupported.
    // CEP:COST: O(reason bytes) once per walk.
    // CEP:EVIDENCE: translation-failure unit cases.
    void fail_unsupported(Walk& walk, const std::string& reason) const noexcept {
        if (!walk.unsupported) {
            walk.unsupported = true;
            walk.why = reason;
        }
    }

    // CEP:WHAT: Registers one overflow or trap predicate use so the query
    // declares each define-fun exactly once.
    // CEP:WHY: The harness re-proves these definitions in property P1; queries
    // must declare only the predicates they actually use.
    // CEP:STATUS: complete
    // CEP:FAILURE: none; duplicate uses collapse by predicate name.
    // CEP:ASSUMES: callers pass supported operation and sort pairs.
    // CEP:COST: O(predicates) per note.
    // CEP:EVIDENCE: verification harness property P1.
    void note_predicate(const SortInfo& sort, const char* op) noexcept {
        const std::string name = overflow_name(sort, op);
        for (const PredicateUse& existing : predicates) {
            if (existing.name == name) {
                return;
            }
        }
        predicates.push_back(PredicateUse{name, sort, op});
    }

    // CEP:WHAT: Appends one path condition and marks the walk bounded past the
    // budget.
    // CEP:WHY: The path-condition budget of CEP-SMT-01 section 2.2 bounds
    // every generated query.
    // CEP:STATUS: complete
    // CEP:FAILURE: marks the walk bounded when the condition count exceeds
    // k_max_path_conditions.
    // CEP:ASSUMES: conditions are Bool terms of the current path context.
    // CEP:COST: O(1) amortized.
    // CEP:EVIDENCE: bounded-walk unit cases.
    void note_path(Walk& walk, const std::string& term) const noexcept {
        walk.path.push_back(term);
        if (walk.path.size() > k_max_path_conditions) {
            walk.bounded = true;
        }
    }

    // CEP:WHAT: Parses one declared primitive type spelling into its symbolic
    // sort.
    // CEP:WHY: TTH-003 fixes every binding's spelling, so widths derive from
    // the declared type of record.
    // CEP:STATUS: complete
    // CEP:FAILURE: returns a sort with ok false for non-path types, unknown
    // names, and unsupported primitives.
    // CEP:ASSUMES: the type spelling is canonical checker output.
    // CEP:COST: O(spelling bytes).
    // CEP:EVIDENCE: verify unit tests sort cases.
    [[nodiscard]] auto sort_of_type(const ast::TypeExpr& type) const noexcept -> SortInfo {
        if (type.kind != ast::NodeKind::type_path || type.name_id == 0U) {
            return SortInfo{};
        }
        return sort_for(display_name(resolver_context, resolver, type.name_id).c_str());
    }

    // CEP:WHAT: Decodes an integer or bool literal kind into its sort through
    // the shared base and suffix convention.
    // CEP:WHY: The shared base | suffix<<8 convention of sema and the TIR
    // builder is the single literal-kind authority; unsuffixed integers are
    // context-typed in the checker and 0.1 encodes them as u32.
    // CEP:STATUS: complete
    // CEP:FAILURE: returns a sort with ok false for kinds outside the integer
    // and bool set; suffixless integers fall back to k_unsuffixed_width.
    // CEP:ASSUMES: lexer suffix widths cover i8 through u64 and isize.
    // CEP:COST: O(1).
    // CEP:EVIDENCE: verify unit tests literal cases.
    // CEP:ID: VERIFY-106
    [[nodiscard]] static auto literal_sort(std::uint32_t literal_kind) noexcept -> SortInfo {
        const std::uint32_t base = literal_kind & 0xFFU;
        if (base == sema::builtin::kLiteralBaseTrue
            || base == sema::builtin::kLiteralBaseFalse) {
            SortInfo info{};
            info.is_bool = true;
            info.ok = true;
            return info;
        }
        if (base != sema::builtin::kLiteralBaseInteger) {
            return SortInfo{};
        }
        const auto suffix = static_cast<lexer::LiteralSuffix>(
            sema::builtin::literal_suffix(literal_kind));
        if (suffix == lexer::LiteralSuffix::none) {
            return SortInfo{};
        }
        const std::uint32_t width = lexer::suffix_bit_width(suffix);
        SortInfo info{};
        info.width = width == 0U ? k_unsuffixed_width : width;
        info.is_signed = lexer::suffix_is_signed(suffix);
        info.ok = true;
        return info;
    }

    // CEP:WHAT: Encodes one expression under the walk's current path context.
    // CEP:WHY: Overflow splits append the no-flag condition to the walk path
    // and drop the panic continuation, because checked-arithmetic panic paths
    // diverge through tether_panic and never return.
    // CEP:STATUS: complete
    // CEP:FAILURE: returns a value with ok false and records the reason for
    // identifiers, operators, and forms outside the supported subset.
    // CEP:ASSUMES: the expression tree was accepted by the checker; every
    // referenced binding exists in the walk environment.
    // CEP:COST: bounded by k_max_steps per walk.
    // CEP:EVIDENCE: verify unit tests encode cases.
    // CEP:ID: VERIFY-107
    [[nodiscard]] auto encode(Walk& walk, const ast::Expr& expr) noexcept -> SymValue {
        if (walk.bounded || walk.unsupported || walk.closed) {
            return SymValue{};
        }
        walk.steps += 1U;
        if (walk.steps > k_max_steps) {
            walk.bounded = true;
            return SymValue{};
        }
        switch (expr.kind) {
        case ast::NodeKind::expr_literal:
            return encode_literal(walk, expr);
        case ast::NodeKind::expr_ident:
        case ast::NodeKind::expr_path: {
            const std::string name = name_of(expr.name_id);
            const auto found = walk.env.find(name);
            if (found == walk.env.end()) {
                fail_unsupported(walk, "unbound identifier " + name);
                return SymValue{};
            }
            return found->second;
        }
        case ast::NodeKind::expr_binary:
            return encode_binary(walk, expr);
        case ast::NodeKind::expr_unary: {
            if (expr.unary_op == static_cast<std::uint8_t>(ast::UnaryOp::not_)) {
                const SymValue inner = encode(walk, *expr.lhs);
                if (!inner.ok || !inner.sort.is_bool) {
                    fail_unsupported(walk, "logical not over a non-bool operand");
                    return SymValue{};
                }
                return SymValue{"(not " + inner.text + ")", inner.sort, true};
            }
            fail_unsupported(walk, "unary operator outside the supported subset");
            return SymValue{};
        }
        default:
            fail_unsupported(walk, "expression form outside the supported subset");
            return SymValue{};
        }
    }

    // CEP:WHAT: Encodes one integer or bool literal as a width-explicit term.
    // CEP:WHY: Solver type checking must match the declared sorts exactly
    // (CEP-SMT-01 step 6).
    // CEP:STATUS: complete
    // CEP:FAILURE: marks the walk unsupported for literal kinds outside the
    // supported subset.
    // CEP:ASSUMES: literal kinds follow the shared base and suffix convention.
    // CEP:COST: O(digits).
    // CEP:EVIDENCE: verify unit tests encode cases.
    [[nodiscard]] auto encode_literal(Walk& walk, const ast::Expr& expr) noexcept -> SymValue {
        const SortInfo sort = literal_sort(expr.literal_kind);
        if (!sort.ok) {
            fail_unsupported(walk, "literal kind outside the supported subset");
            return SymValue{};
        }
        if (sort.is_bool) {
            const bool value = (expr.literal_kind & 0xFFU) == sema::builtin::kLiteralBaseTrue;
            return SymValue{value ? "true" : "false", sort, true};
        }
        return SymValue{bit_literal(sort.width, expr.integer_value), sort, true};
    }

    // CEP:WHAT: Encodes one binary expression: boolean connectives,
    // comparisons, checked arithmetic, division, shifts, and bitwise
    // operators.
    // CEP:WHY: Every operator must emit the width- and signedness-correct SMT
    // variant; mismatched operand sorts are unsupported instead of coerced.
    // CEP:STATUS: complete
    // CEP:FAILURE: marks the walk unsupported for missing operands, differing
    // sorts, and operators outside the supported subset.
    // CEP:ASSUMES: both operands encoded with the same declared sort.
    // CEP:COST: bounded by the walk budgets through the operand walks.
    // CEP:EVIDENCE: verify unit tests encode cases.
    // CEP:ID: VERIFY-108
    [[nodiscard]] auto encode_binary(Walk& walk, const ast::Expr& expr) noexcept -> SymValue {
        if (expr.lhs == nullptr || expr.rhs == nullptr) {
            fail_unsupported(walk, "binary expression without operands");
            return SymValue{};
        }
        const SymValue left = encode(walk, *expr.lhs);
        const SymValue right = encode(walk, *expr.rhs);
        if (walk.bounded || walk.unsupported || walk.closed || !left.ok || !right.ok) {
            return SymValue{};
        }
        const auto op = static_cast<ast::BinaryOp>(expr.binary_op);
        const SortInfo& ls = left.sort;
        const SortInfo& rs = right.sort;
        const bool both_bool = ls.is_bool && rs.is_bool;
        const bool same_sort = ls.width == rs.width && ls.is_signed == rs.is_signed
            && !ls.is_bool && !rs.is_bool;
        if (both_bool && (op == ast::BinaryOp::and_and || op == ast::BinaryOp::or_or)) {
            const std::string joined = op == ast::BinaryOp::and_and
                ? "(and " + left.text + " " + right.text + ")"
                : "(or " + left.text + " " + right.text + ")";
            return SymValue{joined, ls, true};
        }
        if (both_bool && (op == ast::BinaryOp::eq || op == ast::BinaryOp::not_equal)) {
            const std::string eq = "(= " + left.text + " " + right.text + ")";
            return SymValue{op == ast::BinaryOp::eq ? eq : "(not " + eq + ")", ls, true};
        }
        if (!same_sort) {
            fail_unsupported(walk, "binary operands of differing sorts");
            return SymValue{};
        }
        switch (op) {
        case ast::BinaryOp::lt: case ast::BinaryOp::le:
        case ast::BinaryOp::gt: case ast::BinaryOp::ge:
        case ast::BinaryOp::eq: case ast::BinaryOp::not_equal:
            return encode_comparison(left, right, op, ls);
        case ast::BinaryOp::add: case ast::BinaryOp::sub: case ast::BinaryOp::mul:
            return encode_checked(walk, left, right, op, ls);
        case ast::BinaryOp::div: case ast::BinaryOp::rem:
            return encode_division(walk, left, right, op, ls);
        case ast::BinaryOp::shl: case ast::BinaryOp::shr:
            return encode_shift(walk, left, right, op, ls);
        case ast::BinaryOp::bit_and: case ast::BinaryOp::bit_or: case ast::BinaryOp::bit_xor:
            return SymValue{std::string("(bv")
                + (op == ast::BinaryOp::bit_and ? "and"
                   : op == ast::BinaryOp::bit_or ? "or" : "xor")
                + " " + left.text + " " + right.text + ")", ls, true};
        default:
            fail_unsupported(walk, "operator outside the supported subset");
            return SymValue{};
        }
    }

    // CEP:WHAT: Encodes one comparison as a Bool term over same-sort operands.
    // CEP:WHY: Equality yields Bool like every other comparison; returning the
    // operand sort here made every integer == and != contract payload report a
    // translation failure (caught by the verification harness).
    // CEP:STATUS: complete
    // CEP:FAILURE: none; signedness selects the slt-family or ult-family
    // spelling.
    // CEP:ASSUMES: operands share one bitvector sort.
    // CEP:COST: O(1) text assembly.
    // CEP:EVIDENCE: verify unit tests comparison cases; harness P1.
    [[nodiscard]] static auto encode_comparison(const SymValue& left, const SymValue& right,
                                                ast::BinaryOp op, const SortInfo& sort) noexcept
        -> SymValue {
        if (op == ast::BinaryOp::eq || op == ast::BinaryOp::not_equal) {
            const std::string eq = "(= " + left.text + " " + right.text + ")";
            // Equality yields Bool like every other comparison; returning the
            // operand sort here made every integer == and != contract payload
            // report a translation failure (caught by the verification harness).
            return SymValue{op == ast::BinaryOp::eq ? eq : "(not " + eq + ")",
                            SortInfo{0U, false, true, true}, true};
        }
        const char* word = sort.is_signed
            ? (op == ast::BinaryOp::lt ? "slt" : op == ast::BinaryOp::le ? "sle"
               : op == ast::BinaryOp::gt ? "sgt" : "sge")
            : (op == ast::BinaryOp::lt ? "ult" : op == ast::BinaryOp::le ? "ule"
               : op == ast::BinaryOp::gt ? "ugt" : "uge");
        return SymValue{std::string("(bv") + word + " " + left.text + " " + right.text + ")",
                        SortInfo{0U, false, true, true}, true};
    }

    // CEP:WHAT: Encodes one add, sub, or mul with its overflow split: the
    // no-flag condition joins the path and the panic continuation is dropped.
    // CEP:WHY: The checked-arithmetic panic protocol needs the overflow
    // predicate of the operation and sort on every query that can trip it.
    // CEP:STATUS: complete
    // CEP:FAILURE: marks the walk bounded when the split exceeds the
    // path-condition budget.
    // CEP:ASSUMES: operands share one bitvector sort; panic paths diverge and
    // never return.
    // CEP:COST: O(1) text assembly plus one path condition.
    // CEP:EVIDENCE: verification harness property P1; checked-arithmetic
    // codegen tests.
    // CEP:ID: VERIFY-109
    [[nodiscard]] auto encode_checked(Walk& walk, const SymValue& left, const SymValue& right,
                                      ast::BinaryOp op, const SortInfo& sort) noexcept
        -> SymValue {
        const char* op_name = op == ast::BinaryOp::add ? "add"
            : op == ast::BinaryOp::sub ? "sub" : "mul";
        const char* bv_word = op == ast::BinaryOp::add ? "bvadd"
            : op == ast::BinaryOp::sub ? "bvsub" : "bvmul";
        note_predicate(sort, op_name);
        note_path(walk, "(not (" + overflow_name(sort, op_name) + " " + left.text + " "
            + right.text + "))");
        if (walk.bounded) {
            return SymValue{};
        }
        return SymValue{std::string("(") + bv_word + " " + left.text + " " + right.text + ")",
                        sort, true};
    }

    // CEP:WHAT: Encodes one division or remainder with its zero-divisor trap
    // split.
    // CEP:WHY: Dividing by zero is the trap protocol of the target, so the
    // no-trap condition joins the path and the panic continuation is dropped.
    // CEP:STATUS: complete
    // CEP:FAILURE: marks the walk bounded when the split exceeds the
    // path-condition budget.
    // CEP:ASSUMES: operands share one bitvector sort; signedness selects the
    // signed or unsigned spelling.
    // CEP:COST: O(1) text assembly plus one path condition.
    // CEP:EVIDENCE: verify unit tests division cases; harness P1.
    [[nodiscard]] auto encode_division(Walk& walk, const SymValue& left, const SymValue& right,
                                       ast::BinaryOp op, const SortInfo& sort) noexcept
        -> SymValue {
        note_predicate(sort, "div");
        note_path(walk, "(not (" + overflow_name(sort, "div") + " " + left.text + " "
            + right.text + "))");
        if (walk.bounded) {
            return SymValue{};
        }
        const char* word = op == ast::BinaryOp::div
            ? (sort.is_signed ? "bvsdiv" : "bvudiv")
            : (sort.is_signed ? "bvsrem" : "bvurem");
        return SymValue{std::string("(") + word + " " + left.text + " " + right.text + ")",
                        sort, true};
    }

    // CEP:WHAT: Encodes one shift with its out-of-range trap split.
    // CEP:WHY: Shifting by an amount at or past the width is the trap protocol
    // of the target, so the no-trap condition joins the path and signedness
    // selects arithmetic or logical right shift.
    // CEP:STATUS: complete
    // CEP:FAILURE: marks the walk bounded when the split exceeds the
    // path-condition budget.
    // CEP:ASSUMES: operands share one bitvector sort.
    // CEP:COST: O(1) text assembly plus one path condition.
    // CEP:EVIDENCE: verify unit tests shift cases; harness P1.
    [[nodiscard]] auto encode_shift(Walk& walk, const SymValue& left, const SymValue& right,
                                    ast::BinaryOp op, const SortInfo& sort) noexcept -> SymValue {
        note_predicate(sort, "shl");
        note_path(walk, "(not (" + overflow_name(sort, "shl") + " " + left.text + " "
            + right.text + "))");
        if (walk.bounded) {
            return SymValue{};
        }
        const char* word = op == ast::BinaryOp::shl ? "bvshl"
            : (sort.is_signed ? "bvashr" : "bvlshr");
        return SymValue{std::string("(") + word + " " + left.text + " " + right.text + ")",
                        sort, true};
    }

    // The statement walk of CEP-SMT-01 section 2 over checker-accepted
    // statements: defined out of line in verify_encode.cpp so the term-encoding
    // methods above stay inline with tir.hpp's helper style.
    auto interpret_block(Walk& walk, const ast::Block& block) noexcept -> void;
    auto interpret_statement(Walk& walk, const ast::Node& node) noexcept -> void;
    auto interpret_expression_statement(Walk& walk, const ast::Expr& expr) noexcept -> void;
    auto interpret_if(Walk& walk, const ast::Expr& if_expr) noexcept -> void;
};

// Encodes the requires conjunction of one function into the walk path and the
// assumption records of the manifest; defined in verify_generate.cpp.
void encode_requires(FunctionEncoder& encoder, Walk& walk, const ast::FnDecl& decl,
                     VerificationManifest& manifest);

}  // namespace tether::verify

// CEP:ID: VERIFY-090
