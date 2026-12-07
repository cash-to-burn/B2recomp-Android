/* Post-translation SSA scalarization & Mali-friendly mediump pass for straight-line fragment shaders.
 * Included by mx_translate.c. Turns highp uint register bitcast churn (F()/U()) into typed SSA scalars
 * (uint / highp float / mediump float), keeping texture coords, depth/shadow compares, and gl_FragCoord highp. */

#define FSO_MAX_DEFS 8192
#define FSO_MAX_STMTS 4096
#define FSO_MAX_SRCS 24

enum {
    FSO_INIT = 0,
    FSO_ASSIGN,
    FSO_FP,
    FSO_FSET,
    FSO_CMP,
    FSO_TEX,
    FSO_DISCARD,
    FSO_EXIT,
    FSO_VOUT,
    FSO_LDC_DYN,
    FSO_UINT_STMT
};

typedef struct {
    uint16_t reg;
    uint8_t is_uint, is_highp, is_unbounded, is_recip, is_depth_taint, written, is_pred_copy, multi_write;
    int copy_from;
    int first_stmt;
    int nsrcs;
    int srcs[FSO_MAX_SRCS];
    uint8_t src_is_int[FSO_MAX_SRCS];
} FsoDef;

typedef struct {
    int kind;
    int is_pred;
    int pred_neg;
    int pred_id;
    char *raw;
    char *inner;
    int ndst;
    int dst[4];
    int nsrc;
    int src[FSO_MAX_SRCS];
    uint8_t src_reg[FSO_MAX_SRCS];
    uint8_t src_int[FSO_MAX_SRCS];
    uint8_t tex_tv_comp[4];
    uint8_t fp_clamped, expr_unbounded, force_highp_op;
    char *tex_call;
    char *cmp_expr;
    char *pred_assign;
    char *fset_cond;
    uint32_t fset_hex;
    char *fp_expr;
    char *fp_post;
    char *assign_rhs;
    char *u_pre;
    char *ldc_hdr;
    char *ldc_rhs1;
    char *ldc_rhs2;
    int exit_ret;
    int exit_alpha;
} FsoStmt;

typedef struct { char *s; size_t len, cap; } FsoBuf;

static void fso_emit(FsoBuf *b, const char *fmt, ...) {
    va_list ap;
    if (b->len + 4096 > b->cap) { b->cap = b->cap * 2 + 16384; b->s = realloc(b->s, b->cap); }
    va_start(ap, fmt);
    b->len += (size_t)vsnprintf(b->s + b->len, b->cap - b->len, fmt, ap);
    va_end(ap);
}

static char *fso_strdup(const char *s, size_t n) {
    char *p = malloc(n + 1);
    memcpy(p, s, n);
    p[n] = 0;
    return p;
}

static int fso_parse_reg_tok(const char *p, int *reg_out, int *len_out) {
    if (p[0] != 'r' || p[1] < '0' || p[1] > '9') return 0;
    int v = 0, i = 1;
    while (p[i] >= '0' && p[i] <= '9') { v = v * 10 + (p[i] - '0'); i++; }
    if ((p[i] >= 'a' && p[i] <= 'z') || (p[i] >= 'A' && p[i] <= 'Z') || p[i] == '_') return 0;
    if (v < 0 || v >= 255) return 0;
    *reg_out = v;
    *len_out = i;
    return 1;
}

static int fso_ident_boundary_before(const char *start, const char *p) {
    if (p <= start) return 1;
    char c = p[-1];
    return !((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_');
}

static void fso_def_add_src(FsoDef *d, int s, uint8_t is_int) {
    if (s < 0) return;
    for (int i = 0; i < d->nsrcs; i++) {
        if (d->srcs[i] == s) { d->src_is_int[i] |= is_int; return; }
    }
    if (d->nsrcs < FSO_MAX_SRCS) {
        d->srcs[d->nsrcs] = s;
        d->src_is_int[d->nsrcs++] = is_int;
    }
}

static void fso_stmt_add_src(FsoStmt *st, int s, uint8_t reg, uint8_t is_int) {
    if (s < 0) return;
    for (int i = 0; i < st->nsrc; i++) {
        if (st->src[i] == s) { st->src_int[i] |= is_int; return; }
    }
    if (st->nsrc < FSO_MAX_SRCS) {
        st->src[st->nsrc] = s;
        st->src_reg[st->nsrc] = reg;
        st->src_int[st->nsrc++] = is_int;
    }
}

static int fso_collect_reg_reads_ex(const char *expr, int reg_map[FSO_MAX_SRCS], uint8_t reg_int[FSO_MAX_SRCS], int *map_cnt) {
    int n = 0;
    const char *p = expr;
    while (*p) {
        int r, l;
        if (fso_ident_boundary_before(expr, p) && fso_parse_reg_tok(p, &r, &l)) {
            int in_f = (p >= expr + 2 && p[-1] == '(' && p[-2] == 'F' && fso_ident_boundary_before(expr, p - 2) && p[l] == ')');
            uint8_t is_i = (uint8_t)(!in_f);
            int seen = -1;
            for (int i = 0; i < n; i++) if (reg_map[i] == r) { seen = i; break; }
            if (seen >= 0) {
                reg_int[seen] |= is_i;
            } else if (n < FSO_MAX_SRCS) {
                reg_map[n] = r;
                reg_int[n] = is_i;
                n++;
            }
            p += l;
            continue;
        }
        p++;
    }
    *map_cnt = n;
    return 1;
}

static const char *fso_var_name(char buf[24], const FsoDef *defs, int d) {
    snprintf(buf, 24, "%s%d", defs[d].is_uint ? "u_" : "f_", d);
    return buf;
}

/* Rewrites F(rN) and bare rN references; when force_medp != 0, wraps CBs, hex floats,
 * attributes, and highp/uint variables in local mediump temps so SPIR-V preserves RelaxedPrecision. */
static void fso_rewrite_expr(FsoBuf *out, FsoBuf *pre, int *mtmp_id, const char *expr, const FsoDef *defs, const int *src_defs, int nsrc, int force_medp, int unwrap_f) {
    char nb[24];
    const char *p = expr;
    while (*p) {
        /* F( ... ) matching for U(in_attr...) or hex/CB/reg */
        if (unwrap_f && fso_ident_boundary_before(expr, p) && p[0] == 'F' && p[1] == '(') {
            const char *q = p + 2;
            int depth = 1;
            const char *e = q;
            while (*e && depth > 0) {
                if (*e == '(') depth++;
                else if (*e == ')') depth--;
                if (depth > 0) e++;
            }
            if (depth == 0) {
                size_t ilen = (size_t)(e - q);
                int r, l;
                if (fso_parse_reg_tok(q, &r, &l) && (size_t)l == ilen) {
                    int sd = -1;
                    for (int k = 0; k < nsrc; k++) if (defs[src_defs[k]].reg == r) { sd = src_defs[k]; break; }
                    if (sd >= 0) {
                        const char *vn = fso_var_name(nb, defs, sd);
                        if (defs[sd].is_uint) {
                            if (force_medp) { int id = (*mtmp_id)++; fso_emit(pre, "mediump float m%d_ = F(%s); ", id, vn); fso_emit(out, "m%d_", id); }
                            else fso_emit(out, "F(%s)", vn);
                        } else if (force_medp && (defs[sd].is_highp || defs[sd].is_unbounded)) {
                            int id = (*mtmp_id)++; fso_emit(pre, "mediump float m%d_ = %s; ", id, vn); fso_emit(out, "m%d_", id);
                        } else {
                            fso_emit(out, "%s", vn);
                        }
                        p = e + 1;
                        continue;
                    }
                }
                if (ilen == 2 && memcmp(q, "0u", 2) == 0) {
                    fso_emit(out, "0.0");
                    p = e + 1;
                    continue;
                }
                /* U(in_attr...) / U(gl_...) inside F(...) */
                if (ilen > 3 && q[0] == 'U' && q[1] == '(' && q[ilen - 1] == ')') {
                    char *inner_u = fso_strdup(q + 2, ilen - 3);
                    if (force_medp) {
                        int id = (*mtmp_id)++;
                        fso_emit(pre, "mediump float m%d_ = %s; ", id, inner_u);
                        fso_emit(out, "m%d_", id);
                    } else {
                        fso_emit(out, "%s", inner_u);
                    }
                    free(inner_u);
                    p = e + 1;
                    continue;
                }
                /* F(0xHEXu) or F(cN[i][j]) */
                if (force_medp) {
                    char *inner_c = fso_strdup(q, ilen);
                    int id = (*mtmp_id)++;
                    fso_emit(pre, "mediump float m%d_ = F(%s); ", id, inner_c);
                    fso_emit(out, "m%d_", id);
                    free(inner_c);
                    p = e + 1;
                    continue;
                }
            }
        }
        int r, l;
        if (fso_ident_boundary_before(expr, p) && fso_parse_reg_tok(p, &r, &l)) {
            int sd = -1;
            for (int k = 0; k < nsrc; k++) if (defs[src_defs[k]].reg == r) { sd = src_defs[k]; break; }
            if (sd >= 0) {
                const char *vn = fso_var_name(nb, defs, sd);
                if (defs[sd].is_uint) fso_emit(out, "%s", vn);
                else if (unwrap_f) {
                    /* Used as float directly where integer was unexpected (should have had U()) */
                    fso_emit(out, "U(%s)", vn);
                } else {
                    fso_emit(out, "%s", vn);
                }
                p += l;
                continue;
            }
        }
        fso_emit(out, "%c", *p);
        p++;
    }
}

static void fso_free_stmts(FsoStmt *stmts, int n) {
    for (int i = 0; i < n; i++) {
        free(stmts[i].raw); free(stmts[i].inner); free(stmts[i].tex_call);
        free(stmts[i].cmp_expr); free(stmts[i].pred_assign); free(stmts[i].fset_cond);
        free(stmts[i].fp_expr); free(stmts[i].fp_post); free(stmts[i].assign_rhs);
        free(stmts[i].u_pre); free(stmts[i].ldc_hdr); free(stmts[i].ldc_rhs1); free(stmts[i].ldc_rhs2);
    }
    free(stmts);
}

static int fso_is_zero_tok(const char *s, size_t n) {
    while (n && (*s == ' ' || *s == '\t')) { s++; n--; }
    while (n && (s[n - 1] == ' ' || s[n - 1] == '\t')) n--;
    if (n == 7 && memcmp(s, "(F(0u))", 7) == 0) return 1;
    if (n == 8 && memcmp(s, "-(F(0u))", 8) == 0) return 1;
    if (n == 5 && memcmp(s, "F(0u)", 5) == 0) return 1;
    if (n == 6 && memcmp(s, "-F(0u)", 6) == 0) return 1;
    if (n == 5 && memcmp(s, "(0.0)", 5) == 0) return 1;
    return 0;
}

static char *fso_fold_fp_expr(const char *expr, size_t len) {
    /* Fold Maxwell FFMA with RZ (0u): fma((F(0u)), B, C) -> C, fma(A, (F(0u)), C) -> C, fma(A, B, ±(F(0u))) -> A * B */
    if (len > 6 && memcmp(expr, "fma(", 4) == 0 && expr[len - 1] == ')') {
        int depth = 0;
        const char *c1 = NULL, *c2 = NULL;
        int ok = 1;
        for (size_t i = 4; i + 1 < len; i++) {
            char ch = expr[i];
            if (ch == '(') depth++;
            else if (ch == ')') { depth--; if (depth < 0) { ok = 0; break; } }
            else if (ch == ',' && depth == 0) {
                if (!c1) c1 = expr + i;
                else if (!c2) c2 = expr + i;
                else { ok = 0; break; }
            }
        }
        if (ok && depth == 0 && c1 && c2) {
            const char *a1 = expr + 4;
            size_t l1 = (size_t)(c1 - a1);
            const char *a2 = c1 + 1;
            while (a2 < c2 && *a2 == ' ') a2++;
            size_t l2 = (size_t)(c2 - a2);
            const char *a3 = c2 + 1;
            while (a3 < expr + len - 1 && *a3 == ' ') a3++;
            size_t l3 = (size_t)((expr + len - 1) - a3);
            if (fso_is_zero_tok(a1, l1) || fso_is_zero_tok(a2, l2)) {
                return fso_strdup(a3, l3);
            }
            if (fso_is_zero_tok(a3, l3)) {
                size_t nl = l1 + l2 + 3;
                char *r = malloc(nl + 1);
                memcpy(r, a1, l1);
                memcpy(r + l1, " * ", 3);
                memcpy(r + l1 + 3, a2, l2);
                r[nl] = 0;
                return r;
            }
        }
    }
    /* Strip redundant + (F(0u)) or + -(F(0u)) at top level */
    if (len > 11 && memcmp(expr + len - 11, " + -(F(0u))", 11) == 0) return fso_strdup(expr, len - 11);
    if (len > 10 && memcmp(expr + len - 10, " + (F(0u))", 10) == 0) return fso_strdup(expr, len - 10);
    return fso_strdup(expr, len);
}

static int fso_emit_assign_val(FsoBuf *out, const char *rhs, const FsoDef *defs, const int *srcs, int nsrc) {
    char nb[24];
    int rr, ll;
    if (strcmp(rhs, "0u") == 0) { fso_emit(out, "0.0"); return 1; }
    if (strncmp(rhs, "0x", 2) == 0 && rhs[strlen(rhs) - 1] == 'u') { fso_emit(out, "F(%s)", rhs); return 1; }
    if (rhs[0] == 'c' && strchr(rhs, '[')) { fso_emit(out, "F(%s)", rhs); return 1; }
    if (strncmp(rhs, "U(", 2) == 0 && rhs[strlen(rhs) - 1] == ')') {
        char *in_u = fso_strdup(rhs + 2, strlen(rhs) - 3);
        fso_emit(out, "%s", in_u);
        free(in_u);
        return 1;
    }
    if (fso_parse_reg_tok(rhs, &rr, &ll) && rhs[ll] == 0) {
        int sd = -1;
        for (int k = 0; k < nsrc; k++) if (defs[srcs[k]].reg == rr) { sd = srcs[k]; break; }
        if (sd < 0) return 0;
        fso_var_name(nb, defs, sd);
        fso_emit(out, defs[sd].is_uint ? "F(%s)" : "%s", nb);
        return 1;
    }
    return 0;
}

static int fso_expr_has_large_hex(const char *expr) {
    const char *p = expr;
    while ((p = strstr(p, "0x")) != NULL) {
        char *end = NULL;
        unsigned long v = strtoul(p + 2, &end, 16);
        if (end > p + 2 && *end == 'u') {
            uint32_t u = (uint32_t)v;
            float fv;
            memcpy(&fv, &u, 4);
            if (!(fv == fv) || fv > 32.0f || fv < -32.0f || (fv != 0.0f && fv > -1e-3f && fv < 1e-3f)) return 1;
            p = end + 1;
        } else {
            p += 2;
        }
    }
    return 0;
}
static int fso_expr_sensitive_op(const char *expr) {
    return strstr(expr, "gl_FragCoord") != NULL || strstr(expr, "dFdx") != NULL || strstr(expr, "dFdy") != NULL ||
           strstr(expr, "inversesqrt(") != NULL || strstr(expr, "1.0 /") != NULL ||
           strstr(expr, "exp2(") != NULL || strstr(expr, "log2(") != NULL ||
           strstr(expr, "sin(") != NULL || strstr(expr, "cos(") != NULL ||
           strstr(expr, "sqrt(") != NULL || strstr(expr, "roundEven(") != NULL ||
           strstr(expr, "floor(") != NULL || strstr(expr, "ceil(") != NULL || strstr(expr, "trunc(") != NULL;
}
static int fso_expr_unbounded(const char *expr) {
    return fso_expr_sensitive_op(expr) || strstr(expr, "in_attr") != NULL || fso_expr_has_large_hex(expr);
}

static int fs_opt_pass(Mx *e, char **decl_out, char **exit_out, int *out_medp) {
    *decl_out = NULL;
    *exit_out = NULL;
    *out_medp = 0;
    static int mode = -1, vs_mode = -1;
    if (mode < 0) {
        const char *ev = getenv("SSBU_VK_FS_MEDP");
#ifdef __ANDROID__
        mode = ev ? atoi(ev) : 4; /* 4 = balanced safe mediump (Android default), 3 = strict safe mediump, 2 = highp SSA + DCE, 1 = aggressive mediump, 0 = off */
#else
        mode = ev ? atoi(ev) : 2; /* 2 = highp SSA + DCE, 3 = strict safe mediump, 4 = balanced safe mediump, 1 = aggressive mediump, 0 = off */
#endif
    }
    if (vs_mode < 0) {
        const char *ev = getenv("SSBU_VK_VS_OPT");
#ifdef __ANDROID__
        vs_mode = ev ? atoi(ev) : 1; /* 1 = highp SSA + DCE + algebraic fold for straight-line VS (Android default), 0 = off */
#else
        vs_mode = ev ? atoi(ev) : 0;
#endif
    }
    if (e->in->target != 1) return 0;
    const int is_vs = (e->in->stage == MX_VERTEX);
    const int is_fs = (e->in->stage == MX_FRAGMENT);
    if (!is_fs && !is_vs) return 0;
    if (is_fs && !mode) return 0;
    if (is_vs && !vs_mode) return 0;
    if (e->any_jump || e->uses_cc || e->uses_gmem || e->uses_smem || e->uses_lmem || e->uses_sub_basic || e->uses_tf) return 0;
    if (e->insns < 5) return 0;
    const int allow_medp = is_fs && ((mode == 3 || mode == 4) ? (e->insns >= 12) : ((mode == 1) && (e->insns >= 28 || (e->insns >= 10 && e->uses_alpha))));
    if (!e->s || (is_fs && !e->exitcode[0])) return 0;
    if (strstr(e->s, "H(") || strstr(e->s, "HM(") || strstr(e->s, "Half") || strstr(e->s, "mx_bfe") ||
        strstr(e->s, "mx_bfi") || strstr(e->s, "mx_addc") || strstr(e->s, "mx_shf") || strstr(e->s, "mx_f2i") ||
        strstr(e->s, "gl_FragDepth") || strstr(e->s, "texelFetch") || strstr(e->s, "rz =") ||
        (is_vs && strstr(e->s, "U(out_attr")) ||
        (is_fs && (strstr(e->exitcode, "gl_SampleMask") || strstr(e->exitcode, "gl_FragDepth")))) return 0;

    FsoDef *defs = calloc(FSO_MAX_DEFS, sizeof(FsoDef));
    FsoStmt *stmts = calloc(FSO_MAX_STMTS, sizeof(FsoStmt));
    uint8_t *live_def = NULL, *live_stmt = NULL;
    FsoBuf decls = {0}, body = {0}, exbuf = {0};
    if (!defs || !stmts) { free(defs); free(stmts); return 0; }
    int ndefs = 0, nstmts = 0;
    int cur_def[256];
    for (int i = 0; i < 256; i++) cur_def[i] = -1;

    /* Helper lambda-like macros for def management */
    #define NEW_DEF(reg_v, init_flag, stmt_idx) ({ \
        if (ndefs >= FSO_MAX_DEFS) goto bail; \
        int _id = ndefs++; \
        defs[_id].reg = (uint16_t)(reg_v); \
        defs[_id].written = (uint8_t)(!(init_flag)); \
        defs[_id].copy_from = -1; \
        defs[_id].first_stmt = (stmt_idx); \
        cur_def[(reg_v)] = _id; \
        _id; \
    })
    #define GET_OR_INIT(reg_v) (cur_def[(reg_v)] >= 0 ? cur_def[(reg_v)] : NEW_DEF((reg_v), 1, -1))

    const char *p = e->s;
    while (*p) {
        const char *eol = strchr(p, '\n');
        size_t llen = eol ? (size_t)(eol - p) : strlen(p);
        while (llen && (*p == ' ' || *p == '\t')) { p++; llen--; }
        while (llen && (p[llen - 1] == ' ' || p[llen - 1] == '\t' || p[llen - 1] == '\r')) llen--;
        const char *next_p = eol ? eol + 1 : p + llen;
        if (!llen || (llen == 1 && (p[0] == '{' || p[0] == '}'))) { p = next_p; continue; }

        char *line = fso_strdup(p, llen);
        if (nstmts >= FSO_MAX_STMTS) { free(line); goto bail; }
        FsoStmt *st = &stmts[nstmts];
        st->raw = line;
        if (strncmp(line, "if (", 4) == 0) {
            const char *cp = strchr(line + 4, ')');
            if (!cp || cp[1] != ' ' || cp[2] != '{' || line[llen - 1] != '}') goto bail;
            const char *cond = line + 4;
            int neg = cond[0] == '!';
            if (neg) cond++;
            if (cond[0] != 'p' || cond[1] < '0' || cond[1] > '6' || cond + 2 != cp) goto bail;
            st->is_pred = 1;
            st->pred_neg = neg;
            st->pred_id = cond[1] - '0';
            const char *b = cp + 3;
            while (*b == ' ') b++;
            size_t bl = (size_t)(line + llen - 1 - b);
            while (bl && b[bl - 1] == ' ') bl--;
            st->inner = fso_strdup(b, bl);
        } else if (line[0] == '{' && line[llen - 1] == '}') {
            const char *b = line + 1;
            while (*b == ' ') b++;
            size_t bl = (size_t)(line + llen - 1 - b);
            while (bl && b[bl - 1] == ' ') bl--;
            st->inner = fso_strdup(b, bl);
        } else {
            goto bail;
        }

        const char *in = st->inner;
        if (!in[0]) { free(st->raw); free(st->inner); memset(st, 0, sizeof *st); p = next_p; continue; }

        int reg_reads[FSO_MAX_SRCS], nreads = 0;
        uint8_t reg_int[FSO_MAX_SRCS];

        /* 1. if (true) discard; */
        if (strcmp(in, "if (true) discard;") == 0 || strcmp(in, "discard;") == 0) {
            st->kind = FSO_DISCARD;
            nstmts++; p = next_p; continue;
        }
        /* 2. frag0 exit */
        if (strstr(in, "frag0 = vec4(")) {
            const char *fp = strstr(in, "frag0 = vec4(");
            if (!fp || (in != fp && strncmp(in, "if (true) { frag0 =", 19) != 0)) goto bail;
            st->kind = FSO_EXIT;
            st->exit_ret = strstr(in, "return;") != NULL;
            st->exit_alpha = strstr(in, "mx_alpha_ok") != NULL;
            fso_collect_reg_reads_ex(fp, reg_reads, reg_int, &nreads);
            for (int k = 0; k < nreads; k++) {
                int sd = GET_OR_INIT(reg_reads[k]);
                if (reg_int[k]) defs[sd].is_uint = 1;
                fso_stmt_add_src(st, sd, (uint8_t)reg_reads[k], reg_int[k]);
            }
            if (st->exit_alpha) {
                /* Keep alpha channel exact for alpha-test */
                const char *aa = strrchr(fp, 'r');
                int ar, al;
                if (aa && fso_parse_reg_tok(aa, &ar, &al)) defs[GET_OR_INIT(ar)].is_highp = 1;
            }
            st->assign_rhs = fso_strdup(fp, strlen(fp));
            nstmts++; p = next_p; continue;
        }
        /* 3. vec4 tv = texture... */
        if (strncmp(in, "vec4 tv = texture", 17) == 0) {
            const char *sc = strstr(in, ");");
            if (!sc) goto bail;
            st->kind = FSO_TEX;
            st->tex_call = fso_strdup(in + 10, (size_t)(sc + 1 - (in + 10)));
            fso_collect_reg_reads_ex(st->tex_call, reg_reads, reg_int, &nreads);
            for (int k = 0; k < nreads; k++) {
                int sd = GET_OR_INIT(reg_reads[k]);
                if (reg_int[k]) defs[sd].is_uint = 1;
                defs[sd].is_highp = 1; /* All texture coordinates stay highp */
                fso_stmt_add_src(st, sd, (uint8_t)reg_reads[k], reg_int[k]);
            }
            const char *q = sc + 2;
            while (*q == ' ') q++;
            while (*q) {
                int rd, rl;
                if (!fso_parse_reg_tok(q, &rd, &rl)) goto bail;
                q += rl;
                unsigned comp = 0;
                if (sscanf(q, " = U(tv[%u]);", &comp) != 1 || comp > 3) goto bail;
                const char *semi = strchr(q, ';');
                if (!semi) goto bail;
                int dd = -1;
                if (st->is_pred) {
                    int old = GET_OR_INIT(rd);
                    dd = NEW_DEF(rd, 0, nstmts);
                    defs[dd].is_pred_copy = 1; defs[dd].copy_from = old; fso_def_add_src(&defs[dd], old, 0);
                    defs[dd].multi_write = 1;
                } else {
                    dd = NEW_DEF(rd, 0, nstmts);
                }
                if (st->ndst >= 4) goto bail;
                if ((mode == 3 || mode == 4) && strstr(st->tex_call, "Shadow")) {
                    defs[dd].is_highp = 1;
                    if (mode == 4) defs[dd].is_depth_taint = 1;
                }
                st->tex_tv_comp[st->ndst] = (uint8_t)comp;
                st->dst[st->ndst++] = dd;
                q = semi + 1;
                while (*q == ' ') q++;
            }
            nstmts++; p = next_p; continue;
        }
        /* 4. bool cmp = ...; pN = ...; */
        if (strncmp(in, "bool cmp = ", 11) == 0) {
            const char *sc = strchr(in + 11, ';');
            if (!sc) goto bail;
            st->kind = FSO_CMP;
            st->cmp_expr = fso_strdup(in + 11, (size_t)(sc - (in + 11)));
            fso_collect_reg_reads_ex(st->cmp_expr, reg_reads, reg_int, &nreads);
            for (int k = 0; k < nreads; k++) {
                int sd = GET_OR_INIT(reg_reads[k]);
                if (reg_int[k]) defs[sd].is_uint = 1;
                defs[sd].is_highp = 1; /* Shadow/depth/alpha comparisons stay highp */
                fso_stmt_add_src(st, sd, (uint8_t)reg_reads[k], reg_int[k]);
            }
            const char *rest = sc + 1;
            while (*rest == ' ') rest++;
            st->pred_assign = fso_strdup(rest, strlen(rest));
            nstmts++; p = next_p; continue;
        }
        /* 5. uint res = COND ? HEX : 0u; rD = res; */
        if (strncmp(in, "uint res = ", 11) == 0) {
            const char *sc = strchr(in + 11, ';');
            if (!sc) goto bail;
            int rd, rl;
            const char *as = sc + 1;
            while (*as == ' ') as++;
            if (!fso_parse_reg_tok(as, &rd, &rl) || strcmp(as + rl, " = res;") != 0) goto bail;
            const char *qmark = strstr(in + 11, " ? ");
            if (!qmark || qmark > sc) goto bail;
            uint32_t hx = 0;
            if (sscanf(qmark, " ? 0x%xu : 0u", &hx) != 1) goto bail;
            st->kind = FSO_FSET;
            st->fset_cond = fso_strdup(in + 11, (size_t)(qmark - (in + 11)));
            st->fset_hex = hx;
            fso_collect_reg_reads_ex(st->fset_cond, reg_reads, reg_int, &nreads);
            for (int k = 0; k < nreads; k++) {
                int sd = GET_OR_INIT(reg_reads[k]);
                if (reg_int[k]) defs[sd].is_uint = 1;
                defs[sd].is_highp = 1;
                fso_stmt_add_src(st, sd, (uint8_t)reg_reads[k], reg_int[k]);
            }
            int dd;
            if (st->is_pred) {
                int old = GET_OR_INIT(rd);
                dd = NEW_DEF(rd, 0, nstmts);
                defs[dd].is_pred_copy = 1; defs[dd].copy_from = old; fso_def_add_src(&defs[dd], old, 0);
                defs[dd].multi_write = 1;
            } else {
                dd = NEW_DEF(rd, 0, nstmts);
            }
            if (hx != 0x3f800000u) defs[dd].is_uint = 1;
            st->dst[0] = dd; st->ndst = 1;
            nstmts++; p = next_p; continue;
        }
        /* 6. float f = ...; rD = U(f); */
        if (strncmp(in, "float f = ", 10) == 0) {
            const char *sc = strchr(in + 10, ';');
            if (!sc) goto bail;
            const char *u_f = strstr(sc + 1, " = U(f);");
            if (!u_f || u_f[8] != 0) goto bail;
            const char *last_sp = u_f;
            while (last_sp > sc + 1 && last_sp[-1] != ' ') last_sp--;
            int rd, rl;
            if (!fso_parse_reg_tok(last_sp, &rd, &rl) || last_sp + rl != u_f) goto bail;
            st->kind = FSO_FP;
            st->fp_expr = fso_fold_fp_expr(in + 10, (size_t)(sc - (in + 10)));
            const char *post_s = sc + 1;
            while (*post_s == ' ') post_s++;
            st->fp_post = post_s < last_sp ? fso_strdup(post_s, (size_t)(last_sp - post_s)) : fso_strdup("", 0);
            fso_collect_reg_reads_ex(st->fp_expr, reg_reads, reg_int, &nreads);
            for (int k = 0; k < nreads; k++) {
                int sd = GET_OR_INIT(reg_reads[k]);
                uint8_t is_i = reg_int[k];
                if (is_i) defs[sd].is_uint = 1;
                fso_stmt_add_src(st, sd, (uint8_t)reg_reads[k], is_i);
            }
            if (st->fp_post[0]) {
                int pr[FSO_MAX_SRCS], pn = 0;
                uint8_t pi[FSO_MAX_SRCS];
                fso_collect_reg_reads_ex(st->fp_post, pr, pi, &pn);
                for (int k = 0; k < pn; k++) {
                    int sd = GET_OR_INIT(pr[k]);
                    if (pi[k]) defs[sd].is_uint = 1;
                    fso_stmt_add_src(st, sd, (uint8_t)pr[k], pi[k]);
                }
            }
            int dd;
            if (st->is_pred) {
                int old = GET_OR_INIT(rd);
                dd = NEW_DEF(rd, 0, nstmts);
                defs[dd].is_pred_copy = 1; defs[dd].copy_from = old; fso_def_add_src(&defs[dd], old, 0);
                defs[dd].multi_write = 1;
            } else {
                dd = NEW_DEF(rd, 0, nstmts);
            }
            for (int k = 0; k < st->nsrc; k++) fso_def_add_src(&defs[dd], st->src[k], st->src_int[k]);
            st->fp_clamped = (strstr(st->fp_post, "clamp(f, 0.0, 1.0)") != NULL) ? 1 : 0;
            if (is_fs && mode == 3) {
                if (fso_expr_sensitive_op(st->fp_expr)) {
                    for (int k = 0; k < st->nsrc; k++) defs[st->src[k]].is_highp = 1;
                    st->expr_unbounded = 1;
                } else if (fso_expr_unbounded(st->fp_expr)) {
                    st->expr_unbounded = 1;
                }
            } else if (is_fs && mode == 4) {
                if (fso_expr_sensitive_op(st->fp_expr) || fso_expr_has_large_hex(st->fp_expr)) {
                    for (int k = 0; k < st->nsrc; k++) defs[st->src[k]].is_highp = 1;
                    st->force_highp_op = 1;
                    if (strstr(st->fp_expr, "inversesqrt(") || strstr(st->fp_expr, "1.0 /")) {
                        defs[dd].is_highp = 1;
                        defs[dd].is_recip = 1;
                    }
                    if (strstr(st->fp_expr, "gl_FragCoord") || strstr(st->fp_expr, "dFdx") || strstr(st->fp_expr, "dFdy")) {
                        defs[dd].is_highp = 1;
                        defs[dd].is_depth_taint = 1;
                    }
                }
            } else if (is_fs && (strstr(st->fp_expr, "gl_FragCoord") || strstr(st->fp_expr, "dFdx") || strstr(st->fp_expr, "dFdy"))) {
                defs[dd].is_highp = 1;
            }
            st->dst[0] = dd; st->ndst = 1;
            nstmts++; p = next_p; continue;
        }
        /* 6b. Vertex shader outputs & vertex return */
        if (is_vs && (strncmp(in, "gl_Position[", 12) == 0 || strncmp(in, "out_attr", 8) == 0 ||
                      strncmp(in, "mx_psize = ", 11) == 0 || strncmp(in, "gl_PointSize = ", 15) == 0 ||
                      strncmp(in, "gl_ClipDistance[", 16) == 0 || strncmp(in, "mx_clip[", 8) == 0 ||
                      strncmp(in, "gl_Layer = ", 11) == 0 || strncmp(in, "gl_ViewportIndex = ", 19) == 0 ||
                      strncmp(in, "/* legacy output", 16) == 0 ||
                      strcmp(in, "if (true) {  return; }") == 0 || strcmp(in, "if (true) { return; }") == 0)) {
            st->kind = FSO_VOUT;
            fso_collect_reg_reads_ex(in, reg_reads, reg_int, &nreads);
            for (int k = 0; k < nreads; k++) {
                int sd = GET_OR_INIT(reg_reads[k]);
                if (reg_int[k]) defs[sd].is_uint = 1;
                fso_stmt_add_src(st, sd, (uint8_t)reg_reads[k], reg_int[k]);
            }
            nstmts++; p = next_p; continue;
        }
        /* 6c. Dynamic UBO load (LDC): uint ad = ..., wi = ad >> 2, w = cN[wi >> 2][wi & 3u]; rD = ...; [rD2 = ...] */
        if (strncmp(in, "uint ad = ", 10) == 0 && strstr(in, ", wi = ad >> 2, w = c") != NULL) {
            const char *sc = strchr(in + 10, ';');
            if (!sc) goto bail;
            const char *q = sc + 1;
            while (*q == ' ') q++;
            int rd1, rl1;
            if (!fso_parse_reg_tok(q, &rd1, &rl1) || strncmp(q + rl1, " = ", 3) != 0) goto bail;
            const char *sc2 = strchr(q + rl1 + 3, ';');
            if (!sc2) goto bail;
            char *hdr = fso_strdup(in, (size_t)(sc - in));
            char *rhs1 = fso_strdup(q + rl1 + 3, (size_t)(sc2 - (q + rl1 + 3)));
            int is_w1 = (strcmp(rhs1, "w") == 0);
            int rd2 = -1;
            char *rhs2 = NULL;
            const char *q2 = sc2 + 1;
            while (*q2 == ' ') q2++;
            if (*q2) {
                if (strncmp(q2, "{ uint w2 = wi + 1u; ", 21) != 0) { free(hdr); free(rhs1); goto bail; }
                const char *r2p = q2 + 21;
                int rl2;
                if (!fso_parse_reg_tok(r2p, &rd2, &rl2) || strncmp(r2p + rl2, " = ", 3) != 0) { free(hdr); free(rhs1); goto bail; }
                const char *sc3 = strchr(r2p + rl2 + 3, ';');
                if (!sc3) { free(hdr); free(rhs1); goto bail; }
                const char *endb = sc3 + 1;
                while (*endb == ' ') endb++;
                if (strcmp(endb, "}") != 0) { free(hdr); free(rhs1); goto bail; }
                rhs2 = fso_strdup(r2p + rl2 + 3, (size_t)(sc3 - (r2p + rl2 + 3)));
            }
            st->kind = FSO_LDC_DYN;
            st->ldc_hdr = hdr;
            st->ldc_rhs1 = is_w1 ? NULL : rhs1;
            if (is_w1) free(rhs1);
            st->ldc_rhs2 = rhs2;
            fso_collect_reg_reads_ex(hdr, reg_reads, reg_int, &nreads);
            for (int k = 0; k < nreads; k++) {
                int sd = GET_OR_INIT(reg_reads[k]);
                defs[sd].is_uint = 1;
                fso_stmt_add_src(st, sd, (uint8_t)reg_reads[k], 1);
            }
            int d1;
            if (st->is_pred) {
                int old = GET_OR_INIT(rd1);
                d1 = NEW_DEF(rd1, 0, nstmts);
                defs[d1].is_pred_copy = 1; defs[d1].copy_from = old; fso_def_add_src(&defs[d1], old, 0);
                defs[d1].multi_write = 1;
            } else {
                d1 = NEW_DEF(rd1, 0, nstmts);
            }
            if (!is_w1) defs[d1].is_uint = 1;
            if (is_fs && mode == 3) defs[d1].is_unbounded = 1;
            st->dst[st->ndst++] = d1;
            if (rd2 >= 0) {
                int d2;
                if (st->is_pred) {
                    int old = GET_OR_INIT(rd2);
                    d2 = NEW_DEF(rd2, 0, nstmts);
                    defs[d2].is_pred_copy = 1; defs[d2].copy_from = old; fso_def_add_src(&defs[d2], old, 0);
                    defs[d2].multi_write = 1;
                } else {
                    d2 = NEW_DEF(rd2, 0, nstmts);
                }
                if (is_fs && mode == 3) defs[d2].is_unbounded = 1;
                st->dst[st->ndst++] = d2;
            }
            nstmts++; p = next_p; continue;
        }
        /* 6d. Integer helper statements (XMAD: uint prod = ...; rD = res; / SHL/SHR: uint sh = ...; rD = ...;) */
        if (strncmp(in, "uint prod = ", 12) == 0 || strncmp(in, "uint sh = ", 10) == 0) {
            size_t ilen = strlen(in);
            if (ilen < 6 || in[ilen - 1] != ';') goto bail;
            const char *last_sc = NULL;
            for (const char *t = in; t + 1 < in + ilen; t++) if (*t == ';') last_sc = t;
            if (!last_sc) goto bail;
            const char *as = last_sc + 1;
            while (*as == ' ') as++;
            int rd, rl;
            if (!fso_parse_reg_tok(as, &rd, &rl) || strncmp(as + rl, " = ", 3) != 0) goto bail;
            st->kind = FSO_UINT_STMT;
            st->u_pre = fso_strdup(in, (size_t)(as - in));
            st->assign_rhs = fso_strdup(as + rl + 3, (size_t)((in + ilen - 1) - (as + rl + 3)));
            fso_collect_reg_reads_ex(st->u_pre, reg_reads, reg_int, &nreads);
            for (int k = 0; k < nreads; k++) {
                int sd = GET_OR_INIT(reg_reads[k]);
                defs[sd].is_uint = 1;
                fso_stmt_add_src(st, sd, (uint8_t)reg_reads[k], 1);
            }
            int rr2[FSO_MAX_SRCS], rn2 = 0;
            uint8_t ri2[FSO_MAX_SRCS];
            fso_collect_reg_reads_ex(st->assign_rhs, rr2, ri2, &rn2);
            for (int k = 0; k < rn2; k++) {
                int sd = GET_OR_INIT(rr2[k]);
                defs[sd].is_uint = 1;
                fso_stmt_add_src(st, sd, (uint8_t)rr2[k], 1);
            }
            int dd;
            if (st->is_pred) {
                int old = GET_OR_INIT(rd);
                dd = NEW_DEF(rd, 0, nstmts);
                defs[dd].is_pred_copy = 1; defs[dd].copy_from = old; fso_def_add_src(&defs[dd], old, 0);
                defs[dd].multi_write = 1;
            } else {
                dd = NEW_DEF(rd, 0, nstmts);
            }
            defs[dd].is_uint = 1;
            st->dst[0] = dd; st->ndst = 1;
            nstmts++; p = next_p; continue;
        }
        /* 7. Direct assignment rD = RHS; */
        {
            int rd, rl;
            if (fso_parse_reg_tok(in, &rd, &rl) && strncmp(in + rl, " = ", 3) == 0 && in[strlen(in) - 1] == ';') {
                const char *rhs = in + rl + 3;
                size_t rlen = strlen(rhs) - 1;
                st->kind = FSO_ASSIGN;
                st->assign_rhs = fso_strdup(rhs, rlen);
                /* Disallow bit ops / shf / unknown */
                if (strchr(st->assign_rhs, '&') || strchr(st->assign_rhs, '|') || strchr(st->assign_rhs, '^') ||
                    strstr(st->assign_rhs, "<<") || strstr(st->assign_rhs, ">>")) goto bail;
                fso_collect_reg_reads_ex(st->assign_rhs, reg_reads, reg_int, &nreads);
                int has_int_expr = (strstr(st->assign_rhs, "0xffffffffu") != NULL ||
                                    strstr(st->assign_rhs, " + ") != NULL ||
                                    strstr(st->assign_rhs, "0u - ") != NULL ||
                                    strncmp(st->assign_rhs, "uint(", 5) == 0 ||
                                    strncmp(st->assign_rhs, "int(", 4) == 0 ||
                                    strstr(st->assign_rhs, "gl_VertexIndex") != NULL ||
                                    strstr(st->assign_rhs, "gl_InstanceIndex") != NULL);
                for (int k = 0; k < nreads; k++) {
                    int sd = GET_OR_INIT(reg_reads[k]);
                    if (has_int_expr) defs[sd].is_uint = 1;
                    fso_stmt_add_src(st, sd, (uint8_t)reg_reads[k], (uint8_t)has_int_expr);
                }
                int dd;
                if (st->is_pred) {
                    int old = GET_OR_INIT(rd);
                    dd = NEW_DEF(rd, 0, nstmts);
                    defs[dd].is_pred_copy = 1; defs[dd].copy_from = old; fso_def_add_src(&defs[dd], old, 0);
                    defs[dd].multi_write = 1;
                } else {
                    dd = NEW_DEF(rd, 0, nstmts);
                }
                if (has_int_expr) defs[dd].is_uint = 1;
                for (int k = 0; k < st->nsrc; k++) fso_def_add_src(&defs[dd], st->src[k], st->src_int[k]);
                if (is_fs && mode == 3) {
                    if (fso_expr_unbounded(st->assign_rhs) || (st->assign_rhs[0] == 'c' && strchr(st->assign_rhs, '[')))
                        st->expr_unbounded = 1;
                } else if (is_fs && mode == 4) {
                    if (strstr(st->assign_rhs, "gl_FragCoord")) {
                        defs[dd].is_highp = 1;
                        defs[dd].is_depth_taint = 1;
                    } else if (fso_expr_has_large_hex(st->assign_rhs)) {
                        defs[dd].is_highp = 1;
                    }
                } else if (is_fs && strstr(st->assign_rhs, "gl_FragCoord")) {
                    defs[dd].is_highp = 1;
                }
                st->dst[0] = dd; st->ndst = 1;
                nstmts++; p = next_p; continue;
            }
        }
        goto bail;
    }

    /* Final exitcode register tracking */
    int exit_srcs[FSO_MAX_SRCS], nexit_srcs = 0;
    int exit_regs[FSO_MAX_SRCS], nexit_regs = 0;
    uint8_t exit_int[FSO_MAX_SRCS];
    fso_collect_reg_reads_ex(e->exitcode, exit_regs, exit_int, &nexit_regs);
    for (int k = 0; k < nexit_regs; k++) {
        int sd = GET_OR_INIT(exit_regs[k]);
        if (exit_int[k]) defs[sd].is_uint = 1;
        exit_srcs[nexit_srcs++] = sd;
    }
    if (e->uses_alpha) {
        const char *lbr = strstr(e->exitcode, "frag0 = vec4(");
        if (lbr) {
            const char *last_r = NULL, *q = lbr;
            while ((q = strstr(q, "F(r")) != NULL) { last_r = q; q++; }
            if (last_r) {
                int ar, al;
                if (fso_parse_reg_tok(last_r + 2, &ar, &al)) defs[GET_OR_INIT(ar)].is_highp = 1;
            }
        }
    }

    /* Propagate uint across copies / init dependencies, forward-propagate unbounded/world-space
     * taint in mode 3 (only clamp(f, 0.0, 1.0) acts as a range barrier), and propagate highp backwards. */
    int changed = 1;
    while (changed) {
        changed = 0;
        if (is_fs && mode == 3) {
            for (int k = 0; k < nstmts; k++) {
                FsoStmt *st = &stmts[k];
                if (st->kind == FSO_FP) {
                    int dd = st->dst[0];
                    int inp_unb = st->expr_unbounded || (st->nsrc == 0 && strchr(st->fp_expr, '[') != NULL);
                    for (int j = 0; j < st->nsrc && !inp_unb; j++) {
                        if (defs[st->src[j]].is_unbounded || defs[st->src[j]].is_uint) inp_unb = 1;
                    }
                    int copy_unb = st->is_pred && defs[dd].copy_from >= 0 && defs[defs[dd].copy_from].is_unbounded;
                    if (inp_unb) {
                        if (!st->force_highp_op) { st->force_highp_op = 1; changed = 1; }
                        if ((!st->fp_clamped || copy_unb) && !defs[dd].is_unbounded) {
                            defs[dd].is_unbounded = 1;
                            changed = 1;
                        }
                    } else if (copy_unb && !defs[dd].is_unbounded) {
                        defs[dd].is_unbounded = 1;
                        changed = 1;
                    }
                } else if (st->kind == FSO_ASSIGN) {
                    int dd = st->dst[0];
                    int unb = st->expr_unbounded;
                    for (int j = 0; j < st->nsrc && !unb; j++) {
                        if (defs[st->src[j]].is_unbounded || defs[st->src[j]].is_uint) unb = 1;
                    }
                    if (st->is_pred && defs[dd].copy_from >= 0 && defs[defs[dd].copy_from].is_unbounded) unb = 1;
                    if (unb && !defs[dd].is_unbounded) {
                        defs[dd].is_unbounded = 1;
                        changed = 1;
                    }
                }
            }
        } else if (is_fs && mode == 4) {
            for (int k = 0; k < nstmts; k++) {
                FsoStmt *st = &stmts[k];
                if (st->kind == FSO_FP) {
                    int dd = st->dst[0];
                    int has_recip = 0, has_dt = 0;
                    for (int j = 0; j < st->nsrc; j++) {
                        if (defs[st->src[j]].is_recip) has_recip = 1;
                        if (defs[st->src[j]].is_depth_taint) has_dt = 1;
                    }
                    if (st->is_pred && defs[dd].copy_from >= 0 && defs[defs[dd].copy_from].is_depth_taint) has_dt = 1;
                    if (has_recip || has_dt) {
                        if (!st->force_highp_op) { st->force_highp_op = 1; changed = 1; }
                        for (int j = 0; j < st->nsrc; j++) {
                            if (!defs[st->src[j]].is_highp && !defs[st->src[j]].is_uint) {
                                defs[st->src[j]].is_highp = 1;
                                changed = 1;
                            }
                        }
                    }
                    if (has_dt && !st->fp_clamped) {
                        if (!defs[dd].is_depth_taint) { defs[dd].is_depth_taint = 1; changed = 1; }
                        if (!defs[dd].is_highp && !defs[dd].is_uint) { defs[dd].is_highp = 1; changed = 1; }
                    }
                } else if (st->kind == FSO_ASSIGN && st->ndst == 1) {
                    int dd = st->dst[0];
                    int has_recip = 0, has_dt = 0;
                    for (int j = 0; j < st->nsrc; j++) {
                        if (defs[st->src[j]].is_recip) has_recip = 1;
                        if (defs[st->src[j]].is_depth_taint) has_dt = 1;
                    }
                    if (st->is_pred && defs[dd].copy_from >= 0) {
                        if (defs[defs[dd].copy_from].is_recip) has_recip = 1;
                        if (defs[defs[dd].copy_from].is_depth_taint) has_dt = 1;
                    }
                    if (has_recip && !defs[dd].is_recip) { defs[dd].is_recip = 1; defs[dd].is_highp = 1; changed = 1; }
                    if (has_dt && !defs[dd].is_depth_taint) { defs[dd].is_depth_taint = 1; defs[dd].is_highp = 1; changed = 1; }
                }
            }
        }
        for (int i = 0; i < ndefs; i++) {
            if (defs[i].copy_from >= 0) {
                int cf = defs[i].copy_from;
                if (defs[i].is_uint && !defs[cf].is_uint && !defs[cf].written) { defs[cf].is_uint = 1; changed = 1; }
                if (defs[cf].is_uint && !defs[i].is_uint && !defs[i].written) { defs[i].is_uint = 1; changed = 1; }
                if (defs[i].is_uint != defs[cf].is_uint) {
                    if (!defs[i].is_uint && !defs[i].is_highp) { defs[i].is_highp = 1; changed = 1; }
                    if (!defs[cf].is_uint && !defs[cf].is_highp) { defs[cf].is_highp = 1; changed = 1; }
                }
            }
            if (defs[i].is_uint) {
                /* If a uint variable comes from assign/copy/pred_copy, keep sources aligned cleanly */
                for (int k = 0; k < defs[i].nsrcs; k++) {
                    int s = defs[i].srcs[k];
                    if (defs[i].src_is_int[k] && !defs[s].is_uint) { defs[s].is_uint = 1; changed = 1; }
                }
            }
            if (defs[i].is_highp && !defs[i].is_uint) {
                for (int k = 0; k < defs[i].nsrcs; k++) {
                    int s = defs[i].srcs[k];
                    if (!defs[s].is_highp && !defs[s].is_uint) { defs[s].is_highp = 1; changed = 1; }
                }
            }
        }
        /* For ASSIGN/copy instructions: if src is uint and not converted, propagate uint if assign */
        for (int k = 0; k < nstmts; k++) {
            FsoStmt *st = &stmts[k];
            if (st->kind == FSO_ASSIGN && st->nsrc == 1 && st->ndst == 1) {
                int rr, ll;
                if (fso_parse_reg_tok(st->assign_rhs, &rr, &ll) && st->assign_rhs[ll] == 0) {
                    int s = st->src[0], d = st->dst[0];
                    if (defs[s].is_uint && !defs[d].is_uint) { defs[d].is_uint = 1; changed = 1; }
                    if (defs[d].is_uint && !defs[s].is_uint) { defs[s].is_uint = 1; changed = 1; }
                }
            }
        }
    }

    if (!allow_medp) {
        for (int i = 0; i < ndefs; i++) if (!defs[i].is_uint) defs[i].is_highp = 1;
    }

    /* Dead-def elimination (keeps TEX, CMP, DISCARD, EXIT roots, and all live scalar producers) */
    live_def = calloc((size_t)ndefs + 1, 1);
    live_stmt = calloc((size_t)nstmts + 1, 1);
    if (!live_def || !live_stmt) goto bail;
    for (int k = 0; k < nexit_srcs; k++) live_def[exit_srcs[k]] = 1;
    for (int k = nstmts - 1; k >= 0; k--) {
        FsoStmt *st = &stmts[k];
        int keep = (st->kind == FSO_TEX || st->kind == FSO_CMP || st->kind == FSO_DISCARD || st->kind == FSO_EXIT || st->kind == FSO_VOUT);
        for (int j = 0; j < st->ndst && !keep; j++) if (live_def[st->dst[j]]) keep = 1;
        if (keep) {
            live_stmt[k] = 1;
            for (int j = 0; j < st->nsrc; j++) live_def[st->src[j]] = 1;
            for (int j = 0; j < st->ndst; j++) {
                int cf = defs[st->dst[j]].copy_from;
                while (cf >= 0) {
                    live_def[cf] = 1;
                    cf = defs[cf].copy_from;
                }
            }
        }
    }

    /* Build declarations, rewritten body, and rewritten exitcode */
    char nb[24], nb2[24];
    for (int i = 0; i < ndefs; i++) {
        if (!live_def[i]) continue;
        const char *ty = defs[i].is_uint ? "uint" : (defs[i].is_highp || defs[i].is_unbounded || !allow_medp) ? "float" : "mediump float";
        const char *zv = defs[i].is_uint ? "0u" : "0.0";
        fso_emit(&decls, " %s %s = %s;\n", ty, fso_var_name(nb, defs, i), zv);
    }
    int anyp = 0;
    for (unsigned pr = 0; pr < 7; pr++) if (e->preds[pr]) { fso_emit(&decls, "%s p%u = false", anyp ? "," : " bool", pr); anyp = 1; }
    if (anyp) fso_emit(&decls, ";\n");
    if (!decls.s) fso_emit(&decls, "");

    for (int k = 0; k < nstmts; k++) {
        if (!live_stmt[k]) continue;
        FsoStmt *st = &stmts[k];
        if (st->is_pred) {
            for (int j = 0; j < st->ndst; j++) {
                int dd = st->dst[j];
                if (!live_def[dd] || defs[dd].copy_from < 0) continue;
                int cf = defs[dd].copy_from;
                if (live_def[cf]) {
                    if (defs[dd].is_uint == defs[cf].is_uint)
                        fso_emit(&body, "{ %s = %s; } ", fso_var_name(nb, defs, dd), fso_var_name(nb2, defs, cf));
                    else if (defs[dd].is_uint)
                        fso_emit(&body, "{ %s = U(%s); } ", fso_var_name(nb, defs, dd), fso_var_name(nb2, defs, cf));
                    else
                        fso_emit(&body, "{ %s = F(%s); } ", fso_var_name(nb, defs, dd), fso_var_name(nb2, defs, cf));
                }
            }
            fso_emit(&body, "if (%sp%d) { ", st->pred_neg ? "!" : "", st->pred_id);
        }
        else fso_emit(&body, "{ ");

        if (st->kind == FSO_DISCARD) {
            fso_emit(&body, "discard; ");
        } else if (st->kind == FSO_EXIT || st->kind == FSO_VOUT) {
            FsoBuf tmp = {0}, pre = {0};
            int mt = 0;
            fso_rewrite_expr(&tmp, &pre, &mt, st->inner, defs, st->src, st->nsrc, 0, 1);
            fso_emit(&body, "%s%s ", pre.s ? pre.s : "", tmp.s ? tmp.s : "");
            free(tmp.s); free(pre.s);
        } else if (st->kind == FSO_LDC_DYN) {
            FsoBuf hbuf = {0}, pre = {0};
            int mt = 0;
            fso_rewrite_expr(&hbuf, &pre, &mt, st->ldc_hdr, defs, st->src, st->nsrc, 0, 0);
            fso_emit(&body, "%s%s;", pre.s ? pre.s : "", hbuf.s ? hbuf.s : "");
            if (st->ndst >= 1 && live_def[st->dst[0]]) {
                int d1 = st->dst[0];
                fso_var_name(nb, defs, d1);
                if (st->ldc_rhs1) fso_emit(&body, " %s = %s;", nb, st->ldc_rhs1);
                else if (defs[d1].is_uint) fso_emit(&body, " %s = w;", nb);
                else fso_emit(&body, " %s = F(w);", nb);
            }
            if (st->ndst >= 2 && live_def[st->dst[1]] && st->ldc_rhs2) {
                int d2 = st->dst[1];
                fso_var_name(nb, defs, d2);
                if (defs[d2].is_uint) fso_emit(&body, " { uint w2 = wi + 1u; %s = %s; }", nb, st->ldc_rhs2);
                else fso_emit(&body, " { uint w2 = wi + 1u; %s = F(%s); }", nb, st->ldc_rhs2);
            }
            fso_emit(&body, " ");
            free(hbuf.s); free(pre.s);
        } else if (st->kind == FSO_UINT_STMT) {
            int dd = st->dst[0];
            FsoBuf pbuf = {0}, rbuf = {0}, pre = {0};
            int mt = 0;
            fso_rewrite_expr(&pbuf, &pre, &mt, st->u_pre, defs, st->src, st->nsrc, 0, 0);
            fso_rewrite_expr(&rbuf, &pre, &mt, st->assign_rhs, defs, st->src, st->nsrc, 0, 0);
            fso_emit(&body, "%s%s%s = %s; ", pre.s ? pre.s : "", pbuf.s ? pbuf.s : "", fso_var_name(nb, defs, dd), rbuf.s ? rbuf.s : "");
            free(pbuf.s); free(rbuf.s); free(pre.s);
        } else if (st->kind == FSO_CMP) {
            FsoBuf tmp = {0}, pre = {0};
            int mt = 0;
            fso_rewrite_expr(&tmp, &pre, &mt, st->cmp_expr, defs, st->src, st->nsrc, 0, 1);
            fso_emit(&body, "bool cmp = %s; %s ", tmp.s ? tmp.s : "", st->pred_assign);
            free(tmp.s); free(pre.s);
        } else if (st->kind == FSO_TEX) {
            int all_med = (st->ndst > 0) && allow_medp;
            for (int j = 0; j < st->ndst; j++) if (defs[st->dst[j]].is_uint || defs[st->dst[j]].is_highp || defs[st->dst[j]].is_unbounded) all_med = 0;
            FsoBuf tcall = {0}, pre = {0};
            int mt = 0;
            fso_rewrite_expr(&tcall, &pre, &mt, st->tex_call, defs, st->src, st->nsrc, 0, 1);
            fso_emit(&body, "%svec4 tv = %s;", all_med ? "mediump " : "", tcall.s ? tcall.s : "");
            for (int j = 0; j < st->ndst; j++) {
                int dd = st->dst[j];
                if (!live_def[dd]) continue;
                fso_var_name(nb, defs, dd);
                if (defs[dd].is_uint) fso_emit(&body, " %s = U(tv[%u]);", nb, st->tex_tv_comp[j]);
                else fso_emit(&body, " %s = tv[%u];", nb, st->tex_tv_comp[j]);
            }
            fso_emit(&body, " ");
            free(tcall.s); free(pre.s);
        } else if (st->kind == FSO_FSET) {
            int dd = st->dst[0];
            FsoBuf cbuf = {0}, pre = {0};
            int mt = 0;
            fso_rewrite_expr(&cbuf, &pre, &mt, st->fset_cond, defs, st->src, st->nsrc, 0, 1);
            if (defs[dd].is_uint) {
                fso_emit(&body, "uint res = (%s) ? 0x%08xu : 0u; %s = res; ", cbuf.s ? cbuf.s : "", st->fset_hex, fso_var_name(nb, defs, dd));
            } else {
                fso_emit(&body, "%s = (%s) ? 1.0 : 0.0; ", fso_var_name(nb, defs, dd), cbuf.s ? cbuf.s : "");
            }
            free(cbuf.s); free(pre.s);
        } else if (st->kind == FSO_FP) {
            int dd = st->dst[0];
            int med = !defs[dd].is_uint && !defs[dd].is_highp && !defs[dd].is_unbounded && !st->force_highp_op && allow_medp;
            FsoBuf ebuf = {0}, pbuf = {0}, pre = {0};
            int mt = 0;
            fso_rewrite_expr(&ebuf, &pre, &mt, st->fp_expr, defs, st->src, st->nsrc, med, 1);
            if (st->fp_post[0]) fso_rewrite_expr(&pbuf, &pre, &mt, st->fp_post, defs, st->src, st->nsrc, med, 1);
            fso_emit(&body, "%s%s float f = %s; %s %s = %s; ", pre.s ? pre.s : "", med ? "mediump" : "highp",
                     ebuf.s ? ebuf.s : "", pbuf.s ? pbuf.s : "", fso_var_name(nb, defs, dd),
                     defs[dd].is_uint ? "U(f)" : "f");
            free(ebuf.s); free(pbuf.s); free(pre.s);
        } else if (st->kind == FSO_ASSIGN) {
            int dd = st->dst[0];
            const char *rhs = st->assign_rhs;
            fso_var_name(nb, defs, dd);
            if (defs[dd].is_uint) {
                FsoBuf rbuf = {0}, pre = {0};
                int mt = 0;
                fso_rewrite_expr(&rbuf, &pre, &mt, rhs, defs, st->src, st->nsrc, 0, 0);
                fso_emit(&body, "%s = %s; ", nb, rbuf.s ? rbuf.s : "");
                free(rbuf.s); free(pre.s);
            } else if (strstr(rhs, " ? ") && strstr(rhs, " : ")) {
                const char *qm = strstr(rhs, " ? "), *cl = strstr(qm + 3, " : ");
                if (!cl) goto bail;
                char *cond = fso_strdup(rhs, (size_t)(qm - rhs));
                char *a_s = fso_strdup(qm + 3, (size_t)(cl - (qm + 3)));
                char *b_s = fso_strdup(cl + 3, strlen(cl + 3));
                int cr[FSO_MAX_SRCS], cn = 0;
                uint8_t ci[FSO_MAX_SRCS];
                fso_collect_reg_reads_ex(cond, cr, ci, &cn);
                FsoBuf ab = {0}, bb = {0};
                int ok = (cn == 0) &&
                         fso_emit_assign_val(&ab, a_s, defs, st->src, st->nsrc) &&
                         fso_emit_assign_val(&bb, b_s, defs, st->src, st->nsrc);
                if (ok) fso_emit(&body, "%s = %s ? %s : %s; ", nb, cond, ab.s, bb.s);
                free(cond); free(a_s); free(b_s); free(ab.s); free(bb.s);
                if (!ok) goto bail;
            } else {
                FsoBuf ab = {0};
                if (!fso_emit_assign_val(&ab, rhs, defs, st->src, st->nsrc)) { free(ab.s); goto bail; }
                fso_emit(&body, "%s = %s; ", nb, ab.s);
                free(ab.s);
            }
        }
        fso_emit(&body, "}\n");
    }

    {
        FsoBuf epre = {0};
        int mt = 0;
        fso_rewrite_expr(&exbuf, &epre, &mt, e->exitcode, defs, exit_srcs, nexit_srcs, 0, 1);
        free(epre.s);
    }
    if (!body.s) fso_emit(&body, "");
    if (!exbuf.s) fso_emit(&exbuf, "");

    free(e->s);
    e->s = body.s;
    e->len = body.len;
    e->cap = body.cap;
    free(live_def); free(live_stmt);
    free(defs); fso_free_stmts(stmts, nstmts);
    *decl_out = decls.s;
    *exit_out = exbuf.s;
    *out_medp = allow_medp;
    return 1;

bail:
    free(decls.s); free(body.s); free(exbuf.s);
    free(live_def); free(live_stmt);
    free(defs); fso_free_stmts(stmts, nstmts);
    return 0;
    #undef NEW_DEF
    #undef GET_OR_INIT
}
