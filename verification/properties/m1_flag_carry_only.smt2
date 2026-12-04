; CEP-SMT-01 negative control m1_flag_carry_only
; profile: ARITHMETIC (negative control)
; bounds: 50 steps / 50 path conditions / 10 loop iterations / 30 s solver / 512 MiB /
;   10 counterexamples
; mutation: P1's add check is weakened to the unsigned carry-out-only form (msb carry:
;   (bvult (bvadd a b) a)). For unsigned operands that form equals the canonical flag, so the
;   weakened definition is applied to SIGNED i32 operands and compared against the signed
;   canonical definition (sign-extended widening against [-2^31, 2^31-1]). Expects SAT with a
;   signed-overflow counterexample; the second block pins the hand-minimized witness.
(set-logic ALL)
(define-fun flag_mutated_carry_only ((a (_ BitVec 32)) (b (_ BitVec 32))) Bool (let ((r (bvadd a b))) (bvult r a)))
(define-fun flag_canonical ((a (_ BitVec 32)) (b (_ BitVec 32))) Bool (let ((sum (bvadd ((_ sign_extend 32) a) ((_ sign_extend 32) b)))) (not (and (bvsle (_ bv18446744071562067968 64) sum) (bvsle sum (_ bv2147483647 64))))))
; --- raw query ---
(declare-fun a () (_ BitVec 32))
(declare-fun b () (_ BitVec 32))
(assert (xor (flag_mutated_carry_only a b) (flag_canonical a b)))
(check-sat)
(get-value (a b))

; --- minimized witness: a = 1, b = 2147483647 (signed overflow, no carry-out) ---
(assert (= a (_ bv1 32)))
(assert (= b (_ bv2147483647 32)))
(assert (xor (flag_mutated_carry_only a b) (flag_canonical a b)))
(check-sat)
(get-value (a b))
