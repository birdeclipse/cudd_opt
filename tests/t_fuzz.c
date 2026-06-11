#include "t_util.h"
#include "bdec.h"

/* Deterministic fuzz: 200 random constraint conjunctions. Invariants per
   iteration: decomposition is exact, every leaf respects max_support
   (residual exempt), and the manager has zero leaked refs at the end. */

static unsigned long lcg_state = 12345;
static unsigned lcg(unsigned m) {
    lcg_state = lcg_state * 6364136223846793005UL + 1442695040888963407UL;
    return (unsigned)((lcg_state >> 33) % m);
}

/* Random conjunction of nterms small relations over nv vars; ref'd.
   Every switch case leaves term with exactly one caller-owned ref. */
static DdNode *rand_constraint(DdManager *dd, int nv, int nterms) {
    DdNode *F = Cudd_ReadOne(dd); Cudd_Ref(F);
    for (int t = 0; t < nterms; t++) {
        DdNode *a = Cudd_bddIthVar(dd, (int)lcg((unsigned)nv));
        DdNode *b = Cudd_bddIthVar(dd, (int)lcg((unsigned)nv));
        DdNode *c = Cudd_bddIthVar(dd, (int)lcg((unsigned)nv));
        DdNode *term = NULL;
        switch (lcg(5)) {
        case 0:                          /* a <-> b */
            term = Cudd_bddXnor(dd, a, b); CHECK(term); Cudd_Ref(term);
            break;
        case 1:                          /* a ^ b */
            term = Cudd_bddXor(dd, a, b); CHECK(term); Cudd_Ref(term);
            break;
        case 2:                          /* a -> b */
            term = Cudd_bddOr(dd, Cudd_Not(a), b); CHECK(term); Cudd_Ref(term);
            break;
        case 3: {                        /* c <-> (a & b) */
            DdNode *ab = Cudd_bddAnd(dd, a, b); CHECK(ab); Cudd_Ref(ab);
            term = Cudd_bddXnor(dd, c, ab); CHECK(term); Cudd_Ref(term);
            Cudd_RecursiveDeref(dd, ab);
            break;
        }
        default: {                       /* a | b | !c (3-lit clause) */
            DdNode *ab = Cudd_bddOr(dd, a, b); CHECK(ab); Cudd_Ref(ab);
            term = Cudd_bddOr(dd, ab, Cudd_Not(c)); CHECK(term); Cudd_Ref(term);
            Cudd_RecursiveDeref(dd, ab);
            break;
        }
        }
        DdNode *nf = Cudd_bddAnd(dd, F, term); CHECK(nf); Cudd_Ref(nf);
        Cudd_RecursiveDeref(dd, term);
        Cudd_RecursiveDeref(dd, F);
        F = nf;
    }
    return F;
}

/* Decompose F with o; check exactness and leaf bounds. Exempt from the
   bound: the residual, and phase-0 DEF (Skolem) peels — exempt by design
   (see bdec_peel.c), support = {x} ∪ support(g). DEF tags only come from
   phase-0 peel: the recognizer skips tagged leaves and never emits DEF. */
static void run_profile(DdManager *dd, DdNode *F, const BdecOptions *o,
                        int iter, unsigned long entry_state) {
    BdecResult *r = Bdec_Decompose(dd, F, o);
    CHECK(r != NULL);
    if (r->exact != 1)
        fprintf(stderr, "fuzz: inexact at iter %d (entry lcg_state=%lu, "
                "max_support=%d, pattern=%d)\n",
                iter, entry_state, o->max_support, o->enable_pattern);
    CHECK(r->exact == 1);
    for (int i = 0; i < r->n; i++) {
        if (r->c[i].phase == 0 && r->c[i].pattern == BDEC_PAT_DEF) continue;
        CHECK(Cudd_SupportSize(dd, r->c[i].bdd) <= o->max_support);
    }
    Bdec_ResultFree(r);
}

int main(void) {
    for (int iter = 0; iter < 200; iter++) {
        unsigned long entry_state = lcg_state;   /* replay seed for iter */
        DdManager *dd = Cudd_Init(0, 0, CUDD_UNIQUE_SLOTS, CUDD_CACHE_SLOTS, 0);
        CHECK(dd != NULL);
        int nv = 8 + (int)lcg(12);
        DdNode *F = rand_constraint(dd, nv, 3 + (int)lcg(8));

        BdecOptions o; Bdec_DefaultOptions(&o);
        o.max_support = 4;
        run_profile(dd, F, &o, iter, entry_state);

        if (iter % 10 == 0) {
            /* second profile: stock defaults (max_support=8, pattern
               recognizer on) — exercises recognizer on random funcs */
            BdecOptions od; Bdec_DefaultOptions(&od);
            run_profile(dd, F, &od, iter, entry_state);
        }

        Cudd_RecursiveDeref(dd, F);
        CHECK(Cudd_CheckZeroRef(dd) == 0);
        Cudd_Quit(dd);
    }
    printf("ok\n");
    return 0;
}
