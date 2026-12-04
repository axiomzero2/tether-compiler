
; --- query 10: compiler mul s64 vs canonical mathematical definition ---
(define-fun tether_ovf_mul_s64 ((a (_ BitVec 64)) (b (_ BitVec 64))) Bool (let ((p (bvmul ((_ sign_extend 64) a) ((_ sign_extend 64) b)))) (not (= p ((_ sign_extend 64) ((_ extract 63 0) p))))))
(define-fun canonical_ovf ((a (_ BitVec 64)) (b (_ BitVec 64))) Bool (let ((p (bvmul ((_ sign_extend 64) a) ((_ sign_extend 64) b)))) (not (and (bvsle (_ bv340282366920938463454151235394913435648 128) p) (bvsle p (_ bv9223372036854775807 128))))))
(declare-fun a () (_ BitVec 64))
(declare-fun b () (_ BitVec 64))
(assert (xor (tether_ovf_mul_s64 a b) (canonical_ovf a b)))
(check-sat)