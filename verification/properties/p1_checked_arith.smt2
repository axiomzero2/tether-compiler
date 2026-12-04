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

(reset)
(set-logic ALL)

; --- query 02: compiler add s64 vs canonical mathematical definition ---
(define-fun tether_ovf_add_s64 ((a (_ BitVec 64)) (b (_ BitVec 64))) Bool (let ((r (bvadd a b))) (and (= ((_ extract 63 63) a) ((_ extract 63 63) b)) (not (= ((_ extract 63 63) a) ((_ extract 63 63) r))))))
(define-fun canonical_ovf ((a (_ BitVec 64)) (b (_ BitVec 64))) Bool (let ((sum (bvadd ((_ sign_extend 64) a) ((_ sign_extend 64) b)))) (not (and (bvsle (_ bv340282366920938463454151235394913435648 128) sum) (bvsle sum (_ bv9223372036854775807 128))))))
(declare-fun a () (_ BitVec 64))
(declare-fun b () (_ BitVec 64))
(assert (xor (tether_ovf_add_s64 a b) (canonical_ovf a b)))
(check-sat)

(reset)
(set-logic ALL)

; --- query 03: compiler add u32 vs canonical mathematical definition ---
(define-fun tether_ovf_add_u32 ((a (_ BitVec 32)) (b (_ BitVec 32))) Bool (let ((r (bvadd a b))) (bvult r a)))
(define-fun canonical_ovf ((a (_ BitVec 32)) (b (_ BitVec 32))) Bool (let ((sum (bvadd ((_ zero_extend 32) a) ((_ zero_extend 32) b)))) (not (= ((_ extract 63 32) sum) (_ bv0 32)))))
(declare-fun a () (_ BitVec 32))
(declare-fun b () (_ BitVec 32))
(assert (xor (tether_ovf_add_u32 a b) (canonical_ovf a b)))
(check-sat)

(reset)
(set-logic ALL)

; --- query 04: compiler add u64 vs canonical mathematical definition ---
(define-fun tether_ovf_add_u64 ((a (_ BitVec 64)) (b (_ BitVec 64))) Bool (let ((r (bvadd a b))) (bvult r a)))
(define-fun canonical_ovf ((a (_ BitVec 64)) (b (_ BitVec 64))) Bool (let ((sum (bvadd ((_ zero_extend 64) a) ((_ zero_extend 64) b)))) (not (= ((_ extract 127 64) sum) (_ bv0 64)))))
(declare-fun a () (_ BitVec 64))
(declare-fun b () (_ BitVec 64))
(assert (xor (tether_ovf_add_u64 a b) (canonical_ovf a b)))
(check-sat)

(reset)
(set-logic ALL)

; --- query 05: compiler sub s32 vs canonical mathematical definition ---
(define-fun tether_ovf_sub_s32 ((a (_ BitVec 32)) (b (_ BitVec 32))) Bool (let ((r (bvsub a b))) (and (not (= ((_ extract 31 31) a) ((_ extract 31 31) b))) (not (= ((_ extract 31 31) a) ((_ extract 31 31) r))))))
(define-fun canonical_ovf ((a (_ BitVec 32)) (b (_ BitVec 32))) Bool (let ((diff (bvsub ((_ sign_extend 32) a) ((_ sign_extend 32) b)))) (not (and (bvsle (_ bv18446744071562067968 64) diff) (bvsle diff (_ bv2147483647 64))))))
(declare-fun a () (_ BitVec 32))
(declare-fun b () (_ BitVec 32))
(assert (xor (tether_ovf_sub_s32 a b) (canonical_ovf a b)))
(check-sat)

(reset)
(set-logic ALL)

; --- query 06: compiler sub s64 vs canonical mathematical definition ---
(define-fun tether_ovf_sub_s64 ((a (_ BitVec 64)) (b (_ BitVec 64))) Bool (let ((r (bvsub a b))) (and (not (= ((_ extract 63 63) a) ((_ extract 63 63) b))) (not (= ((_ extract 63 63) a) ((_ extract 63 63) r))))))
(define-fun canonical_ovf ((a (_ BitVec 64)) (b (_ BitVec 64))) Bool (let ((diff (bvsub ((_ sign_extend 64) a) ((_ sign_extend 64) b)))) (not (and (bvsle (_ bv340282366920938463454151235394913435648 128) diff) (bvsle diff (_ bv9223372036854775807 128))))))
(declare-fun a () (_ BitVec 64))
(declare-fun b () (_ BitVec 64))
(assert (xor (tether_ovf_sub_s64 a b) (canonical_ovf a b)))
(check-sat)

(reset)
(set-logic ALL)

; --- query 07: compiler sub u32 vs canonical mathematical definition ---
(define-fun tether_ovf_sub_u32 ((a (_ BitVec 32)) (b (_ BitVec 32))) Bool (let ((r (bvsub a b))) (bvult a b)))
(define-fun canonical_ovf ((a (_ BitVec 32)) (b (_ BitVec 32))) Bool (bvult ((_ zero_extend 32) a) ((_ zero_extend 32) b)))
(declare-fun a () (_ BitVec 32))
(declare-fun b () (_ BitVec 32))
(assert (xor (tether_ovf_sub_u32 a b) (canonical_ovf a b)))
(check-sat)

; --- query 08: compiler sub u64 vs canonical mathematical definition ---
(define-fun tether_ovf_sub_u64 ((a (_ BitVec 64)) (b (_ BitVec 64))) Bool (let ((r (bvsub a b))) (bvult a b)))
(define-fun canonical_ovf ((a (_ BitVec 64)) (b (_ BitVec 64))) Bool (bvult ((_ zero_extend 64) a) ((_ zero_extend 64) b)))
(declare-fun a () (_ BitVec 64))
(declare-fun b () (_ BitVec 64))
(assert (xor (tether_ovf_sub_u64 a b) (canonical_ovf a b)))
(check-sat)

; --- query 09: compiler mul s32 vs canonical mathematical definition ---
(define-fun tether_ovf_mul_s32 ((a (_ BitVec 32)) (b (_ BitVec 32))) Bool (let ((p (bvmul ((_ sign_extend 32) a) ((_ sign_extend 32) b)))) (not (= p ((_ sign_extend 32) ((_ extract 31 0) p))))))
(define-fun canonical_ovf ((a (_ BitVec 32)) (b (_ BitVec 32))) Bool (let ((p (bvmul ((_ sign_extend 32) a) ((_ sign_extend 32) b)))) (not (and (bvsle (_ bv18446744071562067968 64) p) (bvsle p (_ bv2147483647 64))))))
(declare-fun a () (_ BitVec 32))
(declare-fun b () (_ BitVec 32))
(assert (xor (tether_ovf_mul_s32 a b) (canonical_ovf a b)))
(check-sat)

; --- query 10: compiler mul s64 vs canonical mathematical definition ---
(define-fun tether_ovf_mul_s64 ((a (_ BitVec 64)) (b (_ BitVec 64))) Bool (let ((p (bvmul ((_ sign_extend 64) a) ((_ sign_extend 64) b)))) (not (= p ((_ sign_extend 64) ((_ extract 63 0) p))))))
(define-fun canonical_ovf ((a (_ BitVec 64)) (b (_ BitVec 64))) Bool (let ((p (bvmul ((_ sign_extend 64) a) ((_ sign_extend 64) b)))) (not (and (bvsle (_ bv340282366920938463454151235394913435648 128) p) (bvsle p (_ bv9223372036854775807 128))))))
(declare-fun a () (_ BitVec 64))
(declare-fun b () (_ BitVec 64))
(assert (xor (tether_ovf_mul_s64 a b) (canonical_ovf a b)))
(check-sat)

; --- query 11: compiler mul u32 vs canonical mathematical definition ---
(define-fun tether_ovf_mul_u32 ((a (_ BitVec 32)) (b (_ BitVec 32))) Bool (let ((p (bvmul ((_ zero_extend 32) a) ((_ zero_extend 32) b)))) (not (= p ((_ zero_extend 32) ((_ extract 31 0) p))))))
(define-fun canonical_ovf ((a (_ BitVec 32)) (b (_ BitVec 32))) Bool (bvuge (bvmul ((_ zero_extend 32) a) ((_ zero_extend 32) b)) (_ bv4294967296 64)))
(declare-fun a () (_ BitVec 32))
(declare-fun b () (_ BitVec 32))
(assert (xor (tether_ovf_mul_u32 a b) (canonical_ovf a b)))
(check-sat)

; --- query 12: compiler mul u64 vs canonical mathematical definition ---
(define-fun tether_ovf_mul_u64 ((a (_ BitVec 64)) (b (_ BitVec 64))) Bool (let ((p (bvmul ((_ zero_extend 64) a) ((_ zero_extend 64) b)))) (not (= p ((_ zero_extend 64) ((_ extract 63 0) p))))))
(define-fun canonical_ovf ((a (_ BitVec 64)) (b (_ BitVec 64))) Bool (bvuge (bvmul ((_ zero_extend 64) a) ((_ zero_extend 64) b)) (_ bv18446744073709551616 128)))
(declare-fun a () (_ BitVec 64))
(declare-fun b () (_ BitVec 64))
(assert (xor (tether_ovf_mul_u64 a b) (canonical_ovf a b)))
(check-sat)
