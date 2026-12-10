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

/* Name of the function whose quadruples are being translated. */
static const char *cur_func = "";

/* Maps an intermediate-code name to a valid simulator identifier.
 * - Temporaries "_tempN" become "TempN": a mixed-case name the source language
 *   can never produce (locals are all-lowercase, globals all-uppercase).
 * - Locals and parameters (lowercase names) are qualified with the enclosing
 *   function, e.g. "n" in calcularFat becomes "calcularFat_n". Without this,
 *   every function would share a single memory cell per name and a callee
 *   would overwrite the caller's variables. Function names cannot contain '_',
 *   so the first '_' separates function and variable unambiguously.
 * - Globals (uppercase) and labels are used verbatim. */
static const char *asm_name(const char *s) {
    static char buf[128];
    if (strncmp(s, "_temp", 5) == 0) {
        snprintf(buf, sizeof(buf), "Temp%s", s + 5);
        return buf;
    }
    if (islower((unsigned char)s[0])) {
        snprintf(buf, sizeof(buf), "%s_%s", cur_func, s);
        return buf;
    }
    return s;
}

/* A memory cell private to the current function activation: a local,
 * parameter or temporary. Globals, immediates and string literals are not. */
static int is_private_cell(const char *x) {
    return x && *x && !is_imm(x) &&
           (x[0] == '_' || islower((unsigned char)x[0]));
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

/* ======================================================================= */
/* Call arguments                                                          */
/* ======================================================================= */

/* Arguments of each `call` quad, indexed by quad. `param` quads are emitted in
 * order before their call (nested calls consume theirs first), so a stack
 * replayed over the whole program pairs every argument with its call. */
#define CG_MAX_ARGS 64
static const char **call_args  = NULL;   /* quad_count * CG_MAX_ARGS slots */
static int         *call_nargs = NULL;

static void collect_call_args(void) {
    const char *stack[CG_MAX_ARGS];
    int top = 0;
    call_args  = calloc((size_t)(quad_count ? quad_count : 1) * CG_MAX_ARGS, sizeof(*call_args));
    call_nargs = calloc((size_t)(quad_count ? quad_count : 1), sizeof(*call_nargs));
    for (int i = 0; i < quad_count; i++) {
        if (!strcmp(quads[i].op, "param")) {
            if (top < CG_MAX_ARGS) stack[top++] = quads[i].arg1;
        } else if (!strcmp(quads[i].op, "call")) {
            int n = atoi(quads[i].arg2);
            int base = top - n < 0 ? 0 : top - n;
            for (int a = base; a < top; a++)
                call_args[(size_t)i * CG_MAX_ARGS + (a - base)] = stack[a];
            call_nargs[i] = top - base;
            top = base;
        }
    }
}

/* ======================================================================= */
/* Liveness inside one function (for saving values around calls)          */
/* ======================================================================= */

/* Every cell of a function lives at a fixed global address, so a recursive
 * call overwrites the caller's locals and temporaries. Around each call, the
 * private cells that are LIVE after it (read on some path before being
 * rewritten) are pushed and popped back. Liveness is computed by the usual
 * backward data-flow over the function's control-flow graph, so loops and
 * branches are handled. Globals are never saved: a callee may legitimately
 * change them. */
#define MAX_CELLS 256
static int  fn_begin = 0, fn_end = -1;  /* quad range of the current function */
static const char *cells[MAX_CELLS];
static int  ncells = 0;
static unsigned char *live_in = NULL;   /* (fn_end-fn_begin+1) x ncells */

static int cell_id(const char *x, int add) {
    if (!is_private_cell(x)) return -1;
    for (int k = 0; k < ncells; k++)
        if (!strcmp(cells[k], x)) return k;
    if (!add || ncells >= MAX_CELLS) return -1;
    cells[ncells] = x;
    return ncells++;
}

/* Cells read by quad i, including a call's own arguments. */
static int quad_uses(int i, const char *u[], int max) {
    int n = 0;
    const char *r[2];
    quad_reads(quads[i], r);
    for (int t = 0; t < 2; t++)
        if (r[t] && n < max) u[n++] = r[t];
    if (!strcmp(quads[i].op, "call"))
        for (int a = 0; a < call_nargs[i] && n < max; a++)
            u[n++] = call_args[(size_t)i * CG_MAX_ARGS + a];
    return n;
}

static int label_index(const char *lbl) {
    for (int j = fn_begin; j <= fn_end; j++)
        if (!strcmp(quads[j].op, "label") && !strcmp(quads[j].result, lbl))
            return j;
    return -1;
}

/* Successors of quad i inside the function (-1 = none). */
static void quad_succ(int i, int s[2]) {
    const char *op = quads[i].op;
    s[0] = s[1] = -1;
    if (!strcmp(op, "return") || !strcmp(op, "func_end")) return;
    if (!strcmp(op, "goto")) { s[0] = label_index(quads[i].result); return; }
    if (i + 1 <= fn_end) s[0] = i + 1;
    if (!strcmp(op, "ifFalse") || !strcmp(op, "if_neq"))
        s[1] = label_index(quads[i].result);
}

#define LIVE(j, k) live_in[(size_t)((j) - fn_begin) * MAX_CELLS + (k)]

static void analyze_function(int begin) {
    fn_begin = begin;
    fn_end = begin;
    while (fn_end < quad_count - 1 && strcmp(quads[fn_end].op, "func_end")) fn_end++;

    ncells = 0;
    for (int j = fn_begin; j <= fn_end; j++) {
        const char *u[CG_MAX_ARGS + 2];
        int nu = quad_uses(j, u, CG_MAX_ARGS + 2);
        for (int t = 0; t < nu; t++) cell_id(u[t], 1);
        const char *w = quad_write(quads[j]);
        if (w) cell_id(w, 1);
    }

    free(live_in);
    live_in = calloc((size_t)(fn_end - fn_begin + 1) * MAX_CELLS, 1);

    int changed = 1;
    while (changed) {
        changed = 0;
        for (int j = fn_end; j >= fn_begin; j--) {
            unsigned char in[MAX_CELLS] = {0};
            int s[2];
            quad_succ(j, s);
            for (int t = 0; t < 2; t++)          /* out = union of succ in */
                if (s[t] >= 0)
                    for (int k = 0; k < ncells; k++) in[k] |= LIVE(s[t], k);
            const char *w = quad_write(quads[j]); /* in = out - def ...    */
            int d = w ? cell_id(w, 0) : -1;
            if (d >= 0) in[d] = 0;
            const char *u[CG_MAX_ARGS + 2];          /* ... + use             */
            int nu = quad_uses(j, u, CG_MAX_ARGS + 2);
            for (int t = 0; t < nu; t++) {
                int k = cell_id(u[t], 0);
                if (k >= 0) in[k] = 1;
            }
            for (int k = 0; k < ncells; k++)
                if (LIVE(j, k) != in[k]) { LIVE(j, k) = in[k]; changed = 1; }
        }
    }
}

/* Private cells live right after the call at quad i, except its own result. */
static void collect_save_set(int i, const char *out[], int *out_n) {
    int n = 0;
    int s[2];
    quad_succ(i, s);
    int res = (quads[i].result && *quads[i].result) ? cell_id(quads[i].result, 0) : -1;
    for (int k = 0; k < ncells; k++) {
        if (k == res) continue;
        int live = 0;
        for (int t = 0; t < 2; t++)
            if (s[t] >= 0 && LIVE(s[t], k)) live = 1;
        if (live) out[n++] = cells[k];
    }
    *out_n = n;
}

/* ======================================================================= */
/* Per-quadruple translation                                               */
/* ======================================================================= */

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
        cur_func = q.result;
        param_idx = 0;
        analyze_function(i);
    }
    else if (!strcmp(op, "formal_param")) {
        param_idx++;
        if (param_idx <= 3)
            gen("    ST %s, R%d\n", asm_name(q.result), param_idx);
        else
            gen("    ; AVISO: parametro '%s' alem de R3 nao suportado\n", q.result);
    }
    else if (!strcmp(op, "func_end")) {
        /* Implicit return, unless the body already ends in an explicit one
         * (a second RET there would be unreachable). */
        if (i == 0 || strcmp(quads[i - 1].op, "return"))
            gen("    RET\n");
    }
    else if (!strcmp(op, "param")) {
        /* Arguments are loaded at the call itself (see collect_call_args). */
    }
    else if (!strcmp(op, "call")) {
        int nargs = call_nargs[i];
        const char **args = &call_args[(size_t)i * CG_MAX_ARGS];

        /* Save cells that are live after the call (recursion safety). */
        const char *save[MAX_CELLS];
        int ns = 0;
        collect_save_set(i, save, &ns);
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
            load_op(reg, args[a]);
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
    param_idx = 0;
    cur_func = "";
    collect_call_args();

    if (echo) printf("\n=== CODIGO ALVO (ASSEMBLY) ===\n");

    gen("; ============================================================\n");
    gen("; Codigo-alvo gerado automaticamente pelo compilador.\n");
    gen("; Maquina hipotetica (simulador do Aho) - inteiros de 32 bits.\n");
    gen("; Convencao: R0 = retorno, R1-R3 = argumentos, R7 = auxiliar.\n");
    gen("; Temporarios em memoria nomeados TempN; locais e parametros\n");
    gen("; qualificados pela funcao (funcao_variavel); globais sem prefixo.\n");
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

    free(call_args);  call_args  = NULL;
    free(call_nargs); call_nargs = NULL;
    free(live_in);    live_in    = NULL;

    if (g_file) {
        fclose(g_file);
        g_file = NULL;
    }
    if (echo && out_path)
        printf("\n(Assembly tambem gravado em: %s)\n", out_path);
}
