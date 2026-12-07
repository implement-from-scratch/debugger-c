#include "debugger.h"

#include <errno.h>
#include <signal.h>
#include <stddef.h>
#include <stdlib.h>
#include <string.h>

/* ---- names and addresses ------------------------------------------------- */

/* A PIE's symbols are offsets from its load base; others are absolute. */
static uint64_t load_bias(const debugger_t *d)
{
    return d->syms.pie ? d->proc.base : 0;
}

static const symbol_t *function_at(const debugger_t *d, uint64_t addr)
{
    const symbol_t *s = symtab_lookup(&d->syms, addr - load_bias(d));
    return s && s->is_function ? s : NULL;
}

void debugger_describe(const debugger_t *d, uint64_t addr, char *out, size_t len)
{
    const symbol_t *s = symtab_lookup(&d->syms, addr - load_bias(d));
    if (s == NULL) {
        snprintf(out, len, "??");
        return;
    }
    uint64_t offset = addr - load_bias(d) - s->addr;
    if (offset == 0) {
        snprintf(out, len, "%s", s->name);
    } else {
        snprintf(out, len, "%s+%llu", s->name, (unsigned long long)offset);
    }
}

int debugger_resolve(const debugger_t *d, const char *spec, uint64_t *addr)
{
    if (strncmp(spec, "0x", 2) == 0) {
        char *end;
        errno = 0;
        unsigned long long v = strtoull(spec, &end, 16);
        if (errno != 0 || *end != '\0') {
            return -1;
        }
        *addr = v;
        return 0;
    }
    const symbol_t *s = symtab_find(&d->syms, spec);
    if (s == NULL) {
        return -1;
    }
    *addr = s->addr + load_bias(d);
    return 0;
}

static const char *signal_name(int sig)
{
    switch (sig) {
        case SIGSEGV:
            return "SIGSEGV";
        case SIGABRT:
            return "SIGABRT";
        case SIGFPE:
            return "SIGFPE";
        case SIGILL:
            return "SIGILL";
        case SIGBUS:
            return "SIGBUS";
        case SIGTRAP:
            return "SIGTRAP";
        case SIGINT:
            return "SIGINT";
        case SIGTERM:
            return "SIGTERM";
        case SIGKILL:
            return "SIGKILL";
        default:
            return "signal";
    }
}

/* ---- starting and stopping ----------------------------------------------- */

int debugger_start(debugger_t *d, const char *path, char *const argv[], FILE *out)
{
    memset(d, 0, sizeof(*d));
    d->out = out;
    bp_init(&d->bps);
    char err[256];
    if (symtab_load(&d->syms, path, err, sizeof(err)) != 0) {
        fprintf(out, "mdb: %s\n", err);
        return -1;
    }
    if (process_launch(&d->proc, path, argv) != 0) {
        fprintf(out, "mdb: cannot start %s\n", path);
        symtab_free(&d->syms);
        return -1;
    }
    d->running = true;
    fprintf(out,
            "Started %s (process %d), stopped before its first instruction\n",
            path,
            (int)d->proc.pid);
    return 0;
}

void debugger_stop(debugger_t *d)
{
    if (d->running) {
        process_kill(&d->proc);
        d->running = false;
    }
    symtab_free(&d->syms);
}

/* Says why the program stopped, after a continue. */
static void report_stop(debugger_t *d)
{
    char where[128];
    process_t *p = &d->proc;
    if (p->state == PROC_EXITED) {
        fprintf(d->out, "Program exited with status %d\n", p->status);
        d->running = false;
        return;
    }
    if (p->state == PROC_KILLED) {
        fprintf(d->out, "Program terminated by signal %s\n", signal_name(p->status));
        d->running = false;
        return;
    }
    breakpoint_t *bp = bp_hit(&d->bps, p);
    struct user_regs_struct regs;
    process_get_regs(p, &regs);
    debugger_describe(d, regs.rip, where, sizeof(where));
    if (bp) {
        fprintf(d->out,
                "Breakpoint %d hit in %s at 0x%llx\n",
                bp->id,
                where,
                (unsigned long long)regs.rip);
        return;
    }
    /* Any other signal is the program's own (a crash, an abort). Remember
     * it, so continuing delivers it, as it would without a debugger. */
    if (p->status != SIGTRAP) {
        d->pending_signal = p->status;
    }
    fprintf(d->out,
            "Program received signal %s (%s) in %s at 0x%llx\n",
            signal_name(p->status),
            strsignal(p->status),
            where,
            (unsigned long long)regs.rip);
}

/* ---- commands ------------------------------------------------------------ */

static bool need_process(debugger_t *d)
{
    if (!d->running) {
        fprintf(d->out, "The program is not running.\n");
        return false;
    }
    return true;
}

static void cmd_break(debugger_t *d, const char *spec)
{
    uint64_t addr;
    if (spec == NULL || debugger_resolve(d, spec, &addr) != 0) {
        fprintf(d->out, "No symbol or address '%s'\n", spec ? spec : "");
        return;
    }
    breakpoint_t *bp = bp_add(&d->bps, &d->proc, addr);
    if (bp == NULL) {
        fprintf(d->out, "Cannot set a breakpoint at 0x%llx\n", (unsigned long long)addr);
        return;
    }
    char where[128];
    debugger_describe(d, addr, where, sizeof(where));
    fprintf(d->out, "Breakpoint %d at 0x%llx: %s\n", bp->id, (unsigned long long)addr, where);
}

static void cmd_continue(debugger_t *d)
{
    /* Execute the instruction under a breakpoint we are stopped on, then
     * run freely. */
    if (bp_step_over(&d->bps, &d->proc) != 0) {
        fprintf(d->out, "Cannot step over the breakpoint\n");
        return;
    }
    if (d->proc.state == PROC_STOPPED) {
        int sig = d->pending_signal;
        d->pending_signal = 0;
        fflush(d->out); /* our output before the program's */
        if (process_continue(&d->proc, sig) != 0) {
            fprintf(d->out, "Cannot continue\n");
            return;
        }
    }
    report_stop(d);
}

static void cmd_step(debugger_t *d, int count)
{
    for (int i = 0; i < count && d->running; i++) {
        struct user_regs_struct regs;
        process_get_regs(&d->proc, &regs);
        if (bp_at(&d->bps, regs.rip)) {
            /* Stepping off a breakpoint: bp_step_over executes the real
             * instruction, which is the step. */
            if (bp_step_over(&d->bps, &d->proc) != 0) {
                fprintf(d->out, "Cannot step\n");
                return;
            }
        } else if (process_step(&d->proc) != 0) {
            fprintf(d->out, "Cannot step\n");
            return;
        }
        if (d->proc.state != PROC_STOPPED || d->proc.status != SIGTRAP) {
            report_stop(d);
            return;
        }
    }
    if (d->running) {
        struct user_regs_struct regs;
        char where[128];
        process_get_regs(&d->proc, &regs);
        debugger_describe(d, regs.rip, where, sizeof(where));
        fprintf(d->out, "0x%llx in %s\n", (unsigned long long)regs.rip, where);
    }
}

typedef struct {
    const char *name;
    size_t offset;
} reg_name_t;

#define REG(r) {#r, offsetof(struct user_regs_struct, r)}
static const reg_name_t REGS[] = {
    REG(rip),
    REG(rsp),
    REG(rbp),
    REG(rax),
    REG(rbx),
    REG(rcx),
    REG(rdx),
    REG(rsi),
    REG(rdi),
    REG(r8),
    REG(r9),
    REG(r10),
    REG(r11),
    REG(r12),
    REG(r13),
    REG(r14),
    REG(r15),
    REG(eflags),
};

static uint64_t reg_value(const struct user_regs_struct *regs, size_t offset)
{
    uint64_t v;
    memcpy(&v, (const char *)regs + offset, sizeof(v));
    return v;
}

static void cmd_regs(debugger_t *d)
{
    struct user_regs_struct regs;
    if (process_get_regs(&d->proc, &regs) != 0) {
        fprintf(d->out, "Cannot read registers\n");
        return;
    }
    for (size_t i = 0; i < sizeof(REGS) / sizeof(REGS[0]); i++) {
        fprintf(d->out,
                "%-7s 0x%016llx\n",
                REGS[i].name,
                (unsigned long long)reg_value(&regs, REGS[i].offset));
    }
}

static void cmd_print(debugger_t *d, const char *name)
{
    if (name && name[0] == '$') {
        name++;
    }
    struct user_regs_struct regs;
    for (size_t i = 0; name && i < sizeof(REGS) / sizeof(REGS[0]); i++) {
        if (strcmp(REGS[i].name, name) == 0 && process_get_regs(&d->proc, &regs) == 0) {
            uint64_t v = reg_value(&regs, REGS[i].offset);
            fprintf(d->out, "%s = %lld (0x%llx)\n", name, (long long)v, (unsigned long long)v);
            return;
        }
    }
    fprintf(d->out, "No register '%s'\n", name ? name : "");
}

static void cmd_examine(debugger_t *d, const char *spec, const char *count_text)
{
    uint64_t addr;
    if (spec == NULL || debugger_resolve(d, spec, &addr) != 0) {
        fprintf(d->out, "No symbol or address '%s'\n", spec ? spec : "");
        return;
    }
    int count = count_text ? atoi(count_text) : 1;
    for (int i = 0; i < count && i < 64; i++) {
        uint64_t word;
        if (process_read_word(&d->proc, addr + 8 * (uint64_t)i, &word) != 0) {
            fprintf(d->out, "Cannot read 0x%llx\n", (unsigned long long)(addr + 8 * (uint64_t)i));
            return;
        }
        fprintf(d->out,
                "0x%llx: 0x%016llx\n",
                (unsigned long long)(addr + 8 * (uint64_t)i),
                (unsigned long long)word);
    }
}

/*
 * Walks the stack through saved frame pointers. A function compiled with
 * frame pointers starts with
 *
 *     endbr64            (4 bytes, when built with CET; optional)
 *     push %rbp          save the caller's frame pointer
 *     mov  %rsp,%rbp     this frame's base
 *
 * so in its body [rbp] is the caller's rbp and [rbp + 8] the return
 * address. Before those instructions have run, the frame does not exist
 * yet, and the return address is found from rsp instead.
 */
static void cmd_backtrace(debugger_t *d)
{
    struct user_regs_struct regs;
    if (process_get_regs(&d->proc, &regs) != 0) {
        fprintf(d->out, "Cannot read registers\n");
        return;
    }
    char where[128];
    uint64_t pc = regs.rip;
    uint64_t fp = regs.rbp;
    uint64_t ret = 0;
    debugger_describe(d, pc, where, sizeof(where));
    fprintf(d->out, "#0  0x%016llx in %s\n", (unsigned long long)pc, where);

    const symbol_t *f = function_at(d, pc);
    bool ok;
    if (f) {
        uint64_t start = f->addr + load_bias(d);
        uint64_t first = 0;
        process_read_word(&d->proc, start, &first);
        uint64_t skip = (first & 0xffffffff) == 0xfa1e0ff3 ? 4 : 0; /* endbr64 */
        if (pc - start <= skip) {
            ok = process_read_word(&d->proc, regs.rsp, &ret) == 0; /* nothing pushed yet */
        } else if (pc - start == skip + 1) {
            ok = process_read_word(&d->proc, regs.rsp + 8, &ret) == 0; /* rbp pushed */
        } else {
            ok = process_read_word(&d->proc, fp + 8, &ret) == 0 &&
                 process_read_word(&d->proc, fp, &fp) == 0;
        }
    } else {
        ok = false; /* not in our code: frame pointers cannot be trusted */
    }

    for (int i = 1; ok && i < 64; i++) {
        debugger_describe(d, ret, where, sizeof(where));
        fprintf(d->out, "#%d  0x%016llx in %s\n", i, (unsigned long long)ret, where);
        const symbol_t *caller = function_at(d, ret);
        /* Stop at main: what calls it is the C library's startup code. */
        if (caller == NULL || strcmp(caller->name, "main") == 0 || fp == 0) {
            break;
        }
        uint64_t next_fp = 0;
        ok = process_read_word(&d->proc, fp + 8, &ret) == 0 &&
             process_read_word(&d->proc, fp, &next_fp) == 0;
        fp = next_fp;
    }
}

static void cmd_info(debugger_t *d, const char *what, const char *arg)
{
    if (what && (strcmp(what, "breakpoints") == 0 || strcmp(what, "b") == 0)) {
        bool any = false;
        for (int i = 0; i < MAX_BREAKPOINTS; i++) {
            const breakpoint_t *bp = &d->bps.bps[i];
            if (bp->id == 0) {
                continue;
            }
            char where[128];
            debugger_describe(d, bp->addr, where, sizeof(where));
            fprintf(d->out,
                    "%d  0x%llx  %s  hit %u time%s\n",
                    bp->id,
                    (unsigned long long)bp->addr,
                    where,
                    bp->hits,
                    bp->hits == 1 ? "" : "s");
            any = true;
        }
        if (!any) {
            fprintf(d->out, "No breakpoints.\n");
        }
    } else if (what && strcmp(what, "registers") == 0) {
        if (need_process(d)) {
            cmd_regs(d);
        }
    } else if (what && strcmp(what, "symbol") == 0) {
        uint64_t addr;
        char where[128];
        if (arg == NULL || debugger_resolve(d, arg, &addr) != 0) {
            fprintf(d->out, "No symbol or address '%s'\n", arg ? arg : "");
            return;
        }
        debugger_describe(d, addr, where, sizeof(where));
        fprintf(d->out, "0x%llx is %s\n", (unsigned long long)addr, where);
    } else {
        fprintf(d->out, "info breakpoints | info registers | info symbol ADDR\n");
    }
}

bool debugger_command(debugger_t *d, char *line)
{
    char *words[4] = {NULL, NULL, NULL, NULL};
    int n = 0;
    for (char *tok = strtok(line, " \t"); tok && n < 4; tok = strtok(NULL, " \t")) {
        words[n++] = tok;
    }
    const char *cmd = words[0];
    if (cmd == NULL || cmd[0] == '#') {
        return true;
    }
    if (strcmp(cmd, "quit") == 0 || strcmp(cmd, "q") == 0) {
        return false;
    }
    if (strcmp(cmd, "info") == 0) {
        cmd_info(d, words[1], words[2]);
        return true;
    }
    if (strcmp(cmd, "help") == 0) {
        fprintf(d->out,
                "break SYM|0xADDR, delete N, continue, step [N], regs, print REG,\n"
                "x SYM|0xADDR [N], backtrace, info breakpoints|registers|symbol, kill, quit\n");
        return true;
    }
    if (!need_process(d)) {
        return true;
    }
    if (strcmp(cmd, "break") == 0 || strcmp(cmd, "b") == 0) {
        cmd_break(d, words[1]);
    } else if (strcmp(cmd, "delete") == 0 || strcmp(cmd, "d") == 0) {
        int id = words[1] ? atoi(words[1]) : 0;
        if (bp_remove(&d->bps, &d->proc, id) == 0) {
            fprintf(d->out, "Deleted breakpoint %d\n", id);
        } else {
            fprintf(d->out, "No breakpoint %d\n", id);
        }
    } else if (strcmp(cmd, "continue") == 0 || strcmp(cmd, "c") == 0) {
        cmd_continue(d);
    } else if (strcmp(cmd, "step") == 0 || strcmp(cmd, "stepi") == 0 || strcmp(cmd, "si") == 0) {
        cmd_step(d, words[1] ? atoi(words[1]) : 1);
    } else if (strcmp(cmd, "regs") == 0) {
        cmd_regs(d);
    } else if (strcmp(cmd, "print") == 0 || strcmp(cmd, "p") == 0) {
        cmd_print(d, words[1]);
    } else if (strcmp(cmd, "x") == 0) {
        cmd_examine(d, words[1], words[2]);
    } else if (strcmp(cmd, "backtrace") == 0 || strcmp(cmd, "bt") == 0) {
        cmd_backtrace(d);
    } else if (strcmp(cmd, "kill") == 0) {
        process_kill(&d->proc);
        d->running = false;
        fprintf(d->out, "Killed\n");
    } else {
        fprintf(d->out, "Unknown command '%s' (try help)\n", cmd);
    }
    return true;
}
