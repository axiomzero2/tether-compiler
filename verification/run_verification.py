#!/usr/bin/env python3
# CEP:FILE: verification/run_verification.py
# CEP:WHAT: The CEP-SMT-01 property-directed bounded SMT verification harness driver: encodes properties
#     P1-P4 and negative controls M1-M3 as deterministic SMT-LIB 2.6 queries, runs each file through z3
#     and cvc5 (independent dual-run cross-check), discharges the language-level obligations emitted by
#     tetherc --emit=obligations --profile=B, and writes the section 8 verification reports.
# CEP:WHY: The verification standard (verification.md) requires property-first bounded searches with
#     distinct result classes, honest evidence classification, and reproducible artifacts; this driver is
#     the single deterministic entry point that produces them.
# CEP:CLASS: CEP-2
# CEP:STATUS: complete
# CEP:FAILURE: exits nonzero when any safety property is not UNSAT on both solvers, any mutation is not
#     SAT on both solvers, the language-level section cannot discharge, or the overflow-definition
#     consistency check against the emitted obligations fails; UNKNOWN/TIMEOUT/disagreement are reported
#     as the affected property's result and never promoted to success.
# CEP:ASSUMES: the z3 CLI and the cvc5 Python package are installed (pinned z3 path below, overridable
#     via TETHER_Z3); no timestamps enter any artifact; solver runs are deterministic for the pinned
#     solver builds.
# CEP:COST: one bounded symbolic trace per property; solver time is dominated by the arena and interner
#     traces (each well under the 30 s budget).
# CEP:EVIDENCE: verification/reports/*.md, verification/mutations.md; re-run byte-identity of reports/.

"""CEP-SMT-01 verification harness for the Tether compiler.

Run: python3 verification/run_verification.py
Exit 0 only when every safety property (P1-P4) is UNSAT on both solvers, every
negative control (M1-M3) is SAT on both solvers, the language-level contract
section discharges, and the overflow-definition consistency check passes.
"""

import os
import re
import shutil
import subprocess
import sys

REPO = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
VERDIR = os.path.join(REPO, "verification")
PROPSDIR = os.path.join(VERDIR, "properties")
REPORTSDIR = os.path.join(VERDIR, "reports")
FIXTURESDIR = os.path.join(VERDIR, "fixtures")
ARTDIR = os.path.join(VERDIR, ".artifacts")
OBLIGDIR = os.path.join(ARTDIR, "obligations")

Z3 = os.environ.get("TETHER_Z3", "/home/z/.venv/bin/z3")
TETHERC = os.path.join(REPO, "build", "tetherc")

# CEP-SMT-01 section 2.2 initial budgets; per-property adjustments are
# justified in each report's Limitations field and in verification/README.md.
BUDGET_STEPS = 50
BUDGET_PATHS = 50
BUDGET_LOOPS = 10
BUDGET_TIMEOUT_S = 30
BUDGET_MEM_MIB = 512
BUDGET_CEX = 10
# Section 2.2 permits raising limits when the property's complexity requires
# it: the unrolled arena (P2/M2) and interner (P3/M3) traces encode more than
# 50 explicit transitions, so their step budget is 100.
RAISED_STEPS = 100

SOLVER_NOTES = []
FAILURES = []
SUMMARY = []


# ---------------------------------------------------------------------------
# Solver front ends.
# ---------------------------------------------------------------------------

def z3_version():
    out = subprocess.run([Z3, "--version"], capture_output=True, text=True, check=True)
    match = re.search(r"version\s+(\S+)", out.stdout)
    return match.group(1) if match else out.stdout.strip()


def cvc5_version():
    import cvc5  # imported lazily; the environment pins cvc5 1.4.2
    tm = cvc5.TermManager()
    solver = cvc5.Solver(tm)
    raw = solver.getVersion()
    if isinstance(raw, bytes):
        return raw.decode("utf-8", "replace")
    return str(raw)



def segment_smt2(text):
    """Splits a multi-query SMT-LIB2 file into standalone single-check-sat
    segments. A shared prelude (everything before the first push) is prepended
    to every segment; without pushes each block must be self-contained. This
    keeps cvc5's strict single-definition parser safe against per-block
    define-fun redefinitions that z3 tolerates."""
    lines = text.splitlines()
    first_push = next((i for i, l in enumerate(lines) if l.strip() == "(push 1)"), None)
    if first_push is None:
        segments = []
        current = []
        for line in lines:
            current.append(line)
            if line.strip() == "(check-sat)":
                segments.append("\n".join(current))
                current = []
        return [s for s in segments if "(check-sat)" in s]
    prelude = lines[:first_push]
    segments = []
    current = []
    for line in lines[first_push:]:
        current.append(line)
        if line.strip() == "(check-sat)":
            segments.append("\n".join(prelude + current))
            current = []
    return [s for s in segments if "(check-sat)" in s]


def run_z3_segments(segments, workdir):
    """Runs z3 under the 30 s and 512 MiB budgets over each segment.
    Returns (answers, notes) with one answer per check-sat in order."""
    notes = []
    answers = []
    os.makedirs(workdir, exist_ok=True)
    for index, text in enumerate(segments):
        path = os.path.join(workdir, "seg_%02d.smt2" % index)
        with open(path, "w", encoding="utf-8") as handle:
            handle.write(text)
        seg_answers, seg_notes = run_z3(path)
        answers.extend(seg_answers)
        notes.extend(seg_notes)
    return answers, notes

def run_z3(path):
    """Runs z3 under the 30 s and 512 MiB budgets. Returns (answers, notes)
    with one answer per check-sat in file order."""
    notes = []

    def limit_memory():  # runs in the forked child only
        import resource
        cap = BUDGET_MEM_MIB * 1024 * 1024
        resource.setrlimit(resource.RLIMIT_AS, (cap, cap))

    try:
        proc = subprocess.run([Z3, "-T:%d" % BUDGET_TIMEOUT_S, "-smt2", path],
                              capture_output=True, text=True,
                              timeout=BUDGET_TIMEOUT_S + 15, preexec_fn=limit_memory)
    except subprocess.TimeoutExpired:
        return ["timeout"], ["z3 exceeded the wall-clock guard"]
    for line in proc.stdout.splitlines():
        if line.strip().startswith("(error"):
            notes.append("z3 reported: %s" % line.strip()[:200])
    answers = []
    for line in proc.stdout.splitlines():
        word = line.strip()
        if word in ("sat", "unsat", "unknown", "timeout"):
            answers.append(word)
    return answers, notes


def run_cvc5_segments(segments, workdir=None):
    """Runs cvc5 through the Python API over each segment in a fresh solver
    context. Returns (answers, notes). The 'timeout' option is unsupported in
    cvc5 1.4.2, so the wall-clock 'tlimit' option is applied instead and the
    substitution is reported honestly."""
    import cvc5  # imported lazily; the environment pins cvc5 1.4.2
    notes = []
    answers = []
    for index, text in enumerate(segments):
        tm = cvc5.TermManager()
        solver = cvc5.Solver(tm)
        sm = cvc5.SymbolManager(tm)
        # 'tlimit' is the wall-clock total-time option of cvc5; the per-context
        # 'timeout' option is unreliable across segments, so the guard is
        # applied first and its acceptance recorded once.
        try:
            solver.setOption("tlimit", str(BUDGET_TIMEOUT_S * 1000))
            if index == 0:
                notes.append("cvc5 wall-clock guard: 'tlimit' %d ms per segment"
                             % (BUDGET_TIMEOUT_S * 1000))
        except Exception:
            if index == 0:
                notes.append("cvc5 supports no wall-clock option; the solver ran "
                             "unguarded and hard segments may run long")
        try:
            solver.setOption("produce-models", "true")
        except Exception:
            if index == 0:
                notes.append("cvc5 'produce-models' unsupported; counterexample "
                             "values unavailable")
        parser = cvc5.InputParser(solver, sm)
        parser.setStringInput(cvc5.InputLanguage.SMT_LIB_2_6, text,
                              "segment_%02d.smt2" % index)
        while True:
            try:
                cmd = parser.nextCommand()
            except Exception as exc:
                notes.append("cvc5 parser exception in segment %d: %s"
                             % (index, str(exc)[:200]))
                answers.append("unknown")
                break
            if cmd.isNull():
                break
            is_check_sat = str(cmd).strip().startswith("(check-sat")
            try:
                result = cmd.invoke(solver, sm)
                rendered = str(result).strip()
            except Exception as exc:
                rendered = "(error %s" % str(exc)[:180]
            if is_check_sat:
                if rendered in ("sat", "unsat", "unknown", "timeout"):
                    answers.append(rendered)
                else:
                    answers.append("unknown")
                    notes.append("cvc5 check-sat error in segment %d: %s"
                                 % (index, rendered[:200]))
            elif rendered.startswith("(error"):
                notes.append("cvc5 command error in segment %d: %s"
                             % (index, rendered[:200]))
    return answers, notes


def run_cvc5(path):
    """Backward-compatible wrapper: segments the file, then runs cvc5."""
    with open(path, "r", encoding="utf-8") as handle:
        segments = segment_smt2(handle.read())
    return run_cvc5_segments(segments)


def classify(expected, z3_answers, cvc5_answers, labels):
    """Classifies one property file from both solver runs. The six result
    classes stay distinct; solver disagreement is UNKNOWN, never a pass."""
    notes = []
    if len(z3_answers) < len(labels) or len(cvc5_answers) < len(labels):
        notes.append("incomplete solver output (z3: %d/%d, cvc5: %d/%d answers)"
                     % (len(z3_answers), len(labels), len(cvc5_answers), len(labels)))
        return "TIMEOUT", notes
    for name, answers in (("z3", z3_answers), ("cvc5", cvc5_answers)):
        bad = [(labels[i], answers[i]) for i in range(len(labels))
               if answers[i] not in ("sat", "unsat")]
        if bad:
            notes.append("%s returned non-sat/unsat classes: %s"
                         % (name, ", ".join("%s=%s" % pair for pair in bad)))
            return ("TIMEOUT" if any(a == "timeout" for _, a in bad) else "UNKNOWN"), notes
    opposite = "SAT" if expected == "UNSAT" else "UNSAT"
    z3_class = expected if all(a == expected.lower() for a in z3_answers) else opposite
    cvc5_class = expected if all(a == expected.lower() for a in cvc5_answers) else opposite
    if z3_class != cvc5_class:
        notes.append("solver disagreement (z3: %s, cvc5: %s)" % (z3_class, cvc5_class))
        return "UNKNOWN", notes
    return z3_class, notes


def detail(z3_answers, cvc5_answers, labels):
    z3_part = ", ".join("%s=%s" % (labels[i], z3_answers[i].upper()) for i in range(min(len(labels), len(z3_answers))))
    cvc5_part = ", ".join("%s=%s" % (labels[i], cvc5_answers[i].upper()) for i in range(min(len(labels), len(cvc5_answers))))
    return "z3: %s; cvc5: %s" % (z3_part, cvc5_part)


# ---------------------------------------------------------------------------
# Overflow-predicate transcription: the exact text emitted by
# cold/verify/verify_build.cpp overflow_definition(). P1 and P4 use these as
# the compiler definitions; the language-level consistency check compares the
# emitted obligation text against the same function.
# ---------------------------------------------------------------------------

def compiler_overflow_definition(op, width, signed):
    w = str(width)
    msb = "((_ extract %d %d)" % (width - 1, width - 1)
    sign_a = msb + " a)"
    sign_b = msb + " b)"
    sign_r = msb + " r)"
    if op == "add":
        if signed:
            body = ("(let ((r (bvadd a b))) (and (= " + sign_a + " " + sign_b
                    + ") (not (= " + sign_a + " " + sign_r + "))))")
        else:
            body = "(let ((r (bvadd a b))) (bvult r a))"
    elif op == "sub":
        if signed:
            body = ("(let ((r (bvsub a b))) (and (not (= " + sign_a + " " + sign_b
                    + ")) (not (= " + sign_a + " " + sign_r + "))))")
        else:
            body = "(let ((r (bvsub a b))) (bvult a b))"
    elif op == "mul":
        ext = "sign_extend" if signed else "zero_extend"
        pad = str(width)
        low = "((_ extract %d 0) p)" % (width - 1)
        body = ("(let ((p (bvmul ((_ " + ext + " " + pad + ") a) ((_ " + ext + " " + pad
                + ") b)))) (not (= p ((_ " + ext + " " + pad + ") " + low + "))))")
    elif op == "div":
        body = "(= b (_ bv0 " + w + "))"
    else:  # shl (shift-amount trap predicate)
        body = "(bvuge b (_ bv" + w + " " + w + "))"
    name = "tether_ovf_%s_%s%d" % (op, "s" if signed else "u", width)
    return "(define-fun %s ((a (_ BitVec %s)) (b (_ BitVec %s))) Bool %s)" % (name, w, w, body)


def ovf_name(op, width, signed):
    return "tether_ovf_%s_%s%d" % (op, "s" if signed else "u", width)


# ---------------------------------------------------------------------------
# Canonical mathematical definitions, formulated independently of the
# compiler's encodings (widened arithmetic per CEP-SMT-01 step 6).
# ---------------------------------------------------------------------------

def canonical_add(width, signed):
    if signed:
        lo = (1 << (2 * width)) - (1 << (width - 1))  # -2^(w-1) as a (2w)-bit numeral
        hi = (1 << (width - 1)) - 1                   # 2^(w-1) - 1
        return ("(let ((sum (bvadd ((_ sign_extend %d) a) ((_ sign_extend %d) b)))) "
                "(not (and (bvsle (_ bv%d %d) sum) (bvsle sum (_ bv%d %d)))))"
                % (width, width, lo, 2 * width, hi, 2 * width))
    return ("(let ((sum (bvadd ((_ zero_extend %d) a) ((_ zero_extend %d) b)))) "
            "(not (= ((_ extract %d %d) sum) (_ bv0 %d))))"
            % (width, width, 2 * width - 1, width, width))


def canonical_sub(width, signed):
    if signed:
        lo = (1 << (2 * width)) - (1 << (width - 1))  # -2^(w-1) as a (2w)-bit numeral
        hi = (1 << (width - 1)) - 1                   # 2^(w-1) - 1
        return ("(let ((diff (bvsub ((_ sign_extend %d) a) ((_ sign_extend %d) b)))) "
                "(not (and (bvsle (_ bv%d %d) diff) (bvsle diff (_ bv%d %d)))))"
                % (width, width, lo, 2 * width, hi, 2 * width))
    return "(bvult ((_ zero_extend %d) a) ((_ zero_extend %d) b))" % (width, width)


def canonical_mul(width, signed):
    if signed:
        lo = (1 << (2 * width)) - (1 << (width - 1))  # -2^(w-1) as a (2w)-bit numeral
        hi = (1 << (width - 1)) - 1                   # 2^(w-1) - 1
        return ("(let ((p (bvmul ((_ sign_extend %d) a) ((_ sign_extend %d) b)))) "
                "(not (and (bvsle (_ bv%d %d) p) (bvsle p (_ bv%d %d)))))"
                % (width, width, lo, 2 * width, hi, 2 * width))
    return ("(bvuge (bvmul ((_ zero_extend %d) a) ((_ zero_extend %d) b)) (_ bv%d %d))"
            % (width, width, 1 << width, 2 * width))


# ---------------------------------------------------------------------------
# Property encodings.
# ---------------------------------------------------------------------------

def encode_p1():
    ops = [("add", canonical_add), ("sub", canonical_sub), ("mul", canonical_mul)]
    blocks = []
    labels = []
    for op, canonical in ops:
        for signed in (True, False):
            for width in (32, 64):
                tag = "%s %s%d" % (op, "s" if signed else "u", width)
                labels.append(tag)
                blocks.append(
                    "; --- query %02d: compiler %s vs canonical mathematical definition ---\n"
                    "%s\n"
                    "(define-fun canonical_ovf ((a (_ BitVec %d)) (b (_ BitVec %d))) Bool %s)\n"
                    "(declare-fun a () (_ BitVec %d))\n"
                    "(declare-fun b () (_ BitVec %d))\n"
                    "(assert (xor (%s a b) (canonical_ovf a b)))\n"
                    "(check-sat)\n"
                    % (len(labels), tag,
                       compiler_overflow_definition(op, width, signed),
                       width, width, canonical(width, signed), width, width,
                       ovf_name(op, width, signed)))
                # Each query is solved in a fresh solver context ((reset) between
                # queries). Reused incremental contexts measurably slow z3 down on
                # the later widened-multiply equivalences (the 10th query exceeded
                # the 30 s budget while the identical query answered in under a
                # second in isolation); a fresh context per query keeps every
                # query inside the budget without touching the property text.
                if len(blocks) < len(ops) * 4:
                    blocks.append("(reset)\n(set-logic ALL)\n")
    header = (
        "; CEP-SMT-01 verification property P1: checked-arithmetic overflow-flag equivalence\n"
        "; profile: ARITHMETIC\n"
        "; bounds: 50 steps / 50 path conditions / 10 loop iterations / 30 s solver / 512 MiB /\n"
        ";   10 counterexamples\n"
        "; structure: 12 independent queries, each solved in a fresh solver context ((reset) and\n"
        ";   (set-logic ALL) between queries; no learned state carries across queries)\n"
        "; target: the compiler's overflow-flag definitions for add, sub, and mul over signed and\n"
        ";   unsigned 32-bit and 64-bit operands (cold/verify/verify_build.cpp overflow_definition(),\n"
        ";   selected per cold/codegen/llvm_emit.cpp llvm.*.with.overflow intrinsic choice)\n"
        "; property: exists a, b: flag_compiler(a, b) XOR flag_canonical(a, b) is UNSAT for every\n"
        ";   operation and sort, i.e. the compiler's flag equals the canonical mathematical flag.\n"
        "; canonical forms: unsigned add (a+b) >= 2^w via (_ zero_extend w) widening; signed add and\n"
        ";   signed sub via sign-extended widening against [-2^(w-1), 2^(w-1)-1]; unsigned sub a < b\n"
        ";   widened; mul via the widened product against 2^w (unsigned) or the signed interval\n"
        ";   (signed). The compiler definitions are transcribed verbatim.\n"
        "(set-logic ALL)\n")
    return header + "\n".join(blocks), labels


def _arena_skeleton(mutated):
    """Shared symbolic trace: symbolic base and capacity, 10 sequential symbolic
    allocations with the branch structure of BumpArena::allocate."""
    parts = []
    parts.append("""; BumpArena::allocate (include/tether/core/arena.hpp) branch structure, replicated exactly:
;   gate:   base != null && alignment != 0 && alignment <= k_max_alignment (64)
;   current = base + used;  aligned = (current + align - 1) & ~(align - 1);  padding = aligned - current
;   check:  padding > capacity - used || size > capacity - used - padding  ->  reject
;   commit: used += padding + size;  frame = aligned
(define-fun align_up ((cur (_ BitVec 64)) (al (_ BitVec 64))) (_ BitVec 64)
  (bvand (bvadd cur (bvsub al (_ bv1 64))) (bvnot (bvsub al (_ bv1 64)))))
(declare-fun base () (_ BitVec 64))
(declare-fun C () (_ BitVec 64))
; input domain (CEP-SMT-01 step 3): 0 < C <= 2^40; the reserved range [base, base+C) is a valid
; address range (the C++ environment guarantees this for any real storage span passed to reserve());
; alignment is a power of two in [1, 64]; each size <= C.
(assert (bvugt C (_ bv0 64)))
(assert (bvule C (_ bv1099511627776 64)))
(assert (bvule base (bvsub (_ bv18446744073709551615 64) C)))
(define-fun pow2_align ((al (_ BitVec 64))) Bool
  (or (= al (_ bv1 64)) (= al (_ bv2 64)) (= al (_ bv4 64)) (= al (_ bv8 64))
      (= al (_ bv16 64)) (= al (_ bv32 64)) (= al (_ bv64 64))))
""")
    for i in range(10):
        parts.append("(declare-fun size_%d () (_ BitVec 64))\n" % i)
        parts.append("(declare-fun align_%d () (_ BitVec 64))\n" % i)
        parts.append("(assert (pow2_align align_%d))\n" % i)
        parts.append("(assert (bvule size_%d C))\n" % i)
    parts.append("""(define-fun gate ((al (_ BitVec 64))) Bool
  (and (not (= base (_ bv0 64))) (not (= al (_ bv0 64))) (bvule al (_ bv64 64))))
""")
    # All 11 allocator-state constants are declared up front, in deterministic
    # order, BEFORE any define-fun references them (SMT-LIB 2.6 requires every
    # constant to be declared before its first use).
    for i in range(11):
        parts.append("(declare-fun used_%d () (_ BitVec 64))\n" % i)
    parts.append("(assert (= used_0 (_ bv0 64)))\n")
    for i in range(10):
        parts.append(
            "(define-fun current_%d () (_ BitVec 64) (bvadd base used_%d))\n" % (i, i))
        parts.append(
            "(define-fun aligned_%d () (_ BitVec 64) (align_up current_%d align_%d))\n" % (i, i, i))
        parts.append(
            "(define-fun padding_%d () (_ BitVec 64) (bvsub aligned_%d current_%d))\n" % (i, i, i))
    for i in range(10):
        if mutated:
            parts.append("(define-fun success_%d () Bool (gate align_%d))\n" % (i, i))
        else:
            parts.append(
                "(define-fun success_%d () Bool (and (gate align_%d) "
                "(bvule padding_%d (bvsub C used_%d)) "
                "(bvule size_%d (bvsub (bvsub C used_%d) padding_%d))))\n"
                % (i, i, i, i, i, i, i))
    for i in range(10):
        parts.append(
            "(assert (= used_%d (ite success_%d (bvadd used_%d (bvadd padding_%d size_%d)) used_%d)))\n"
            % (i + 1, i, i, i, i, i))
        parts.append(
            "(define-fun frame_%d () (_ BitVec 64) (ite success_%d aligned_%d (_ bv0 64)))\n"
            % (i, i, i))
    return "".join(parts)


def encode_p2():
    text = _arena_skeleton(mutated=False)
    bounds = " (or " + " ".join(
        "(and success_%d (or (bvult aligned_%d base) (bvugt (bvadd aligned_%d size_%d) (bvadd base C))))"
        % (i, i, i, i) for i in range(10)) + ")"
    ownership = " (or " + " ".join(
        "(and success_%d success_%d (not (or (bvule (bvadd frame_%d size_%d) frame_%d) "
        "(bvule (bvadd frame_%d size_%d) frame_%d))))"
        % (i, j, i, i, j, j, j, i)
        for i in range(10) for j in range(i + 1, 10)) + ")"
    transactionality = " (or " + " ".join(
        "(and (not success_%d) (not (= used_%d used_%d)))" % (i, i + 1, i)
        for i in range(10)) + ")"
    body = text + (
        "; (a) BOUNDS: every successful frame satisfies aligned >= base and aligned + size <= base + C\n"
        "(push 1)\n(assert%s)\n(check-sat)\n(pop 1)\n"
        "; (b) OWNERSHIP: successful frames are pairwise disjoint [frame, frame + size)\n"
        "(push 1)\n(assert%s)\n(check-sat)\n(pop 1)\n"
        "; (c) TRANSACTIONALITY: a rejected allocation leaves used_ unchanged\n"
        "(push 1)\n(assert%s)\n(check-sat)\n(pop 1)\n"
        % (bounds, ownership, transactionality))
    header = (
        "; CEP-SMT-01 verification property P2: BumpArena::allocate bounds, ownership, transactionality\n"
        "; profile: BOUNDS + OWNERSHIP + TRANSACTIONALITY\n"
        "; bounds: 100 steps / 50 path conditions / 10 loop iterations / 30 s solver / 512 MiB /\n"
        ";   10 counterexamples (step budget raised from the 50 default per section 2.2: the unrolled\n"
        ";   10-allocation trace encodes more than 50 explicit transitions)\n"
        "; target: include/tether/core/arena.hpp BumpArena::allocate, branch-exact encoding over 10\n"
        ";   sequential symbolic allocations (the section 2.2 loop-iteration bound)\n"
        "; queries: (a) bounds of every successful frame, (b) pairwise disjointness of successful\n"
        ";   frames, (c) failure leaves used_ unchanged; each query expects UNSAT.\n"
        "(set-logic ALL)\n")
    return header + body, ["bounds", "ownership", "transactionality"]


def encode_m2():
    text = _arena_skeleton(mutated=True)
    violation = " (or " + " ".join(
        "(and success_%d (or (bvult aligned_%d base) (bvugt (bvadd aligned_%d size_%d) (bvadd base C))))"
        % (i, i, i, i) for i in range(10)) + ")"
    symbols = " ".join(["base", "C"] + ["size_%d align_%d" % (i, i) for i in range(10)])
    raw = text + "(assert%s)\n(check-sat)\n(get-value (%s))\n" % (violation, symbols)
    pins = ["(assert (= base (_ bv1 64)))", "(assert (= C (_ bv8 64)))",
            "(assert (= size_0 (_ bv8 64)))", "(assert (= align_0 (_ bv8 64)))"]
    for i in range(1, 10):
        pins.append("(assert (= size_%d (_ bv0 64)))" % i)
        pins.append("(assert (= align_%d (_ bv1 64)))" % i)
    minimized = (text + "\n".join(pins)
                 + "\n(assert%s)\n(check-sat)\n(get-value (base C size_0 align_0))\n" % violation)
    header = (
        "; CEP-SMT-01 negative control m2_arena_bounds_removed\n"
        "; profile: BOUNDS (negative control)\n"
        "; bounds: 100 steps / 50 path conditions / 10 loop iterations / 30 s solver / 512 MiB /\n"
        ";   10 counterexamples\n"
        "; mutation: P2's padding/size capacity check is dropped (every gated allocation is accepted);\n"
        ";   the query asks for an accepted allocation whose frame leaves [base, base + C).\n"
        "; expects SAT with an out-of-bounds frame; the second block pins the hand-minimized witness.\n"
        "(set-logic ALL)\n")
    body = ("; --- raw query ---\n" + raw
            + "\n; --- minimized witness: base=1, C=8, one (size 8, align 8) allocation ---\n"
            + minimized)
    return header + body, ["raw", "minimized"]


def _walk_term(heads, ebyte, enext, bkt, byte_var, steps=8):
    """Unrolled first-match chain walk over the entry arrays (linear size via
    nested lets); mirrors the while loop of Interner::intern. The entry arrays
    are indexed by (_ BitVec 3) slot numbers (slot = 1-based id - 1), so the
    4-bit id arithmetic is narrowed with (_ extract 2 0) before every select."""
    s_terms = ["(select %s %s)" % (heads, bkt)]
    for _ in range(1, steps):
        prev = s_terms[-1]
        s_terms.append("(ite (= %s (_ bv0 4)) (_ bv0 4) (select %s ((_ extract 2 0) (bvsub %s (_ bv1 4)))))"
                       % (prev, enext, prev))
    bindings = " ".join("(s%d %s)" % (j, s_terms[j]) for j in range(steps))
    inner = ("(ite (and (not (= s%d (_ bv0 4))) (= (select %s ((_ extract 2 0) (bvsub s%d (_ bv1 4)))) %s)) "
             "s%d (_ bv0 4))"
             % (steps - 1, ebyte, steps - 1, byte_var, steps - 1))
    for j in range(steps - 2, -1, -1):
        inner = ("(ite (and (not (= s%d (_ bv0 4))) (= (select %s ((_ extract 2 0) (bvsub s%d (_ bv1 4)))) %s)) "
                 "s%d %s)" % (j, ebyte, j, byte_var, j, inner))
    return "(let (%s) %s)" % (bindings, inner)


def _interner_skeleton(mutated):
    """Interner::intern (hot/lexer/interner.cpp) bounded model: 8-entry table,
    8 buckets (hash & 7), 1-based entry slots, chained entries, head array,
    10 sequential symbolic 1-byte texts."""
    parts = []
    parts.append("""; Model facts mirrored from hot/lexer/interner.cpp:
;   fnv1a 64-bit (offset basis 14695981039346656037, prime 1099511628211, wrapping ops);
;   bucket = hash & (bucket_count - 1); fresh entries are chained via next; entry slots are
;   1-based (entries_[count_] carries id count_ + 1); buckets_[bucket] is the chain head;
;   intern returns the existing id on a chain match, fails (k_invalid_id, modeled as 0 here
;   because the sentinel value is not load-bearing for the properties) when the entry table is
;   full, and returns 0 for the empty text (excluded from the domain by assumption below).
; Input domain (CEP-SMT-01 step 3): texts are single bytes, nonzero and pairwise distinct.
(declare-fun b_0 () (_ BitVec 8))
(declare-fun b_1 () (_ BitVec 8))
(declare-fun b_2 () (_ BitVec 8))
(declare-fun b_3 () (_ BitVec 8))
(declare-fun b_4 () (_ BitVec 8))
(declare-fun b_5 () (_ BitVec 8))
(declare-fun b_6 () (_ BitVec 8))
(declare-fun b_7 () (_ BitVec 8))
(declare-fun b_8 () (_ BitVec 8))
(declare-fun b_9 () (_ BitVec 8))
""")
    for i in range(10):
        parts.append("(assert (not (= b_%d (_ bv0 8))))\n" % i)
    for i in range(10):
        for j in range(i + 1, 10):
            parts.append("(assert (not (= b_%d b_%d)))\n" % (i, j))
    parts.append("""(define-fun fnv_bucket ((x (_ BitVec 8))) (_ BitVec 3)
  ((_ extract 2 0) (bvmul (bvxor (_ bv14695981039346656037 64) ((_ zero_extend 56) x))
                          (_ bv1099511628211 64))))
(declare-fun heads_0 () (Array (_ BitVec 3) (_ BitVec 4)))
(declare-fun ebyte_0 () (Array (_ BitVec 3) (_ BitVec 8)))
(declare-fun enext_0 () (Array (_ BitVec 3) (_ BitVec 4)))
(assert (= heads_0 ((as const (Array (_ BitVec 3) (_ BitVec 4))) (_ bv0 4))))
(assert (= ebyte_0 ((as const (Array (_ BitVec 3) (_ BitVec 8))) (_ bv0 8))))
(assert (= enext_0 ((as const (Array (_ BitVec 3) (_ BitVec 4))) (_ bv0 4))))
(declare-fun count_0 () (_ BitVec 4))
(assert (= count_0 (_ bv0 4)))
""")
    # The post-step table state (steps 1..10) is declared up front, in
    # deterministic order, BEFORE the per-step define-funs below reference it
    # (SMT-LIB 2.6 requires every constant to be declared before first use).
    for i in range(1, 11):
        parts.append("(declare-fun heads_%d () (Array (_ BitVec 3) (_ BitVec 4)))\n" % i)
        parts.append("(declare-fun ebyte_%d () (Array (_ BitVec 3) (_ BitVec 8)))\n" % i)
        parts.append("(declare-fun enext_%d () (Array (_ BitVec 3) (_ BitVec 4)))\n" % i)
        parts.append("(declare-fun count_%d () (_ BitVec 4))\n" % i)
    for i in range(10):
        walk = _walk_term("heads_%d" % i, "ebyte_%d" % i, "enext_%d" % i,
                          "bkt_%d" % i, "b_%d" % i)
        parts.append("(define-fun bkt_%d () (_ BitVec 3) (fnv_bucket b_%d))\n" % (i, i))
        parts.append("(define-fun found_%d () (_ BitVec 4) %s)\n" % (i, walk))
        parts.append(
            "; intern: chain walk first, then the entry-capacity check, then the fresh entry\n"
            "(define-fun id_%d () (_ BitVec 4) (ite (not (= found_%d (_ bv0 4))) found_%d "
            "(ite (bvult count_%d (_ bv8 4)) (bvadd count_%d (_ bv1 4)) (_ bv0 4))))\n"
            % (i, i, i, i, i))
        parts.append(
            "(define-fun fresh_%d () Bool (and (= found_%d (_ bv0 4)) (bvult count_%d (_ bv8 4))))\n"
            % (i, i, i))
    for i in range(10):
        nxt = i + 1
        if mutated:
            # MUTATION: the chain-head update is omitted when the bucket is
            # already occupied; the fresh entry stays unreachable.
            parts.append(
                "(assert (= heads_%d (ite (and fresh_%d (= (select heads_%d bkt_%d) (_ bv0 4))) "
                "(store heads_%d bkt_%d id_%d) heads_%d)))\n"
                % (nxt, i, i, i, i, i, i, i))
        else:
            parts.append(
                "(assert (= heads_%d (ite fresh_%d (store heads_%d bkt_%d id_%d) heads_%d)))\n"
                % (nxt, i, i, i, i, i))
        parts.append(
            "(assert (= ebyte_%d (ite fresh_%d (store ebyte_%d ((_ extract 2 0) count_%d) b_%d) "
            "ebyte_%d)))\n" % (nxt, i, i, i, i, i))
        parts.append(
            "(assert (= enext_%d (ite fresh_%d (store enext_%d ((_ extract 2 0) count_%d) "
            "(select heads_%d bkt_%d)) enext_%d)))\n" % (nxt, i, i, i, i, i, i))
        parts.append(
            "(assert (= count_%d (ite fresh_%d (bvadd count_%d (_ bv1 4)) count_%d)))\n"
            % (nxt, i, i, i))
    return "".join(parts)


def _interner_lookups():
    defs = []
    for i in range(10):
        walk = _walk_term("heads_10", "ebyte_10", "enext_10", "bkt_%d" % i, "b_%d" % i)
        defs.append("(define-fun lookup_%d () (_ BitVec 4) %s)\n" % (i, walk))
    return "".join(defs)


def encode_p3():
    skeleton = _interner_skeleton(mutated=False)
    neg_a = " (or " + " ".join(
        "(and (not (= id_%d (_ bv0 4))) (not (= lookup_%d id_%d)))" % (i, i, i)
        for i in range(10)) + ")"
    neg_b = " (or " + " ".join(
        "(and (not (= id_%d (_ bv0 4))) (not (= id_%d (_ bv0 4))) (= id_%d id_%d))"
        % (i, j, i, j) for i in range(10) for j in range(i + 1, 10)) + ")"
    header = (
        "; CEP-SMT-01 verification property P3: interner accounting and control flow\n"
        "; profile: ACCOUNTING + CONTROL_FLOW\n"
        "; bounds: 100 steps / 50 path conditions / 10 loop iterations / 30 s solver / 512 MiB /\n"
        ";   10 counterexamples (step budget raised from the 50 default per section 2.2: the unrolled\n"
        ";   10-intern trace encodes more than 50 explicit transitions)\n"
        "; target: hot/lexer/interner.cpp Interner::intern over the ACTUAL algorithm: FNV-1a 64-bit\n"
        ";   hash, bucket = hash & (bucket_count - 1), chained entries with next pointers, 1-based\n"
        ";   entry slots, head array; modeled with 8 entry slots, 8 buckets, 10 symbolic 1-byte texts\n"
        "; queries: (a) NO FALSE NEGATIVE - every successfully interned text's lookup over the final\n"
        ";   table finds its id; (b) UNIQUENESS - two distinct inserted texts never share one id.\n"
        "(set-logic ALL)\n")
    body = (skeleton
            + "\n; final-table lookups (chain walk over heads_10/ebyte_10/enext_10)\n"
            + _interner_lookups()
            + "; (a) no false negative: exists an inserted text whose lookup misses -> expect UNSAT\n"
            + "(push 1)\n(assert%s)\n(check-sat)\n(pop 1)\n" % neg_a
            + "; (b) uniqueness: exists two distinct inserted texts with equal ids -> expect UNSAT\n"
            + "(push 1)\n(assert%s)\n(check-sat)\n(pop 1)\n" % neg_b)
    return header + body, ["no_false_negative", "uniqueness"]


def encode_m3():
    skeleton = _interner_skeleton(mutated=True)
    neg_a = " (or " + " ".join(
        "(and (not (= id_%d (_ bv0 4))) (not (= lookup_%d id_%d)))" % (i, i, i)
        for i in range(10)) + ")"
    symbols = " ".join("b_%d" % i for i in range(10))
    raw = (skeleton + _interner_lookups()
           + "(assert%s)\n(check-sat)\n(get-value (%s))\n" % (neg_a, symbols))
    pins = "\n".join("(assert (= b_%d (_ bv%d 8)))" % (i, v)
                     for i, v in enumerate([1, 9, 2, 3, 4, 5, 6, 7, 8, 10]))
    minimized = (skeleton + _interner_lookups() + pins
                 + "\n(assert%s)\n(check-sat)\n(get-value (b_0 b_1))\n" % neg_a)
    header = (
        "; CEP-SMT-01 negative control m3_interner_chain_dropped\n"
        "; profile: ACCOUNTING (negative control)\n"
        "; bounds: 100 steps / 50 path conditions / 10 loop iterations / 30 s solver / 512 MiB /\n"
        ";   10 counterexamples\n"
        "; mutation: after inserting into an OCCUPIED bucket the chain-head update is omitted, so the\n"
        ";   fresh entry is unreachable from buckets_[bucket]; the no-false-negative query turns SAT.\n"
        "; note: the original wave plan listed a missing occupancy bit on erase; the interner has no\n"
        ";   erase, so the dropped chain-head update is the faithful negative control for the chain\n"
        ";   walk. The second block pins the hand-minimized witness (bytes 1 and 9 share bucket 4).\n"
        "(set-logic ALL)\n")
    body = ("; --- raw query ---\n" + raw
            + "\n; --- minimized witness: insert bytes 1 then 9 (both bucket 4) ---\n"
            + minimized)
    return header + body, ["raw", "minimized"]


def encode_p4():
    ops = ["add", "sub", "mul", "div", "shl"]
    blocks = []
    labels = []
    for op in ops:
        for signed in (False, True):
            tag = "checked_%s %s32" % (op, "s" if signed else "u")
            labels.append(tag)
            flag = compiler_overflow_definition(op, 32, signed)
            name = ovf_name(op, 32, signed)
            panic_name = "tether_panic_edge_%s_%s32" % (op, "s" if signed else "u")
            panic = flag.replace("(define-fun %s " % name, "(define-fun %s " % panic_name)
            blocks.append(
                "; --- query %02d: %s: the panic edge IS the flag ---\n"
                "(push 1)\n%s\n%s\n"
                "(declare-fun a () (_ BitVec 32))\n(declare-fun b () (_ BitVec 32))\n"
                "(assert (and (%s a b) (not (%s a b))))\n(check-sat)\n(pop 1)\n"
                % (len(labels), tag, flag, panic, name, panic_name))
    header = (
        "; CEP-SMT-01 verification property P4: checked_* panic-path split sanity (TIR protocol)\n"
        "; profile: COMPLEXITY + CONTROL_FLOW\n"
        "; bounds: 50 steps / 50 path conditions / 10 loop iterations / 30 s solver / 512 MiB /\n"
        ";   10 counterexamples\n"
        "; target: the TIR checked_* protocol of cold/codegen/llvm_emit.cpp (checked_add/sub/mul via\n"
        ";   llvm.*.with.overflow intrinsics carrying result+aux, checked_div/rem via the\n"
        ";   divisor-is-zero flag, checked_shl via the shift-amount trap) and the\n"
        ";   cold/verify/verify_build.cpp overflow path splits, on u32 and i32\n"
        "; property: exists a, b: flag(a, b) AND NOT panic_taken(a, b) is UNSAT for every checked\n"
        ";   operation and sort, i.e. the panic edge condition IS the overflow/trap flag\n"
        ";   (the Wave 2 aux-protocol pin). The flag definitions are transcribed exactly from\n"
        ";   cold/verify/verify_build.cpp overflow_definition().\n"
        "(set-logic ALL)\n")
    return header + "\n".join(blocks), labels


def encode_m1():
    flag = compiler_overflow_definition("add", 32, False)  # unsigned carry-out-only form
    flag = flag.replace("tether_ovf_add_u32", "flag_mutated_carry_only")
    canonical = ("(define-fun flag_canonical ((a (_ BitVec 32)) (b (_ BitVec 32))) Bool %s)"
                 % canonical_add(32, True))
    xor = "(xor (flag_mutated_carry_only a b) (flag_canonical a b))"
    raw = ("(declare-fun a () (_ BitVec 32))\n(declare-fun b () (_ BitVec 32))\n"
           "(assert %s)\n(check-sat)\n(get-value (a b))\n" % xor)
    minimized = ("(assert (= a (_ bv1 32)))\n(assert (= b (_ bv2147483647 32)))\n"
                 "(assert %s)\n(check-sat)\n(get-value (a b))\n" % xor)
    header = (
        "; CEP-SMT-01 negative control m1_flag_carry_only\n"
        "; profile: ARITHMETIC (negative control)\n"
        "; bounds: 50 steps / 50 path conditions / 10 loop iterations / 30 s solver / 512 MiB /\n"
        ";   10 counterexamples\n"
        "; mutation: P1's add check is weakened to the unsigned carry-out-only form (msb carry:\n"
        ";   (bvult (bvadd a b) a)). For unsigned operands that form equals the canonical flag, so the\n"
        ";   weakened definition is applied to SIGNED i32 operands and compared against the signed\n"
        ";   canonical definition (sign-extended widening against [-2^31, 2^31-1]). Expects SAT with a\n"
        ";   signed-overflow counterexample; the second block pins the hand-minimized witness.\n"
        "(set-logic ALL)\n"
        + flag + "\n" + canonical + "\n")
    body = ("; --- raw query ---\n" + raw
            + "\n; --- minimized witness: a = 1, b = 2147483647 (signed overflow, no carry-out) ---\n"
            + minimized)
    return header + body, ["raw", "minimized"]


PROPERTIES = [
    {
        "name": "p1_checked_arith",
        "file": "p1_checked_arith.smt2",
        "kind": "safety",
        "encoder": encode_p1,
        "target": "cold/verify/verify_build.cpp overflow_definition() and the cold/codegen/llvm_emit.cpp "
                  "checked-arithmetic intrinsic selection (add, sub, mul; signed and unsigned; 32 and 64 bit)",
        "property": "flag_compiler(a, b) XOR flag_canonical(a, b) is UNSAT for every operation and sort: "
                    "the compiler's overflow-flag definition equals the canonical mathematical definition",
        "profile": "ARITHMETIC",
        "steps": BUDGET_STEPS,
        "engine": "verification/run_verification.py hand-written SMT-LIB 2.6 encoding; compiler predicate "
                  "text transcribed from cold/verify/verify_build.cpp overflow_definition(); canonical "
                  "definitions are independent widened formulations",
        "explored": "the complete operand domain of the modeled sorts (exists a, b over each full "
                    "(_ BitVec w) domain); no execution paths are enumerated",
        "pruned": "none (no path enumeration; no input-domain restrictions)",
        "unexplored": "widths outside {32, 64} and operations outside {add, sub, mul}; the div/shl trap "
                      "predicates are pinned separately by P4",
        "assumptions": "none beyond the encoded two's-complement bitvector semantics; the compiler "
                       "definitions are transcribed verbatim from overflow_definition() and re-asserted "
                       "textually against the emitted obligations by the consistency check",
        "limitations": ["the transcription covers add, sub, and mul only",
                       "step budget not consumed: the property is a single quantified query over the "
                       "operand domain per operation and sort"],
        "repro": "z3 -T:30 -smt2 verification/properties/p1_checked_arith.smt2",
    },
    {
        "name": "p2_arena",
        "file": "p2_arena.smt2",
        "kind": "safety",
        "encoder": encode_p2,
        "target": "include/tether/core/arena.hpp BumpArena::allocate (branch-exact encoding)",
        "property": "(a) BOUNDS: every successful frame satisfies aligned >= base and "
                    "aligned + size <= base + C; (b) OWNERSHIP: successful frames are pairwise disjoint "
                    "[frame, frame + size); (c) TRANSACTIONALITY: a rejected allocation leaves used_ "
                    "unchanged",
        "profile": "BOUNDS + OWNERSHIP + TRANSACTIONALITY",
        "steps": RAISED_STEPS,
        "engine": "verification/run_verification.py hand-written SMT-LIB 2.6 encoding of the ACTUAL "
                  "BumpArena::allocate branch structure (gate, align-up, padding/size capacity check, "
                  "single commit point)",
        "explored": "one symbolic trace of 10 sequential allocations; all 2^10 gate/check branch "
                    "combinations are encoded symbolically through the ite state updates",
        "pruned": "none: both outcomes of every allocation are kept; the only restrictions are the "
                  "documented input-domain assumptions",
        "unexplored": "allocation sequences beyond the 10-allocation bound (E1/E2 bounded, never E4); "
                      "traces outside the assumed address-space domain",
        "assumptions": "0 < C <= 2^40; the reserved storage range [base, base + C) is a valid address "
                       "range (base + C does not wrap), which the C++ environment guarantees for any real "
                       "storage span passed to reserve(); alignment_i is a power of two in [1, 64] "
                       "(k_max_alignment = 64); size_i <= C",
        "limitations": ["the trace is bounded to 10 sequential allocations; properties (a)-(c) are proven "
                        "within that bound only (E2)",
                        "step budget raised from the 50 default to 100 per section 2.2 because the "
                        "unrolled trace encodes more than 50 explicit transitions"],
        "repro": "z3 -T:30 -smt2 verification/properties/p2_arena.smt2",
    },
    {
        "name": "p3_interner",
        "file": "p3_interner.smt2",
        "kind": "safety",
        "encoder": encode_p3,
        "target": "hot/lexer/interner.cpp Interner::intern (FNV-1a hashing, bucket selection, chained "
                  "entries, 1-based slots, head array)",
        "property": "(a) NO FALSE NEGATIVE: every successfully interned text's lookup over the final table "
                    "finds its id; (b) UNIQUENESS: two distinct inserted texts never receive the same id",
        "profile": "ACCOUNTING + CONTROL_FLOW",
        "steps": RAISED_STEPS,
        "engine": "verification/run_verification.py hand-written SMT-LIB 2.6 encoding of the ACTUAL "
                  "intern algorithm (chain walk unrolled to the 8-entry capacity; sequential head/entry "
                  "state modeled with SMT arrays)",
        "explored": "one symbolic trace of 10 sequential intern calls over an 8-slot, 8-bucket table; "
                    "every chain walk is unrolled to the full 8-entry bound (10 distinct bytes into 8 "
                    "buckets force collisions, so multi-entry chains are exercised)",
        "pruned": "texts are modeled as single bytes (the entry length check reduces to byte equality); "
                  "the 8-entry capacity is exercised, not excluded (inserts 9 and 10 take the capacity "
                  "failure path)",
        "unexplored": "intern sequences beyond 10; texts longer than one byte; table configurations other "
                      "than 8 entries and 8 buckets (E1/E2 bounded, never E4)",
        "assumptions": "texts are pairwise distinct single bytes and nonzero (the interner maps the empty "
                       "text to id 0, so empty texts are out of model scope); the byte store issued by a "
                       "fresh entry always succeeds (the model omits the arena byte-store failure path); "
                       "the harness models an 8-bucket table, while the implementation reserves at least "
                       "kMinBucketCount = 16 buckets for 8 entries (the chain walk and head-update logic "
                       "are bucket-count agnostic)",
        "limitations": ["the trace is bounded to 10 sequential interns over an 8-entry table (E2)",
                        "step budget raised from the 50 default to 100 per section 2.2 because the "
                        "unrolled trace encodes more than 50 explicit transitions"],
        "repro": "z3 -T:30 -smt2 verification/properties/p3_interner.smt2",
    },
    {
        "name": "p4_panic_path",
        "file": "p4_panic_path.smt2",
        "kind": "safety",
        "encoder": encode_p4,
        "target": "the TIR checked_* protocol: cold/codegen/llvm_emit.cpp checked_add/sub/mul/div/rem/shl "
                  "lowering and the cold/verify/verify_build.cpp overflow path splits (u32 and i32)",
        "property": "exists a, b: flag(a, b) AND NOT panic_taken(a, b) is UNSAT for every checked operation "
                    "and sort: the panic edge condition IS the overflow/trap flag",
        "profile": "COMPLEXITY + CONTROL_FLOW",
        "steps": BUDGET_STEPS,
        "engine": "verification/run_verification.py hand-written SMT-LIB 2.6 encoding; the panic-edge "
                  "condition is defined by the same predicate text the TIR encoder uses for the overflow "
                  "path split",
        "explored": "the complete operand domain of the modeled sorts per checked operation (add, sub, "
                    "mul, div, shl on u32 and i32)",
        "pruned": "none",
        "unexplored": "the emitted LLVM IR itself, the runtime panic lowering, and checked_rem/shr (out of "
                      "the property's scope by construction)",
        "assumptions": "the TIR/encoder contract that the aux flag produced by a checked operation is the "
                       "branch condition of its panic edge; this pins that equality at the encoding level",
        "limitations": ["UNSAT by construction: the encoding defines the panic-edge condition as the same "
                        "predicate text the TIR encoder uses for the overflow split, so the query pins the "
                        "TIR/encoder branch equality (the flag IS the branch condition) and does NOT "
                        "verify the emitted LLVM IR or the runtime panic lowering"],
        "repro": "z3 -T:30 -smt2 verification/properties/p4_panic_path.smt2",
    },
    {
        "name": "m1_flag_carry_only",
        "file": "m1_flag_carry_only.smt2",
        "kind": "mutation",
        "encoder": encode_m1,
        "target": "P1's add flag, deliberately weakened to the unsigned carry-out-only form and applied to "
                  "signed i32 operands against the signed canonical definition",
        "property": "exists a, b: flag_mutated(a, b) XOR flag_canonical(a, b) is SAT (a signed-overflow "
                    "counterexample that carry-out-only detection misses)",
        "profile": "ARITHMETIC (negative control)",
        "steps": BUDGET_STEPS,
        "engine": "verification/run_verification.py hand-written SMT-LIB 2.6 encoding; the mutated flag is "
                  "the unsigned add definition of cold/verify/verify_build.cpp overflow_definition()",
        "explored": "the complete i32 operand domain, then the pinned minimized witness",
        "pruned": "the minimized block pins a and b to the hand-constructed witness",
        "unexplored": "none within the encoded query",
        "assumptions": "none beyond two's-complement bitvector semantics",
        "limitations": ["hand-built mutated encoding of the P1 property family, not a compiled mutant of "
                        "the C++ source"],
        "repro": "z3 -T:30 -smt2 verification/properties/m1_flag_carry_only.smt2",
    },
    {
        "name": "m2_arena_bounds_removed",
        "file": "m2_arena_bounds_removed.smt2",
        "kind": "mutation",
        "encoder": encode_m2,
        "target": "P2's arena trace with the padding/size capacity check dropped",
        "property": "exists an accepted allocation whose frame leaves [base, base + C): SAT with an "
                    "out-of-bounds frame",
        "profile": "BOUNDS (negative control)",
        "steps": RAISED_STEPS,
        "engine": "verification/run_verification.py hand-written SMT-LIB 2.6 encoding; P2 with the bounds "
                  "check removed from the success predicate",
        "explored": "one symbolic trace of 10 sequential allocations under the mutated success predicate, "
                    "then the pinned minimized witness",
        "pruned": "the minimized block pins base, capacity, and the first allocation",
        "unexplored": "none within the encoded query",
        "assumptions": "the same input-domain assumptions as P2 (0 < C <= 2^40, valid address range, "
                       "power-of-two alignment in [1, 64], size <= C)",
        "limitations": ["hand-built mutated encoding of the P2 property family, not a compiled mutant of "
                        "the C++ source"],
        "repro": "z3 -T:30 -smt2 verification/properties/m2_arena_bounds_removed.smt2",
    },
    {
        "name": "m3_interner_chain_dropped",
        "file": "m3_interner_chain_dropped.smt2",
        "kind": "mutation",
        "encoder": encode_m3,
        "target": "P3's interner trace with the chain-head update omitted after inserting into an occupied "
                  "bucket",
        "property": "exists a successfully interned text whose lookup over the final table misses: SAT with "
                    "a false-negative witness",
        "profile": "ACCOUNTING (negative control)",
        "steps": RAISED_STEPS,
        "engine": "verification/run_verification.py hand-written SMT-LIB 2.6 encoding; P3 with the "
                  "conditional chain-head update of the mutated intern",
        "explored": "one symbolic trace of 10 sequential intern calls under the mutated head update, then "
                    "the pinned minimized witness",
        "pruned": "the minimized block pins the inserted bytes to the hand-constructed same-bucket pair",
        "unexplored": "none within the encoded query",
        "assumptions": "the same input-domain assumptions as P3 (distinct nonzero single-byte texts)",
        "limitations": ["hand-built mutated encoding of the P3 property family, not a compiled mutant of "
                        "the C++ source; the wave plan's erase-occupancy mutation is not applicable "
                        "because the interner has no erase"],
        "repro": "z3 -T:30 -smt2 verification/properties/m3_interner_chain_dropped.smt2",
    },
]


# ---------------------------------------------------------------------------
# Section 8 report rendering (exact field headings of CEP-SMT-01 section 8).
# ---------------------------------------------------------------------------

def render_report(target, property_text, profile, engine, steps, result, explored, pruned,
                  unexplored, counterexample, minimized, assumptions, limitations, repro):
    return (
        "CEP-SMT VERIFICATION REPORT\n"
        "\n"
        "Target: %s\n"
        "Property: %s\n"
        "Profile: %s\n"
        "\n"
        "Solver: z3 (CLI subprocess) and cvc5 (Python API), independent dual-run cross-check\n"
        "Solver Version: z3 %s / cvc5 %s\n"
        "Translation Engine: %s\n"
        "\n"
        "Maximum Steps: %s\n"
        "Maximum Path Conditions: %d\n"
        "Maximum Loop Iterations: %d\n"
        "Solver Timeout: %d seconds\n"
        "Memory Limit: %d MiB\n"
        "\n"
        "Result: %s\n"
        "\n"
        "Explored Paths: %s\n"
        "Pruned Paths: %s\n"
        "Unexplored Paths: %s\n"
        "\n"
        "Counterexample: %s\n"
        "Minimized Counterexample: %s\n"
        "\n"
        "Assumptions: %s\n"
        "Limitations: %s\n"
        "\n"
        "Reproduction Command: %s\n"
        % (target, property_text, profile, Z3_VERSION, CVC5_VERSION, engine,
           steps, BUDGET_PATHS, BUDGET_LOOPS, BUDGET_TIMEOUT_S, BUDGET_MEM_MIB,
           result, explored, pruned, unexplored, counterexample, minimized,
           assumptions, limitations, repro))


# ---------------------------------------------------------------------------
# Driver.
# ---------------------------------------------------------------------------

Z3_VERSION = "unavailable"
CVC5_VERSION = "unavailable"


def run_property(prop):
    path = os.path.join(PROPSDIR, prop["file"])
    text, labels = prop["encoder"]()
    with open(path, "w", encoding="utf-8") as handle:
        handle.write(text)
    with open(path, "r", encoding="utf-8") as handle:
        segments = segment_smt2(handle.read())
    z3_answers, z3_notes = run_z3_segments(segments, path + ".segments")
    cvc5_answers, cvc5_notes = run_cvc5_segments(segments)
    SOLVER_NOTES.extend(z3_notes)
    SOLVER_NOTES.extend(cvc5_notes)
    expected = "UNSAT" if prop["kind"] == "safety" else "SAT"
    result, cls_notes = classify(expected, z3_answers, cvc5_answers, labels)
    SOLVER_NOTES.extend(cls_notes)
    ok = result == expected
    SUMMARY.append((prop["name"], result, detail(z3_answers, cvc5_answers, labels), ok))
    if not ok:
        FAILURES.append("%s classified %s (expected %s)" % (prop["name"], result, expected))
    return {
        "name": prop["name"], "profile": prop["profile"], "path": path, "labels": labels,
        "z3": z3_answers, "cvc5": cvc5_answers,
        "result": result, "ok": ok, "detail": detail(z3_answers, cvc5_answers, labels),
    }


def capture_witnesses(path):
    """Re-runs z3 and splits its stdout into per-check-sat witness blocks (the
    get-value output of each SAT query block, in file order)."""
    proc = subprocess.run([Z3, "-T:%d" % BUDGET_TIMEOUT_S, "-smt2", path],
                          capture_output=True, text=True)
    blocks = []
    current = []
    for line in proc.stdout.splitlines():
        if line.strip() in ("sat", "unsat"):
            if current:
                blocks.append("\n".join(current))
                current = []
        elif line.strip():
            current.append(line.rstrip())
    if current:
        blocks.append("\n".join(current))
    return blocks


def run_mutation(prop):
    evidence = run_property(prop)
    evidence["witness_blocks"] = capture_witnesses(evidence["path"])
    return evidence


def write_property_report(prop, evidence, extra_limitations=None):
    expected = "UNSAT" if prop["kind"] == "safety" else "SAT"
    if evidence["result"] == expected:
        result = "%s (%s)" % (evidence["result"], evidence["detail"])
    else:
        result = "%s (%s) - expected %s, recorded honestly" % (evidence["result"],
                                                               evidence["detail"], expected)
    counterexample = "none (the property holds within the encoded model and bounds)"
    minimized = "none"
    if prop["kind"] == "mutation":
        blocks = evidence.get("witness_blocks") or ["(witness capture unavailable)"]
        raw = blocks[0] if blocks else "(unavailable)"
        minb = blocks[1] if len(blocks) > 1 else "(unavailable)"
        counterexample = "SAT witness (z3 get-value, raw query block):\n" + raw
        minimized = ("hand-constructed pinned witness, re-verified SAT by z3 and cvc5 "
                     "(second query block of the same file):\n" + minb)
    limitations = list(prop.get("limitations", []))
    if extra_limitations:
        limitations.extend(extra_limitations)
    limitations.append("solver notes: " + ("; ".join(sorted(set(SOLVER_NOTES))) if SOLVER_NOTES
                                           else "none"))
    limitations.append("the %d MiB memory budget is enforced via RLIMIT_AS for the z3 subprocess; the "
                       "cvc5 Python API exposes no memory limit, so the budget is recorded but not "
                       "enforced for cvc5 (these queries complete far below it)" % BUDGET_MEM_MIB)
    limitations.append("evidence class: E2 bounded verification - all modeled paths within the stated "
                       "bounds satisfy the property; never promoted to E3/E4 "
                       "(TTH-RULE-004: nothing assumed is reported as proven)")
    report = render_report(
        target=prop["target"], property_text=prop["property"], profile=prop["profile"],
        engine=prop["engine"], steps=prop["steps"], result=result,
        explored=prop["explored"], pruned=prop["pruned"], unexplored=prop["unexplored"],
        counterexample=counterexample, minimized=minimized, assumptions=prop["assumptions"],
        limitations="; ".join(limitations),
        repro="python3 verification/run_verification.py  |  direct: " + prop["repro"])
    out = os.path.join(REPORTSDIR, prop["name"] + ".md")
    with open(out, "w", encoding="utf-8") as handle:
        handle.write(report)


# ---------------------------------------------------------------------------
# Language-level contract discharge.
# ---------------------------------------------------------------------------

def render_language_failure(result_note, limitations, explored, unexplored):
    return render_report(
        target="verification/fixtures/divide.tth :: divide(i64, i64) -> i64 (language-level contract "
               "discharge)",
        property_text="every obligation emitted by tetherc --emit=obligations --profile=B for the fixture "
                      "is encoded and its query is UNSAT on both solvers",
        profile="B (obligation generation; queries solved as emitted)",
        engine="tetherc (cold/verify/verify_build.cpp bounded symbolic encoder) --emit=obligations "
               "--profile=B",
        steps=BUDGET_STEPS, result=result_note,
        explored=explored, pruned="not applicable", unexplored=unexplored,
        counterexample="not applicable", minimized="not applicable",
        assumptions="none recorded (no manifest was produced)",
        limitations=limitations,
        repro="build/tetherc verification/fixtures/divide.tth --emit=obligations "
              "--obligations=verification/.artifacts/obligations --profile=B")


def run_language_section():
    """Writes reports/language_contracts.md. Returns (ok, consistency_failures)."""
    if not os.path.exists(TETHERC):
        report = render_language_failure(
            result_note="TRANSLATION_FAILURE",
            limitations="compiler binary not present; language-contract discharge skipped. Nothing was "
                        "fabricated: no obligations were read and no solver was run for this section.",
            explored="none", unexplored="everything (the compiler binary is absent)")
        with open(os.path.join(REPORTSDIR, "language_contracts.md"), "w", encoding="utf-8") as handle:
            handle.write(report)
        FAILURES.append("language-contract discharge skipped: compiler binary not present")
        return False, []
    shutil.rmtree(OBLIGDIR, ignore_errors=True)
    os.makedirs(OBLIGDIR, exist_ok=True)
    fixture = os.path.join(FIXTURESDIR, "divide.tth")
    proc = subprocess.run([TETHERC, fixture, "--emit=obligations", "--obligations=" + OBLIGDIR,
                           "--profile=B"], capture_output=True, text=True, timeout=60)
    if proc.returncode != 0:
        report = render_language_failure(
            result_note="TRANSLATION_FAILURE (tetherc exited %d)" % proc.returncode,
            limitations="tetherc failed: %s" % ((proc.stderr or proc.stdout or "").strip()[:400]),
            explored="none",
            unexplored="everything (obligation generation failed)")
        with open(os.path.join(REPORTSDIR, "language_contracts.md"), "w", encoding="utf-8") as handle:
            handle.write(report)
        FAILURES.append("language-contract discharge failed: tetherc exited %d" % proc.returncode)
        return False, []

    import json
    with open(os.path.join(OBLIGDIR, "manifest.json"), "r", encoding="utf-8") as handle:
        manifest = json.load(handle)
    obligations = manifest.get("obligations", [])
    rows = []
    discharged = 0
    encoded = 0
    consistency_failures = []
    ovf_pattern = re.compile(r"\(define-fun (tether_ovf_[a-z]+_[su]\d+) ")
    for obligation in obligations:
        query_file = obligation.get("query", "")
        query_path = os.path.join(OBLIGDIR, query_file) if query_file else ""
        if obligation.get("encoding") != "encoded" or not query_file or \
                not os.path.exists(query_path):
            rows.append((obligation["id"], obligation.get("encoding", "?"), "no encoded query",
                         "z3: -; cvc5: -", False))
            FAILURES.append("language obligation %s carries no encoded query (encoding=%s)"
                            % (obligation["id"], obligation.get("encoding", "?")))
            continue
        encoded += 1
        with open(query_path, "r", encoding="utf-8") as handle:
            query_text = handle.read()
        count = query_text.count("(check-sat)")
        labels = ["path_%d" % (i + 1) for i in range(count)]
        z3_answers, z3_notes = run_z3(query_path)
        cvc5_answers, cvc5_notes = run_cvc5(query_path)
        SOLVER_NOTES.extend(z3_notes)
        SOLVER_NOTES.extend(cvc5_notes)
        z3_ok = len(z3_answers) == count and all(a == "unsat" for a in z3_answers)
        cvc5_ok = len(cvc5_answers) == count and all(a == "unsat" for a in cvc5_answers)
        ok = z3_ok and cvc5_ok
        if ok:
            discharged += 1
        else:
            FAILURES.append("language obligation %s not discharged (z3: %s, cvc5: %s)"
                            % (obligation["id"], z3_answers, cvc5_answers))
        rows.append((obligation["id"], obligation.get("encoding", "?"),
                     "%d/%d check-sat queries UNSAT" % (count, count),
                     "z3: %s; cvc5: %s" % (z3_ok and "UNSAT" or z3_answers,
                                           cvc5_ok and "UNSAT" or cvc5_answers), ok))
        # P1 consistency: every emitted tether_ovf_* definition must equal the
        # harness transcription for that operation and sort.
        for match in ovf_pattern.finditer(query_text):
            line_start = query_text.rfind("\n", 0, match.start()) + 1
            line_end = query_text.find("\n", match.start())
            line = query_text[line_start:line_end if line_end != -1 else len(query_text)].strip()
            name = match.group(1)
            parsed = re.match(r"tether_ovf_([a-z]+)_([su])(\d+)$", name)
            if not parsed:
                consistency_failures.append("unrecognized overflow predicate name: %s" % name)
                continue
            expected_line = compiler_overflow_definition(parsed.group(1), int(parsed.group(3)),
                                                         parsed.group(2) == "s")
            if line != expected_line:
                consistency_failures.append(
                    "definition drift for %s (obligations emit a different text than the harness "
                    "transcription of overflow_definition())" % name)
    assumptions_text = "; ".join("%s (%s)" % (a["payload"], a["function"])
                                 for a in manifest.get("assumptions", [])) or "none recorded"
    bound_limited = manifest.get("bound_limited", 0)
    translation_failures = manifest.get("translation_failures", 0)
    all_ok = discharged == encoded and encoded > 0 and translation_failures == 0 \
        and not consistency_failures
    result = "UNSAT" if all_ok else "TRANSLATION_FAILURE"
    result_note = ("%s (%d/%d encoded obligations discharged; translation_failures=%d; bound_limited=%d; "
                   "cross-check: every obligation query run on z3 and cvc5 with identical UNSAT "
                   "classifications)" % (result, discharged, encoded, translation_failures,
                                         bound_limited))
    if consistency_failures:
        result_note += " (overflow-definition consistency check FAILED; see Limitations)"
    limitation_bits = [
        "the obligations come from the bounded 0.1 encoding subset of cold/verify/verify_build.cpp "
        "(literals, arithmetic, comparison, let/assign, if, return; match and loops are bounded out; "
        "termination obligations are HOL targets, not SMT queries)",
        "the obligations directory verification/.artifacts/obligations is cleaned and recreated by every "
        "harness run",
    ]
    if bound_limited:
        limitation_bits.append("the manifest reports bound_limited=%d: at least one function walk hit the "
                               "50-step/50-path-condition budget" % bound_limited)
    if consistency_failures:
        limitation_bits.append("overflow-definition consistency: " + " | ".join(consistency_failures))
    limitation_bits.append("evidence class: E2 bounded verification per obligation (never E3/E4)")
    report = render_report(
        target="verification/fixtures/divide.tth :: divide(i64, i64) -> i64, effects {}, "
               "requires denominator != 0_i64, ensures result == numerator / denominator",
        property_text="language-contract discharge: every obligation emitted by tetherc --emit=obligations "
                      "--profile=B for the fixture is encoded and its query is UNSAT on both solvers",
        profile="B (obligation generation; queries solved as emitted)",
        engine="tetherc 0.1.0 (cold/verify/verify_build.cpp bounded symbolic encoder) --emit=obligations "
               "--obligations=verification/.artifacts/obligations --profile=B; the emitted .smt2 files "
               "are solved unmodified by both solvers",
        steps=BUDGET_STEPS, result=result_note,
        explored="one bounded walk per contracted function; one violation query per ensures clause and "
                 "return path (path conditions: the requires assumptions plus the no-overflow guards of "
                 "the body's checked operations)",
        pruned="panic continuations diverge and produce no return path, so no return-path query covers "
               "them (encoder contract of cold/verify/verify_build.cpp)",
        unexplored="paths beyond the 50-step/50-path-condition walk bounds; loops and match are bounded "
                   "out of the 0.1 encoding subset",
        counterexample="none (UNSAT discharge per obligation)" if all_ok else "not applicable",
        minimized="none" if all_ok else "not applicable",
        assumptions="authorized requires assumptions from the manifest: " + assumptions_text,
        limitations="; ".join(limitation_bits),
        repro="build/tetherc verification/fixtures/divide.tth --emit=obligations "
              "--obligations=verification/.artifacts/obligations --profile=B && z3 -T:30 -smt2 "
              "verification/.artifacts/obligations/divide.ensures.1.smt2")
    with open(os.path.join(REPORTSDIR, "language_contracts.md"), "w", encoding="utf-8") as handle:
        handle.write(report)
    return all_ok, consistency_failures


# ---------------------------------------------------------------------------
# Negative-control document.
# ---------------------------------------------------------------------------

MUTATION_SUMMARIES = {
    "m1_flag_carry_only":
        "the signed-add overflow check is replaced by the unsigned carry-out-only form "
        "(bvult (bvadd a b) a). For unsigned operands that form coincides with the canonical flag, so the "
        "weakened definition is applied to SIGNED i32 operands and compared against the signed canonical "
        "definition (sign-extended widening). Counterexample shape: a signed overflow whose addition "
        "produces no msb carry-out (both solvers answer SAT).",
    "m2_arena_bounds_removed":
        "P2's padding/size capacity check is dropped; every gated allocation is accepted and accounted. "
        "Counterexample shape: an accepted frame outside [base, base + C) (both solvers answer SAT).",
    "m3_interner_chain_dropped":
        "the chain-head update after inserting into an occupied bucket is omitted, so the fresh entry is "
        "unreachable from buckets_[bucket]. Counterexample shape: a successfully interned text whose "
        "lookup over the final table misses (both solvers answer SAT). The original wave plan listed a "
        "missing occupancy bit on erase; the interner has no erase, so this chain mutation is the "
        "faithful negative control, and the deviation is recorded here.",
}


def write_mutations_doc(mutations_evidence):
    parts = [
        "# CEP-SMT-01 negative controls (mutations)\n",
        "\n",
        "Each negative control weakens one predicate of the safety properties and requires the solvers\n"
        "to find a concrete violating witness (SAT). A mutation the harness cannot detect would leave the\n"
        "corresponding property unproven in practice, so SAT here is the evidence that the harness\n"
        "detects violations of that property family rather than merely that the encoding is\n"
        "self-consistent. Every mutation must be SAT on BOTH solvers; a class other than SAT, or a\n"
        "disagreement between the two solvers, fails the run.\n",
        "\n",
    ]
    for prop in mutations_evidence:
        blocks = prop.get("witness_blocks") or ["(witness capture unavailable)"]
        raw = blocks[0] if blocks else "(unavailable)"
        minimized = blocks[1] if len(blocks) > 1 else "(unavailable)"
        parts.append("## %s\n" % prop["name"])
        parts.append("\n")
        parts.append("What was weakened: %s\n" % MUTATION_SUMMARIES[prop["name"]])
        parts.append("\n")
        parts.append("Why SAT proves detection: the mutated predicate admits an execution that violates\n"
                     "the safety property of its family (%s), and both solvers found a witness, so a\n"
                     "defect of this shape cannot hide behind the harness encoding.\n" % prop["profile"])
        parts.append("\n")
        parts.append("Raw counterexample (z3 get-value over the symbolic domain):\n\n```text\n%s\n```\n"
                     % raw)
        parts.append("\n")
        parts.append("Minimized counterexample (hand-constructed, pinned in the second query block of the\n"
                     "same .smt2 file and re-verified SAT by z3 and cvc5; the minimized witness remains a\n"
                     "valid counterexample):\n\n```text\n%s\n```\n" % minimized)
        parts.append("\n")
    parts.append(
        "Honest scope note: these mutations are hand-built encodings of the same property families as\n"
        "P1-P4 (mutated SMT predicates, not compiled mutants of the C++ source). They exercise the\n"
        "harness's detection power over the encoded semantics; they do not measure mutation coverage of\n"
        "the compiler sources themselves.\n")
    out = os.path.join(VERDIR, "mutations.md")
    with open(out, "w", encoding="utf-8") as handle:
        handle.write("".join(parts))


def main():
    global Z3_VERSION, CVC5_VERSION
    for directory in (PROPSDIR, REPORTSDIR, FIXTURESDIR, ARTDIR):
        os.makedirs(directory, exist_ok=True)
    Z3_VERSION = z3_version()
    CVC5_VERSION = cvc5_version()

    evidence = {}
    for prop in PROPERTIES:
        evidence[prop["name"]] = run_mutation(prop) if prop["kind"] == "mutation" \
            else run_property(prop)

    language_ok, consistency_failures = run_language_section()

    for prop in PROPERTIES:
        extra = None
        if prop["name"] == "p1_checked_arith" and consistency_failures:
            extra = ["overflow-definition consistency check against the emitted obligations FAILED: "
                     + " | ".join(consistency_failures)]
        write_property_report(prop, evidence[prop["name"]], extra_limitations=extra)

    mutation_props = [p for p in PROPERTIES if p["kind"] == "mutation"]
    write_mutations_doc([evidence[p["name"]] for p in mutation_props])

    if consistency_failures:
        FAILURES.append("overflow-definition drift between the emitted obligations and the harness "
                        "transcription of cold/verify/verify_build.cpp overflow_definition()")

    for name, result, detail_line, ok in SUMMARY:
        print("%-28s %-8s %s" % (name, result, "PASS" if ok else "FAIL"))
    print("%-28s %-8s %s" % ("language_contracts",
                             "UNSAT" if language_ok else "TRANSLATION_FAILURE",
                             "PASS" if language_ok else "FAIL"))
    for failure in FAILURES:
        print("failure: %s" % failure)
    return 1 if FAILURES else 0


if __name__ == "__main__":
    sys.exit(main())
