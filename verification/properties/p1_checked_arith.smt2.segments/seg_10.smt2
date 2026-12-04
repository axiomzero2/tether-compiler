
; --- query 11: compiler mul u32 vs canonical mathematical definition ---
(define-fun tether_ovf_mul_u32 ((a (_ BitVec 32)) (b (_ BitVec 32))) Bool (let ((p (bvmul ((_ zero_extend 32) a) ((_ zero_extend 32) b)))) (not (= p ((_ zero_extend 32) ((_ extract 31 0) p))))))
(define-fun canonical_ovf ((a (_ BitVec 32)) (b (_ BitVec 32))) Bool (bvuge (bvmul ((_ zero_extend 32) a) ((_ zero_extend 32) b)) (_ bv4294967296 64)))
(declare-fun a () (_ BitVec 32))
(declare-fun b () (_ BitVec 32))
(assert (xor (tether_ovf_mul_u32 a b) (canonical_ovf a b)))
(check-sat)