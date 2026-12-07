/* Unit tests for src/process.c and src/breakpoint.c: a real traced child. */
#include "breakpoint.h"
#include "check.h"
#include "elf_symbols.h"
#include "process.h"

#include <signal.h>
#include <stdio.h>
#include <string.h>

#define DEBUGGEE "build/target"

static symtab_t g_syms;

static uint64_t addr_of(const process_t *p, const char *name)
{
    const symbol_t *s = symtab_find(&g_syms, name);
    CHECK(s != NULL);
    return s->addr + (g_syms.pie ? p->base : 0);
}

int main(void)
{
    char err[256];
    CHECK(symtab_load(&g_syms, DEBUGGEE, err, sizeof(err)) == 0);
    char *argv[] = {DEBUGGEE, NULL};
    process_t p;
    CHECK(process_launch(&p, DEBUGGEE, argv) == 0);
    CHECK(p.state == PROC_STOPPED && p.status == SIGTRAP);
    CHECK(!g_syms.pie || p.base != 0);

    /* Setting a breakpoint writes 0xCC over the first byte, and only it. */
    uint64_t add = addr_of(&p, "add");
    uint64_t before;
    CHECK(process_read_word(&p, add, &before) == 0);
    bp_table_t bps;
    bp_init(&bps);
    breakpoint_t *bp = bp_add(&bps, &p, add);
    CHECK(bp != NULL && bp->id == 1 && bp->saved == (before & 0xff));
    uint64_t patched;
    CHECK(process_read_word(&p, add, &patched) == 0);
    CHECK((patched & 0xff) == INT3 && (patched >> 8) == (before >> 8));
    CHECK(bp_add(&bps, &p, add) == NULL); /* no duplicates */

    /* Running hits it: rip is put back on the breakpoint's address, and the
     * arguments are in rdi and rsi, as the calling convention says. */
    CHECK(process_continue(&p, 0) == 0);
    CHECK(bp_hit(&bps, &p) == bp && bp->hits == 1);
    struct user_regs_struct regs;
    CHECK(process_get_regs(&p, &regs) == 0);
    CHECK(regs.rip == add && regs.rdi == 2 && regs.rsi == 3);

    /* Stepping over executes the real first instruction and re-arms. */
    CHECK(bp_step_over(&bps, &p) == 0);
    CHECK(process_get_regs(&p, &regs) == 0 && regs.rip > add);
    CHECK(process_read_word(&p, add, &patched) == 0 && (patched & 0xff) == INT3);

    /* fact recurses: its breakpoint is hit once per call, five times. */
    breakpoint_t *fb = bp_add(&bps, &p, addr_of(&p, "fact"));
    CHECK(fb != NULL && fb->id == 2);
    for (int n = 5; n >= 1; n--) {
        CHECK(bp_step_over(&bps, &p) == 0);
        CHECK(process_continue(&p, 0) == 0);
        CHECK(bp_hit(&bps, &p) == fb);
        CHECK(process_get_regs(&p, &regs) == 0 && regs.rdi == (unsigned long long)n);
    }
    CHECK(fb->hits == 5);

    /* Removing restores the original byte; then it runs to the end. */
    CHECK(bp_remove(&bps, &p, 2) == 0 && bp_remove(&bps, &p, 2) == -1);
    CHECK(bp_step_over(&bps, &p) == 0);
    CHECK(process_continue(&p, 0) == 0);
    CHECK(p.state == PROC_EXITED && p.status == 7);

    /* A program that does not exist cannot be launched. */
    char *bad[] = {"/nonexistent/program", NULL};
    process_t q;
    CHECK(process_launch(&q, "/nonexistent/program", bad) == -1);

    symtab_free(&g_syms);
    printf("breakpoint tests passed\n");
    return 0;
}
