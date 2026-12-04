
(reset)
(set-logic ALL)

; --- query 05: compiler sub s32 vs canonical mathematical definition ---
(define-fun tether_ovf_sub_s32 ((a (_ BitVec 32)) (b (_ BitVec 32))) Bool (let ((r (bvsub a b))) (and (not (= ((_ extract 31 31) a) ((_ extract 31 31) b))) (not (= ((_ extract 31 31) a) ((_ extract 31 31) r))))))
(define-fun canonical_ovf ((a (_ BitVec 32)) (b (_ BitVec 32))) Bool (let ((diff (bvsub ((_ sign_extend 32) a) ((_ sign_extend 32) b)))) (not (and (bvsle (_ bv18446744071562067968 64) diff) (bvsle diff (_ bv2147483647 64))))))
(declare-fun a () (_ BitVec 32))
(declare-fun b () (_ BitVec 32))
(assert (xor (tether_ovf_sub_s32 a b) (canonical_ovf a b)))
(check-sat)