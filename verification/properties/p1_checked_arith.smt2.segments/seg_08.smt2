
; --- query 09: compiler mul s32 vs canonical mathematical definition ---
(define-fun tether_ovf_mul_s32 ((a (_ BitVec 32)) (b (_ BitVec 32))) Bool (let ((p (bvmul ((_ sign_extend 32) a) ((_ sign_extend 32) b)))) (not (= p ((_ sign_extend 32) ((_ extract 31 0) p))))))
(define-fun canonical_ovf ((a (_ BitVec 32)) (b (_ BitVec 32))) Bool (let ((p (bvmul ((_ sign_extend 32) a) ((_ sign_extend 32) b)))) (not (and (bvsle (_ bv18446744071562067968 64) p) (bvsle p (_ bv2147483647 64))))))
(declare-fun a () (_ BitVec 32))
(declare-fun b () (_ BitVec 32))
(assert (xor (tether_ovf_mul_s32 a b) (canonical_ovf a b)))
(check-sat)