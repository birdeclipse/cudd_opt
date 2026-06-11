/* bdec CLI: decompose / check / gen-test / emit-sva / emit-smt2 /
 * dump-blif.
 *
 * Artifact layout (outdir, written by decompose):
 *   F.dddmp        canonical re-store of the input BDD (self-contained check)
 *   c%04d.dddmp    one file per constraint block
 *   residual.dddmp residual BDD, only if decomposition is inexact
 *   blocks.txt     machine-readable: one line per block "<file> <pat> <phase>"
 *   manifest.json  human-readable summary (write-only from C)
 *
 * Exit codes: 0 ok / 1 usage-or-io error / 2 not-exact (or check mismatch).
 */
#include "bdec.h"
#include "bdec_pattern.h"
#include "bdec_smt2.h"
#include "bdec_sva.h"
#include "dddmp.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <errno.h>

#define BDEC_PATH_MAX 4096

static void die(const char *msg) {
    fprintf(stderr, "bdec: %s\n", msg);
    exit(1);
}

static void die2(const char *msg, const char *arg) {
    fprintf(stderr, "bdec: %s: %s\n", msg, arg);
    exit(1);
}

/* dir + "/" + name -> buf; dies on truncation */
static void join_path(char *buf, size_t sz, const char *dir,
                      const char *name) {
    int n = snprintf(buf, sz, "%s/%s", dir, name);
    if (n < 0 || (size_t)n >= sz) die("path too long");
}

/* NULL on failure (missing file, parse error); ref'd node on success.
 * DDDMP_VAR_MATCHIDS keeps stored var ids; dddmp rebuilds nodes via
 * Cudd_bddIthVar, which auto-creates missing vars in a fresh manager. */
static DdNode *load_bdd(DdManager *dd, const char *path) {
    FILE *fp = fopen(path, "r");
    if (!fp) return NULL;
    DdNode *f = Dddmp_cuddBddLoad(dd, DDDMP_VAR_MATCHIDS, NULL, NULL, NULL,
                                  DDDMP_MODE_TEXT, (char *)path, fp);
    fclose(fp);
    return f;
}

/* 0 on success, -1 on failure */
static int store_bdd(DdManager *dd, DdNode *f, const char *path) {
    FILE *fp = fopen(path, "w");
    if (!fp) return -1;
    int rc = Dddmp_cuddBddStore(dd, NULL, f, NULL, NULL, DDDMP_MODE_TEXT,
                                DDDMP_VARIDS, (char *)path, fp);
    if (fclose(fp) != 0) return -1;
    return rc == DDDMP_SUCCESS ? 0 : -1;
}

static const char *pat_name(BdecPattern p) {
    switch (p) {
        case BDEC_PAT_CONST:     return "const";
        case BDEC_PAT_EQ:        return "eq";
        case BDEC_PAT_NEQ:       return "neq";
        case BDEC_PAT_DEF:       return "def";
        case BDEC_PAT_PARITY:    return "parity";
        case BDEC_PAT_ONEHOT:    return "onehot";
        case BDEC_PAT_ATMOSTONE: return "atmostone";
        case BDEC_PAT_IMPL:      return "impl";
        default:                 return "none";
    }
}

static int arg_int(const char *opt, const char *s) {
    char *end;
    long v = strtol(s, &end, 10);
    if (*s == '\0' || *end != '\0' || v < 0) die2("bad integer for", opt);
    return (int)v;
}

/* ---------------------------------------------------------------- */
/* decompose <in> -o <outdir> [--max-support N] [--max-shared N]    */
/*           [--no-pattern] [--timeout-ms N]                        */
/* ---------------------------------------------------------------- */

static void write_blocks_txt(const char *outdir, const BdecResult *r) {
    char path[BDEC_PATH_MAX];
    join_path(path, sizeof path, outdir, "blocks.txt");
    FILE *fp = fopen(path, "w");
    if (!fp) die2("cannot write", path);
    /* header: number of block lines that follow (constraints + residual);
     * check uses it as a tamper/corruption guard */
    fprintf(fp, "# count=%d\n", r->n + (r->residual ? 1 : 0));
    for (int i = 0; i < r->n; i++)
        fprintf(fp, "c%04d.dddmp %s %d\n", i, pat_name(r->c[i].pattern),
                r->c[i].phase);
    if (r->residual) fprintf(fp, "residual.dddmp none 2\n");
    if (fclose(fp) != 0) die2("write failed", path);
}

static void write_manifest(const char *outdir, DdManager *dd,
                           const BdecResult *r) {
    char path[BDEC_PATH_MAX];
    join_path(path, sizeof path, outdir, "manifest.json");
    FILE *fp = fopen(path, "w");
    if (!fp) die2("cannot write", path);
    fprintf(fp, "{\n");
    fprintf(fp, "  \"exact\": %s,\n", r->exact ? "true" : "false");
    fprintf(fp, "  \"n\": %d,\n", r->n);
    fprintf(fp, "  \"residual\": %s,\n", r->residual ? "true" : "false");
    fprintf(fp, "  \"constraints\": [\n");
    /* support arrays = CUDD var indices -- same namespace as names.txt
     * and v<N> in emit-smt2; pattern strings are informational
     * (decompose-time); emit commands re-derive tags from BDDs */
    for (int i = 0; i < r->n; i++) {
        int *idx = NULL;
        int ns = Cudd_SupportIndices(dd, r->c[i].bdd, &idx);
        if (ns < 0) die("out of memory computing support");
        fprintf(fp, "    {\"file\": \"c%04d.dddmp\", \"pattern\": \"%s\", "
                    "\"phase\": %d, \"support\": [",
                i, pat_name(r->c[i].pattern), r->c[i].phase);
        for (int j = 0; j < ns; j++)
            fprintf(fp, "%s%d", j ? ", " : "", idx[j]);
        fprintf(fp, "]}%s\n", i + 1 < r->n ? "," : "");
        free(idx);
    }
    fprintf(fp, "  ]\n}\n");
    if (fclose(fp) != 0) die2("write failed", path);
}

static int cmd_decompose(int argc, char **argv) {
    const char *in = NULL, *outdir = NULL;
    BdecOptions o;
    Bdec_DefaultOptions(&o);
    for (int i = 0; i < argc; i++) {
        if (!strcmp(argv[i], "-o")) {
            if (++i >= argc) die("-o requires an argument");
            outdir = argv[i];
        } else if (!strcmp(argv[i], "--max-support")) {
            if (++i >= argc) die("--max-support requires an argument");
            o.max_support = arg_int("--max-support", argv[i]);
        } else if (!strcmp(argv[i], "--max-shared")) {
            if (++i >= argc) die("--max-shared requires an argument");
            o.max_shared = arg_int("--max-shared", argv[i]);
        } else if (!strcmp(argv[i], "--no-pattern")) {
            o.enable_pattern = 0;
        } else if (!strcmp(argv[i], "--timeout-ms")) {
            if (++i >= argc) die("--timeout-ms requires an argument");
            o.timeout_ms = (unsigned long)arg_int("--timeout-ms", argv[i]);
        } else if (argv[i][0] == '-') {
            die2("unknown option", argv[i]);
        } else if (!in) {
            in = argv[i];
        } else {
            die2("unexpected argument", argv[i]);
        }
    }
    if (!in || !outdir)
        die("usage: bdec decompose <in.dddmp> -o <outdir> [--max-support N] "
            "[--max-shared N] [--no-pattern] [--timeout-ms N]");

    /* single-level mkdir: parent must exist (no shell, no mkdir -p) */
    if (mkdir(outdir, 0777) != 0 && errno != EEXIST)
        die2("cannot create output dir (parent must exist)", outdir);

    DdManager *dd = Cudd_Init(0, 0, CUDD_UNIQUE_SLOTS, CUDD_CACHE_SLOTS, 0);
    if (!dd) die("Cudd_Init failed");
    DdNode *F = load_bdd(dd, in);
    if (!F) die2("cannot load BDD from", in);

    BdecResult *r = Bdec_Decompose(dd, F, &o);
    if (!r) die("decomposition failed");

    char path[BDEC_PATH_MAX];
    join_path(path, sizeof path, outdir, "F.dddmp");
    if (store_bdd(dd, F, path) != 0) die2("cannot write", path);
    for (int i = 0; i < r->n; i++) {
        char name[32];
        snprintf(name, sizeof name, "c%04d.dddmp", i);
        join_path(path, sizeof path, outdir, name);
        if (store_bdd(dd, r->c[i].bdd, path) != 0) die2("cannot write", path);
    }
    if (r->residual) {
        join_path(path, sizeof path, outdir, "residual.dddmp");
        if (store_bdd(dd, r->residual, path) != 0) die2("cannot write", path);
    }
    write_blocks_txt(outdir, r);
    write_manifest(outdir, dd, r);

    int exact = r->exact;
    printf("blocks=%d residual=%s exact=%s\n", r->n,
           r->residual ? "yes" : "no", exact ? "yes" : "no");

    Bdec_ResultFree(r);
    Cudd_RecursiveDeref(dd, F);
    int leaked = Cudd_CheckZeroRef(dd);
    if (leaked) fprintf(stderr, "bdec: warning: %d leaked refs\n", leaked);
    Cudd_Quit(dd);
    return exact ? 0 : 2;
}

/* ---------------------------------------------------------------- */
/* shared artifact loader (check / emit-sva / emit-smt2)            */
/* ---------------------------------------------------------------- */

/* Load F.dddmp plus every block listed in blocks.txt into a fresh
 * BdecResult; dies (exit 1) on any IO/parse error. The residual line
 * (filename "residual.dddmp") goes through Bdec_ResultSetResidual,
 * not Bdec_ResultAdd: emitters treat the residual specially (SVA
 * marks it with a comment), while for the conjunction check the
 * distinction is irrelevant -- Bdec_Conjoin ANDs blocks and residual
 * alike, so check behaves exactly as it did when it conjoined the
 * residual as a normal block (both exact). Pattern names in
 * blocks.txt are informational only; tags are re-derived via
 * BdecRecognizeAll (authoritative). Finally verifies the loaded
 * blocks reproduce F, dying with exit 2 otherwise: every consumer
 * (check and emit alike) gets the same exactness guarantee. */
static void load_result(const char *dir, DdManager *dd, DdNode **F_out,
                        BdecResult **r_out) {
    char path[BDEC_PATH_MAX];
    join_path(path, sizeof path, dir, "F.dddmp");
    DdNode *F = load_bdd(dd, path);
    if (!F) die2("cannot load BDD from", path);

    join_path(path, sizeof path, dir, "blocks.txt");
    FILE *fp = fopen(path, "r");
    if (!fp) die2("cannot open", path);

    /* tamper/corruption guard -- count must match: an added or removed
     * block line could otherwise shrink an inexact conjunction exactly
     * onto F. Old-format files (no header) are rejected. */
    char line[1024];
    int expected = -1;
    if (!fgets(line, sizeof line, fp) ||
        sscanf(line, "# count=%d", &expected) != 1 || expected < 0) {
        fclose(fp);
        die("blocks.txt: missing or malformed '# count=' header");
    }
    int actual = 0;
    char name[512];
    while (fgets(line, sizeof line, fp))
        if (sscanf(line, "%511s", name) == 1) actual++;
    if (actual != expected) {
        fclose(fp);
        fprintf(stderr, "bdec: blocks.txt: header count=%d but found %d "
                "block lines\n", expected, actual);
        exit(1);
    }
    rewind(fp);
    if (!fgets(line, sizeof line, fp)) { /* re-skip header */
        fclose(fp);
        die("blocks.txt: read failed");
    }

    BdecResult *r = Bdec_ResultNew(dd);
    if (!r) { fclose(fp); die("out of memory"); }
    while (fgets(line, sizeof line, fp)) {
        char pat[32];
        int phase;
        if (sscanf(line, "%511s", name) != 1) continue; /* blank line */
        if (sscanf(line, "%511s %31s %d", name, pat, &phase) != 3) {
            fclose(fp);
            die("blocks.txt: malformed block line");
        }
        join_path(path, sizeof path, dir, name);
        DdNode *b = load_bdd(dd, path);
        if (!b) { fclose(fp); die2("cannot load BDD from", path); }
        int rc = strcmp(name, "residual.dddmp") == 0
                     ? Bdec_ResultSetResidual(r, b)
                     : Bdec_ResultAdd(r, b, phase);
        Cudd_RecursiveDeref(dd, b); /* result holds its own ref */
        if (rc != 0) { fclose(fp); die("out of memory"); }
    }
    fclose(fp);

    BdecRecognizeAll(dd, r);

    /* emit must never trust disk artifacts -- one conjoin + pointer
     * compare buys the same guarantee check provides */
    if (!Bdec_Verify(r, F)) {
        fprintf(stderr, "bdec: artifact verification failed: blocks do not "
                "reproduce F (tampered or corrupt outdir)\n");
        exit(2);
    }

    *F_out = F;
    *r_out = r;
}

/* ---------------------------------------------------------------- */
/* check <outdir>                                                   */
/* ---------------------------------------------------------------- */

static int cmd_check(int argc, char **argv) {
    if (argc != 1) die("usage: bdec check <outdir>");

    /* FRESH manager on purpose: catches decompositions that only verify
     * in the manager state they were produced in */
    DdManager *dd = Cudd_Init(0, 0, CUDD_UNIQUE_SLOTS, CUDD_CACHE_SLOTS, 0);
    if (!dd) die("Cudd_Init failed");

    DdNode *F = NULL;
    BdecResult *r = NULL;
    /* load_result verifies the conjunction against F and exits 2 on
     * mismatch; reaching this point means the artifacts are exact */
    load_result(argv[0], dd, &F, &r);
    printf("exact\n");

    Bdec_ResultFree(r);
    Cudd_RecursiveDeref(dd, F);
    int leaked = Cudd_CheckZeroRef(dd);
    if (leaked) fprintf(stderr, "bdec: warning: %d leaked refs\n", leaked);
    Cudd_Quit(dd);
    return 0;
}

/* ---------------------------------------------------------------- */
/* emit-sva <outdir> -o <file> [-n names.txt]                       */
/* emit-smt2 <outdir> -o <file>                                     */
/* ---------------------------------------------------------------- */

/* names.txt: lines "<idx> <name>", idx is a CUDD var index. Returns a
 * calloc'd array sized Cudd_ReadSize(dd) with strdup'd entries (NULL
 * where unnamed; duplicates: last entry wins). Dies on malformed
 * lines or out-of-range indices. */
static char **load_names(const char *path, DdManager *dd) {
    int size = Cudd_ReadSize(dd);
    char **names = calloc(size > 0 ? (size_t)size : 1, sizeof(char *));
    if (!names) die("out of memory");
    FILE *fp = fopen(path, "r");
    if (!fp) die2("cannot open", path);
    char line[1024];
    char name[512];
    while (fgets(line, sizeof line, fp)) {
        int idx;
        if (sscanf(line, "%511s", name) != 1) continue; /* blank line */
        if (sscanf(line, "%d %511s", &idx, name) != 2) {
            fclose(fp);
            die2("malformed names line in", path);
        }
        if (idx < 0 || idx >= size) {
            fclose(fp);
            fprintf(stderr, "bdec: names index %d out of range "
                    "(manager has %d vars)\n", idx, size);
            exit(1);
        }
        free(names[idx]);
        names[idx] = strdup(name);
        if (!names[idx]) { fclose(fp); die("out of memory"); }
    }
    fclose(fp);
    return names;
}

static void free_names(char **names, int size) {
    if (!names) return;
    for (int i = 0; i < size; i++) free(names[i]);
    free(names);
}

static int cmd_emit_sva(int argc, char **argv) {
    const char *dir = NULL, *out = NULL, *names_path = NULL;
    for (int i = 0; i < argc; i++) {
        if (!strcmp(argv[i], "-o")) {
            if (++i >= argc) die("-o requires an argument");
            out = argv[i];
        } else if (!strcmp(argv[i], "-n")) {
            if (++i >= argc) die("-n requires an argument");
            names_path = argv[i];
        } else if (argv[i][0] == '-') {
            die2("unknown option", argv[i]);
        } else if (!dir) {
            dir = argv[i];
        } else {
            die2("unexpected argument", argv[i]);
        }
    }
    if (!dir || !out)
        die("usage: bdec emit-sva <outdir> -o <file> [-n names.txt]\n"
            "      names.txt lines '<idx> <name>' map CUDD var indices "
            "to names");

    DdManager *dd = Cudd_Init(0, 0, CUDD_UNIQUE_SLOTS, CUDD_CACHE_SLOTS, 0);
    if (!dd) die("Cudd_Init failed");
    DdNode *F = NULL;
    BdecResult *r = NULL;
    load_result(dir, dd, &F, &r);

    /* names array allocated after load: only then does the manager
     * know its variable count for index bounds-checking */
    char **names = names_path ? load_names(names_path, dd) : NULL;

    FILE *fp = fopen(out, "w");
    if (!fp) die2("cannot write", out);
    int rc = BdecSvaEmit(dd, r, names, fp);
    if (fclose(fp) != 0) die2("write failed", out);
    if (rc != 0) die("emission failed (oversized SOP?)");

    free_names(names, Cudd_ReadSize(dd));
    Bdec_ResultFree(r);
    Cudd_RecursiveDeref(dd, F);
    int leaked = Cudd_CheckZeroRef(dd);
    if (leaked) fprintf(stderr, "bdec: warning: %d leaked refs\n", leaked);
    Cudd_Quit(dd);
    return 0;
}

static int cmd_emit_smt2(int argc, char **argv) {
    const char *dir = NULL, *out = NULL;
    for (int i = 0; i < argc; i++) {
        if (!strcmp(argv[i], "-o")) {
            if (++i >= argc) die("-o requires an argument");
            out = argv[i];
        } else if (argv[i][0] == '-') {
            die2("unknown option", argv[i]);
        } else if (!dir) {
            dir = argv[i];
        } else {
            die2("unexpected argument", argv[i]);
        }
    }
    if (!dir || !out)
        die("usage: bdec emit-smt2 <outdir> -o <file>");

    DdManager *dd = Cudd_Init(0, 0, CUDD_UNIQUE_SLOTS, CUDD_CACHE_SLOTS, 0);
    if (!dd) die("Cudd_Init failed");
    DdNode *F = NULL;
    BdecResult *r = NULL;
    load_result(dir, dd, &F, &r);

    FILE *fp = fopen(out, "w");
    if (!fp) die2("cannot write", out);
    int rc = BdecSmt2EmitCheck(dd, F, r, fp);
    if (fclose(fp) != 0) die2("write failed", out);
    if (rc != 0) die("emission failed");

    Bdec_ResultFree(r);
    Cudd_RecursiveDeref(dd, F);
    int leaked = Cudd_CheckZeroRef(dd);
    if (leaked) fprintf(stderr, "bdec: warning: %d leaked refs\n", leaked);
    Cudd_Quit(dd);
    return 0;
}

/* ---------------------------------------------------------------- */
/* dump-blif <in.dddmp> -o <out.blif>                               */
/* ---------------------------------------------------------------- */

/* BLIF inputs are named v<idx> (idx = CUDD var index), matching the
 * default variable naming of emit-sva (vname in bdec_sva.c), so the
 * abc-mapped network downstream speaks the same vocabulary as the
 * other SVA artifacts. With inames==NULL Cudd_DumpBlif would emit
 * bare integers ("0", "1", ...) -- legal BLIF tokens, but not valid
 * SVA identifiers once they reach escalate.sva. A complemented root
 * is fine: Cudd_DumpBlifBody appends an explicit inverter
 * (".names <node> f0" / "0 1") for it. Output name defaults to f0. */
static int cmd_dump_blif(int argc, char **argv) {
    const char *in = NULL, *out = NULL;
    for (int i = 0; i < argc; i++) {
        if (!strcmp(argv[i], "-o")) {
            if (++i >= argc) die("-o requires an argument");
            out = argv[i];
        } else if (argv[i][0] == '-') {
            die2("unknown option", argv[i]);
        } else if (!in) {
            in = argv[i];
        } else {
            die2("unexpected argument", argv[i]);
        }
    }
    if (!in || !out) die("usage: bdec dump-blif <in.dddmp> -o <out.blif>");

    DdManager *dd = Cudd_Init(0, 0, CUDD_UNIQUE_SLOTS, CUDD_CACHE_SLOTS, 0);
    if (!dd) die("Cudd_Init failed");
    DdNode *f = load_bdd(dd, in);
    if (!f) die2("cannot load BDD from", in);

    int size = Cudd_ReadSize(dd);
    char **inames = calloc(size > 0 ? (size_t)size : 1, sizeof(char *));
    if (!inames) die("out of memory");
    for (int i = 0; i < size; i++) {
        char buf[16];
        snprintf(buf, sizeof buf, "v%d", i);
        inames[i] = strdup(buf);
        if (!inames[i]) die("out of memory");
    }

    FILE *fp = fopen(out, "w");
    if (!fp) die2("cannot write", out);
    DdNode *roots[1] = {f};
    int rc = Cudd_DumpBlif(dd, 1, roots, (char const *const *)inames, NULL,
                           (char *)"bdec_residual", fp, 0);
    if (fclose(fp) != 0) die2("write failed", out);
    if (rc != 1) die("blif dump failed");

    free_names(inames, size);
    Cudd_RecursiveDeref(dd, f);
    int leaked = Cudd_CheckZeroRef(dd);
    if (leaked) fprintf(stderr, "bdec: warning: %d leaked refs\n", leaked);
    Cudd_Quit(dd);
    return 0;
}

/* ---------------------------------------------------------------- */
/* gen-test <out.dddmp>                                             */
/* ---------------------------------------------------------------- */

/* exactly-one over v[0..n); ref'd (same construction as tests) */
static DdNode *build_onehot(DdManager *dd, DdNode **v, int n) {
    DdNode *any = Cudd_ReadLogicZero(dd);
    Cudd_Ref(any);
    DdNode *amo = Cudd_ReadOne(dd);
    Cudd_Ref(amo);
    for (int i = 0; i < n; i++) {
        DdNode *t = Cudd_bddOr(dd, any, v[i]);
        Cudd_Ref(t);
        Cudd_RecursiveDeref(dd, any);
        any = t;
        for (int j = i + 1; j < n; j++) {
            DdNode *nand = Cudd_bddNand(dd, v[i], v[j]);
            Cudd_Ref(nand);
            DdNode *t2 = Cudd_bddAnd(dd, amo, nand);
            Cudd_Ref(t2);
            Cudd_RecursiveDeref(dd, amo);
            Cudd_RecursiveDeref(dd, nand);
            amo = t2;
        }
    }
    DdNode *res = Cudd_bddAnd(dd, any, amo);
    Cudd_Ref(res);
    Cudd_RecursiveDeref(dd, any);
    Cudd_RecursiveDeref(dd, amo);
    return res;
}

static int cmd_gen_test(int argc, char **argv) {
    if (argc != 1) die("usage: bdec gen-test <out.dddmp>");

    DdManager *dd = Cudd_Init(0, 0, CUDD_UNIQUE_SLOTS, CUDD_CACHE_SLOTS, 0);
    if (!dd) die("Cudd_Init failed");
    DdNode *v[6];
    for (int i = 0; i < 6; i++) v[i] = Cudd_bddIthVar(dd, i);

    /* fixture: onehot(x0..x3) & (x4 <-> x5) */
    DdNode *oh = build_onehot(dd, v, 4);
    DdNode *eq = Cudd_bddXnor(dd, v[4], v[5]);
    if (!eq) die("Cudd_bddXnor failed");
    Cudd_Ref(eq);
    DdNode *F = Cudd_bddAnd(dd, oh, eq);
    if (!F) die("Cudd_bddAnd failed");
    Cudd_Ref(F);
    Cudd_RecursiveDeref(dd, oh);
    Cudd_RecursiveDeref(dd, eq);

    if (store_bdd(dd, F, argv[0]) != 0) die2("cannot write", argv[0]);

    Cudd_RecursiveDeref(dd, F);
    int leaked = Cudd_CheckZeroRef(dd);
    if (leaked) fprintf(stderr, "bdec: warning: %d leaked refs\n", leaked);
    Cudd_Quit(dd);
    return 0;
}

int main(int argc, char **argv) {
    if (argc < 2)
        die("usage: bdec <decompose|check|gen-test|emit-sva|emit-smt2|"
            "dump-blif> ...");
    if (!strcmp(argv[1], "decompose")) return cmd_decompose(argc - 2, argv + 2);
    if (!strcmp(argv[1], "check"))     return cmd_check(argc - 2, argv + 2);
    if (!strcmp(argv[1], "gen-test"))  return cmd_gen_test(argc - 2, argv + 2);
    if (!strcmp(argv[1], "emit-sva"))  return cmd_emit_sva(argc - 2, argv + 2);
    if (!strcmp(argv[1], "emit-smt2")) return cmd_emit_smt2(argc - 2, argv + 2);
    if (!strcmp(argv[1], "dump-blif")) return cmd_dump_blif(argc - 2, argv + 2);
    die("unknown command");
    return 1;
}
