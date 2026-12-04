
(reset)
(set-logic ALL)

; --- query 03: compiler add u32 vs canonical mathematical definition ---
(define-fun tether_ovf_add_u32 ((a (_ BitVec 32)) (b (_ BitVec 32))) Bool (let ((r (bvadd a b))) (bvult r a)))
(define-fun canonical_ovf ((a (_ BitVec 32)) (b (_ BitVec 32))) Bool (let ((sum (bvadd ((_ zero_extend 32) a) ((_ zero_extend 32) b)))) (not (= ((_ extract 63 32) sum) (_ bv0 32)))))
(declare-fun a () (_ BitVec 32))
(declare-fun b () (_ BitVec 32))
(assert (xor (tether_ovf_add_u32 a b) (canonical_ovf a b)))
(check-sat)