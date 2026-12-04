#!/usr/bin/env python3
"""Scaling matrix for p2 encodings: both solvers, three queries, n=2..10."""
import subprocess, time, sys
import cvc5

Z3 = "/home/z/.venv/bin/z3"


def gen(n):
    L = []
    L.append("""(set-logic ALL)
(define-fun align_up ((cur (_ BitVec 64)) (al (_ BitVec 64))) (_ BitVec 64)
  (bvand (bvadd cur (bvsub al (_ bv1 64))) (bvnot (bvsub al (_ bv1 64)))))
(declare-fun base () (_ BitVec 64))
(declare-fun C () (_ BitVec 64))
(assert (bvugt C (_ bv0 64)))
(assert (bvule C (_ bv1099511627776 64)))
(assert (bvule base (bvsub (_ bv18446744073709551615 64) C)))
(define-fun pow2_align ((al (_ BitVec 64))) Bool
  (or (= al (_ bv1 64)) (= al (_ bv2 64)) (= al (_ bv4 64)) (= al (_ bv8 64))
      (= al (_ bv16 64)) (= al (_ bv32 64)) (= al (_ bv64 64))))
""")
    for i in range(n):
        L.append("(declare-fun size_%d () (_ BitVec 64))" % i)
        L.append("(declare-fun align_%d () (_ BitVec 64))" % i)
        L.append("(assert (pow2_align align_%d))" % i)
        L.append("(assert (bvule size_%d C))" % i)
    L.append("(define-fun gate ((al (_ BitVec 64))) Bool (and (not (= base (_ bv0 64))) (not (= al (_ bv0 64))) (bvule al (_ bv64 64))))")
    for i in range(n + 1):
        L.append("(declare-fun used_%d () (_ BitVec 64))" % i)
    L.append("(assert (= used_0 (_ bv0 64)))")
    for i in range(n):
        L.append("(define-fun current_%d () (_ BitVec 64) (bvadd base used_%d))" % (i, i))
        L.append("(define-fun aligned_%d () (_ BitVec 64) (align_up current_%d align_%d))" % (i, i, i))
        L.append("(define-fun padding_%d () (_ BitVec 64) (bvsub aligned_%d current_%d))" % (i, i, i))
    for i in range(n):
        L.append(
            "(define-fun success_%d () Bool (and (gate align_%d) (bvule padding_%d (bvsub C used_%d)) "
            "(bvule size_%d (bvsub (bvsub C used_%d) padding_%d))))" % (i, i, i, i, i, i, i))
    for i in range(n):
        L.append(
            "(assert (= used_%d (ite success_%d (bvadd used_%d (bvadd padding_%d size_%d)) used_%d)))"
            % (i + 1, i, i, i, i, i))
        L.append("(define-fun frame_%d () (_ BitVec 64) (ite success_%d aligned_%d (_ bv0 64)))" % (i, i, i))
    return "\n".join(L) + "\n"


def q_bounds(n):
    disj = ["(and success_%d (or (bvult aligned_%d base) (bvugt (bvadd aligned_%d size_%d) (bvadd base C))))" % (i, i, i, i) for i in range(n)]
    return "(push 1)\n(assert (or " + " ".join(disj) + "))\n(check-sat)\n(pop 1)\n"


def q_ownership(n):
    disj = []
    for i in range(n):
        for j in range(i + 1, n):
            disj.append(
                "(and success_%d success_%d (not (or (bvule (bvadd frame_%d size_%d) frame_%d) "
                "(bvule (bvadd frame_%d size_%d) frame_%d))))" % (i, j, i, i, j, j, j, i))
    return "(push 1)\n(assert (or " + " ".join(disj) + "))\n(check-sat)\n(pop 1)\n"


def q_trans(n):
    disj = ["(and (not success_%d) (not (= used_%d used_%d)))" % (i, i + 1, i) for i in range(n)]
    return "(push 1)\n(assert (or " + " ".join(disj) + "))\n(check-sat)\n(pop 1)\n"


def run_z3(path, tag, tmo=25):
    t0 = time.time()
    try:
        p = subprocess.run([Z3, "-T:%d" % tmo, "-smt2", path], capture_output=True, text=True, timeout=tmo + 5)
        ans = [l.strip() for l in p.stdout.splitlines() if l.strip() in ("sat", "unsat", "unknown", "timeout")]
        print("%-24s %7.2fs %s" % (tag, time.time() - t0, ans[:1]), flush=True)
    except subprocess.TimeoutExpired:
        print("%-24s KILLED" % tag, flush=True)


def run_cvc5(path, tag, tmo=25):
    t0 = time.time()
    tm = cvc5.TermManager()
    solver = cvc5.Solver(tm)
    sm = cvc5.SymbolManager(tm)
    solver.setOption("tlimit", str(tmo * 1000))
    parser = cvc5.InputParser(solver, sm)
    parser.setStringInput(cvc5.InputLanguage.SMT_LIB_2_6, open(path).read(), path)
    ans = "NO-ANS"
    while True:
        try:
            cmd = parser.nextCommand()
        except Exception as e:
            ans = "parse-exc:" + str(e)[:40]
            break
        if cmd.isNull():
            break
        if str(cmd).strip().startswith("(check-sat"):
            try:
                ans = str(cmd.invoke(solver, sm)).strip()
            except Exception as e:
                ans = "exc:" + str(e)[:40]
            break
    print("%-24s %7.2fs %s" % (tag, time.time() - t0, ans), flush=True)


QUERIES = {"bounds": q_bounds, "ownership": q_ownership, "trans": q_trans}

if __name__ == "__main__":
    ns = [int(x) for x in sys.argv[1:]] or [2, 4, 6, 8, 10]
    for n in ns:
        sk = gen(n)
        for qn, qg in QUERIES.items():
            path = "/tmp/mx_%d_%s.smt2" % (n, qn)
            with open(path, "w") as h:
                h.write(sk + qg(n))
            run_z3(path, "z3 n=%d %s" % (n, qn))
            run_cvc5(path, "cvc5 n=%d %s" % (n, qn))
