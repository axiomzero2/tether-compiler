; CEP-SMT-01 verification property P1: checked-arithmetic overflow-flag equivalence
; profile: ARITHMETIC
; bounds: 50 steps / 50 path conditions / 10 loop iterations / 30 s solver / 512 MiB /
;   10 counterexamples
; structure: 12 independent queries, each solved in a fresh solver context ((reset) and
;   (set-logic ALL) between queries; no learned state carries across queries)
; target: the compiler's overflow-flag definitions for add, sub, and mul over signed and
;   unsigned 32-bit and 64-bit operands (cold/verify/verify_build.cpp overflow_definition(),
;   selected per cold/codegen/llvm_emit.cpp llvm.*.with.overflow intrinsic choice)
; property: exists a, b: flag_compiler(a, b) XOR flag_canonical(a, b) is UNSAT for every
;   operation and sort, i.e. the compiler's flag equals the canonical mathematical flag.
; canonical forms: unsigned add (a+b) >= 2^w via (_ zero_extend w) widening; signed add and
;   signed sub via sign-extended widening against [-2^(w-1), 2^(w-1)-1]; unsigned sub a < b
;   widened; mul via the widened product against 2^w (unsigned) or the signed interval
;   (signed). The compiler definitions are transcribed verbatim.
(set-logic ALL)
; --- query 01: compiler add s32 vs canonical mathematical definition ---
(define-fun tether_ovf_add_s32 ((a (_ BitVec 32)) (b (_ BitVec 32))) Bool (let ((r (bvadd a b))) (and (= ((_ extract 31 31) a) ((_ extract 31 31) b)) (not (= ((_ extract 31 31) a) ((_ extract 31 31) r))))))
(define-fun canonical_ovf ((a (_ BitVec 32)) (b (_ BitVec 32))) Bool (let ((sum (bvadd ((_ sign_extend 32) a) ((_ sign_extend 32) b)))) (not (and (bvsle (_ bv18446744071562067968 64) sum) (bvsle sum (_ bv2147483647 64))))))
(declare-fun a () (_ BitVec 32))
(declare-fun b () (_ BitVec 32))
(assert (xor (tether_ovf_add_s32 a b) (canonical_ovf a b)))
(check-sat)