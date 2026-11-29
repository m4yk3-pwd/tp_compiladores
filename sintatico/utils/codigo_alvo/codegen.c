#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>
#include <stdarg.h>

#include "utils/codigo_alvo/codegen.h"
#include "utils/codigo_intermediario/tac.h"

static FILE *g_file = NULL;
static int   g_echo = 0;

static void gen(const char *fmt, ...) {
    va_list ap;
    if (g_file) {
        va_start(ap, fmt);
        vfprintf(g_file, fmt, ap);
        va_end(ap);
    }
    if (g_echo) {
        va_start(ap, fmt);
        vfprintf(stdout, fmt, ap);
        va_end(ap);
    }
}

static int is_imm(const char *s) {
    if (!s || !*s) return 0;
    int i = 0;
    if (s[0] == '-') {
        if (!s[1]) return 0;
        i = 1;
    }
    int seen_digit = 0, seen_dot = 0;
    for (; s[i]; i++) {
        if (isdigit((unsigned char)s[i])) {
            seen_digit = 1;
        } else if (s[i] == '.' && !seen_dot) {
            seen_dot = 1;
        } else {
            return 0;
        }
    }
    return seen_digit;
}

static const char *imm_text(const char *s) {
    static char buf[32];
    int i = 0;
    for (; s[i] && s[i] != '.' && i < 31; i++) buf[i] = s[i];
    buf[i] = '\0';
    if (i == 0 || (i == 1 && buf[0] == '-')) { buf[0] = '0'; buf[1] = '\0'; }
    return buf;
}

/* Maps an intermediate-code name to a valid simulator identifier. Temporaries
 * "_tempN" become "TempN": a mixed-case name the source language can never
 * produce (locals are all-lowercase, globals all-uppercase), so it can never
 * collide with a user variable. Every other name is used verbatim. */
static const char *asm_name(const char *s) {
    static char buf[64];
    if (strncmp(s, "_temp", 5) == 0) {
        snprintf(buf, sizeof(buf), "Temp%s", s + 5);
        return buf;
    }
    return s;
}

/* LD <reg>, <operand>  (immediate or memory cell). */
static void load_op(const char *reg, const char *operand) {
    if (is_imm(operand))
        gen("    LD %s, #%s\n", reg, imm_text(operand));
    else
        gen("    LD %s, %s\n", reg, asm_name(operand));
}

/* ST <result>, <reg>. */
static void store_res(const char *result, const char *reg) {
    gen("    ST %s, %s\n", asm_name(result), reg);
}

/* ======================================================================= */
/* Quadruple read-set (for liveness around calls)                          */
/* ======================================================================= */

/* Fills r[0..1] with the data operands a quad READS (NULL when absent).
 * Labels and function names are not data cells, so they are never returned. */
static void quad_reads(Quad q, const char *r[2]) {
    const char *op = q.op;
    r[0] = NULL;
    r[1] = NULL;
    if (!strcmp(op, "+")  || !strcmp(op, "-")  || !strcmp(op, "*")  ||
        !strcmp(op, "/")  || !strcmp(op, "%")  || !strcmp(op, "<")  ||
        !strcmp(op, ">")  || !strcmp(op, "<=") || !strcmp(op, ">=") ||
        !strcmp(op, "==") || !strcmp(op, "!=") || !strcmp(op, "&&") ||
        !strcmp(op, "||") || !strcmp(op, "if_neq")) {
        r[0] = q.arg1;
        r[1] = q.arg2;
    } else if (!strcmp(op, "=")      || !strcmp(op, "uminus") ||
               !strcmp(op, "!")      || !strcmp(op, "ifFalse") ||
               !strcmp(op, "param")  || !strcmp(op, "return")) {
        r[0] = q.arg1;
    }
    /* call / goto / label / func_begin / func_end / formal_param read no cell */
}

/* Returns the memory cell a quad WRITES, or NULL. Label/branch targets are not
 * cells, so control-flow and jump ops write nothing. */
static const char *quad_write(Quad q) {
    const char *op = q.op;
    if (!strcmp(op, "+")  || !strcmp(op, "-")  || !strcmp(op, "*")  ||
        !strcmp(op, "/")  || !strcmp(op, "%")  || !strcmp(op, "<")  ||
        !strcmp(op, ">")  || !strcmp(op, "<=") || !strcmp(op, ">=") ||
        !strcmp(op, "==") || !strcmp(op, "!=") || !strcmp(op, "&&") ||
        !strcmp(op, "||") || !strcmp(op, "=")  || !strcmp(op, "uminus") ||
        !strcmp(op, "!")) {
        return q.result;
    }
    if (!strcmp(op, "call") || !strcmp(op, "formal_param")) {
        return (q.result && *q.result) ? q.result : NULL;
    }
    return NULL;
}

/* Collects the cells that are live after the call at `call_idx` (i.e. read by a
 * later quad in the same function), excluding the call's own result. These must
 * be preserved across the call because the callee may overwrite any cell. */
static void collect_save_set(int call_idx, const char *call_result,
                             const char *out[], int *out_n) {
    int n = 0;
    int fend = quad_count;
    for (int j = call_idx + 1; j < quad_count; j++) {
        if (!strcmp(quads[j].op, "func_end")) { fend = j; break; }
    }
    /* A cell is live across the call when it is READ by a later quad before any
     * later quad WRITES it: only then does its pre-call value still matter, so
     * only then must it be preserved. Cells merely (re)defined after the call
     * are skipped, which also avoids reading an uninitialised cell. */
    const char *written[256];
    int nw = 0;
    for (int j = call_idx + 1; j < fend; j++) {
        const char *r[2];
        quad_reads(quads[j], r);
        for (int t = 0; t < 2; t++) {
            const char *x = r[t];
            if (!x || !*x) continue;
            if (is_imm(x)) continue;
            if (call_result && *call_result && !strcmp(x, call_result)) continue;
            int done = 0;
            for (int u = 0; u < nw; u++)
                if (!strcmp(written[u], x)) { done = 1; break; }  /* redefined: dead */
            if (done) continue;
            for (int u = 0; u < n; u++)
                if (!strcmp(out[u], x)) { done = 1; break; }       /* already saved */
            if (!done && n < 255) out[n++] = x;
        }
        const char *w = quad_write(quads[j]);
        if (w && *w) {
            int dup = 0;
            for (int u = 0; u < nw; u++)
                if (!strcmp(written[u], w)) { dup = 1; break; }
            if (!dup && nw < 256) written[nw++] = w;
        }
    }
    *out_n = n;
}

/* ======================================================================= */
/* Per-quadruple translation                                               */
/* ======================================================================= */

/* Pending call arguments (from `param` quads), consumed by the next `call`. */
static const char *pending[64];
static int         pending_top = 0;

/* 1-based index of the next formal parameter inside the current function. */
static int param_idx = 0;

/* result = arg1 <instr> arg2, a plain three-operand instruction. */
static void bin(const char *instr, Quad q) {
    load_op("R1", q.arg1);
    load_op("R2", q.arg2);
    gen("    %s R3, R1, R2\n", instr);
    store_res(q.result, "R3");
}

/* Normalizes reg to a strict boolean 0/1 in place (reg != 0 -> 1). */
static void normalize_bool(const char *reg) {
    gen("    LD R6, #0\n");
    gen("    SEQ R6, %s, R6\n", reg);   /* R6 = (reg == 0)        */
    gen("    LD R5, #1\n");
    gen("    SUB %s, R5, R6\n", reg);   /* reg = 1 - (reg == 0)   */
}

static void emit_quad_code(int i) {
    Quad q = quads[i];
    const char *op = q.op;

    /* --- Arithmetic ---------------------------------------------------- */
    if      (!strcmp(op, "+")) bin("ADD", q);
    else if (!strcmp(op, "-")) bin("SUB", q);
    else if (!strcmp(op, "*")) bin("MUL", q);
    else if (!strcmp(op, "/")) bin("DIV", q);
    else if (!strcmp(op, "%")) bin("MOD", q);

    /* --- Relational: result is 1/0 ------------------------------------- */
    else if (!strcmp(op, "<")) {
        load_op("R1", q.arg1); load_op("R2", q.arg2);
        gen("    SLT R3, R1, R2\n");            /* a < b */
        store_res(q.result, "R3");
    }
    else if (!strcmp(op, ">")) {
        load_op("R1", q.arg1); load_op("R2", q.arg2);
        gen("    SLT R3, R2, R1\n");            /* a > b  ==  b < a */
        store_res(q.result, "R3");
    }
    else if (!strcmp(op, "<=")) {
        load_op("R1", q.arg1); load_op("R2", q.arg2);
        gen("    SLT R3, R2, R1\n");            /* a > b */
        gen("    LD R4, #1\n");
        gen("    SUB R3, R4, R3\n");            /* 1 - (a > b)  ==  a <= b */
        store_res(q.result, "R3");
    }
    else if (!strcmp(op, ">=")) {
        load_op("R1", q.arg1); load_op("R2", q.arg2);
        gen("    SLT R3, R1, R2\n");            /* a < b */
        gen("    LD R4, #1\n");
        gen("    SUB R3, R4, R3\n");            /* 1 - (a < b)  ==  a >= b */
        store_res(q.result, "R3");
    }
    else if (!strcmp(op, "==")) {
        load_op("R1", q.arg1); load_op("R2", q.arg2);
        gen("    SEQ R3, R1, R2\n");
        store_res(q.result, "R3");
    }
    else if (!strcmp(op, "!=")) {
        load_op("R1", q.arg1); load_op("R2", q.arg2);
        gen("    SEQ R3, R1, R2\n");            /* a == b */
        gen("    LD R4, #1\n");
        gen("    SUB R3, R4, R3\n");            /* 1 - (a == b)  ==  a != b */
        store_res(q.result, "R3");
    }

    /* --- Logical (operands normalized to 0/1 then bitwise) ------------- */
    else if (!strcmp(op, "&&")) {
        load_op("R1", q.arg1); load_op("R2", q.arg2);
        normalize_bool("R1"); normalize_bool("R2");
        gen("    AND R3, R1, R2\n");
        store_res(q.result, "R3");
    }
    else if (!strcmp(op, "||")) {
        load_op("R1", q.arg1); load_op("R2", q.arg2);
        normalize_bool("R1"); normalize_bool("R2");
        gen("    OR R3, R1, R2\n");
        store_res(q.result, "R3");
    }

    /* --- Unary --------------------------------------------------------- */
    else if (!strcmp(op, "uminus")) {
        load_op("R1", q.arg1);
        gen("    LD R2, #0\n");
        gen("    SUB R3, R2, R1\n");            /* 0 - a */
        store_res(q.result, "R3");
    }
    else if (!strcmp(op, "!")) {
        load_op("R1", q.arg1);
        gen("    LD R2, #0\n");
        gen("    SEQ R3, R1, R2\n");            /* a == 0 */
        store_res(q.result, "R3");
    }

    /* --- Copy / assignment --------------------------------------------- */
    else if (!strcmp(op, "=")) {
        load_op("R1", q.arg1);
        store_res(q.result, "R1");
    }

    /* --- Control flow -------------------------------------------------- */
    else if (!strcmp(op, "label")) {
        gen("%s:\n", asm_name(q.result));
    }
    else if (!strcmp(op, "goto")) {
        gen("    BR %s\n", q.result);
    }
    else if (!strcmp(op, "ifFalse")) {
        load_op("R1", q.arg1);
        gen("    BEQZ R1, %s\n", q.result);     /* branch when condition is 0 */
    }
    else if (!strcmp(op, "if_neq")) {
        load_op("R1", q.arg1); load_op("R2", q.arg2);
        gen("    SEQ R3, R1, R2\n");            /* 1 when equal */
        gen("    BEQZ R3, %s\n", q.result);     /* branch when NOT equal */
    }

    /* --- Functions ----------------------------------------------------- */
    else if (!strcmp(op, "func_begin")) {
        gen("\n%s:\n", q.result);
        param_idx = 0;
    }
    else if (!strcmp(op, "formal_param")) {
        param_idx++;
        if (param_idx <= 3)
            gen("    ST %s, R%d\n", asm_name(q.result), param_idx);
        else
            gen("    ; AVISO: parametro '%s' alem de R3 nao suportado\n", q.result);
    }
    else if (!strcmp(op, "func_end")) {
        gen("    RET\n");
    }
    else if (!strcmp(op, "param")) {
        if (pending_top < 64) pending[pending_top++] = q.arg1;
    }
    else if (!strcmp(op, "call")) {
        int nargs = atoi(q.arg2);
        int base  = pending_top - nargs;
        if (base < 0) base = 0;

        /* Save cells that are live after the call (recursion safety). */
        const char *save[256];
        int ns = 0;
        collect_save_set(i, q.result, save, &ns);
        for (int k = 0; k < ns; k++) {
            gen("    LD R7, %s\n", asm_name(save[k]));
            gen("    PUSH R7\n");
        }

        /* Pass arguments in R1..R3. */
        if (nargs > 3)
            gen("    ; AVISO: mais de 3 argumentos nao suportados\n");
        for (int a = 0; a < nargs && a < 3; a++) {
            char reg[4];
            snprintf(reg, sizeof(reg), "R%d", a + 1);
            load_op(reg, pending[base + a]);
        }

        gen("    CALL %s\n", q.arg1);

        /* Result returns in R0. */
        if (q.result && q.result[0])
            gen("    ST %s, R0\n", asm_name(q.result));

        /* Restore saved cells in reverse order. */
        for (int k = ns - 1; k >= 0; k--) {
            gen("    POP R7\n");
            gen("    ST %s, R7\n", asm_name(save[k]));
        }

        pending_top = base;
    }
    else if (!strcmp(op, "return")) {
        if (q.arg1 && q.arg1[0]) load_op("R0", q.arg1);
        gen("    RET\n");
    }
    /* Unknown ops are ignored (should not occur for valid programs). */
}

/* ======================================================================= */
/* Driver                                                                  */
/* ======================================================================= */

void generate_target_code(const char *out_path, int echo) {
    g_file = out_path ? fopen(out_path, "w") : NULL;
    g_echo = echo;
    pending_top = 0;
    param_idx = 0;

    if (echo) printf("\n=== CODIGO ALVO (ASSEMBLY) ===\n");

    gen("; ============================================================\n");
    gen("; Codigo-alvo gerado automaticamente pelo compilador.\n");
    gen("; Maquina hipotetica (simulador do Aho) - inteiros de 32 bits.\n");
    gen("; Convencao: R0 = retorno, R1-R3 = argumentos, R7 = auxiliar.\n");
    gen("; Temporarios em memoria nomeados TempN.\n");
    gen("; ============================================================\n");

    /* Program entry: jump into main (or the first function declared). */
    const char *entry = NULL;
    for (int i = 0; i < quad_count; i++) {
        if (!strcmp(quads[i].op, "func_begin")) {
            if (!entry) entry = quads[i].result;
            if (!strcmp(quads[i].result, "main")) { entry = "main"; break; }
        }
    }
    if (entry) {
        gen("    CALL %s\n", entry);
        gen("    HALT\n");
    }

    /* Translate every quadruple. */
    for (int i = 0; i < quad_count; i++)
        emit_quad_code(i);

    if (g_file) {
        fclose(g_file);
        g_file = NULL;
    }
    if (echo && out_path)
        printf("\n(Assembly tambem gravado em: %s)\n", out_path);
}
