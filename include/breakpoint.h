#ifndef BREAKPOINT_H
#define BREAKPOINT_H

#include "process.h"

#include <stdbool.h>
#include <stdint.h>

/*
 * Software breakpoints. Setting one replaces the first byte of the
 * instruction at its address with 0xCC, the x86 int3 instruction. When the
 * program executes it, the CPU traps, the kernel stops the program with
 * SIGTRAP, and the instruction pointer is one past the 0xCC.
 */

#define MAX_BREAKPOINTS 64
#define INT3 0xCC

typedef struct {
    int id; /* the number shown to the user; 0 = slot unused */
    uint64_t addr;
    uint8_t saved; /* the original byte the 0xCC replaced */
    bool enabled;
    unsigned hits;
} breakpoint_t;

typedef struct {
    breakpoint_t bps[MAX_BREAKPOINTS];
    int next_id;
} bp_table_t;

void bp_init(bp_table_t *t);

/* Adds and enables a breakpoint. Returns it, or NULL if the table is full,
 * one already exists there, or the address cannot be written. */
breakpoint_t *bp_add(bp_table_t *t, process_t *p, uint64_t addr);

/* Removes breakpoint id, restoring the original byte. Returns 0 or -1. */
int bp_remove(bp_table_t *t, process_t *p, int id);

/* The enabled breakpoint at addr, or NULL. */
breakpoint_t *bp_at(bp_table_t *t, uint64_t addr);

/* Writes 0xCC, or puts the original byte back. */
int bp_enable(process_t *p, breakpoint_t *bp);
int bp_disable(process_t *p, breakpoint_t *bp);

/*
 * After a SIGTRAP: if the program just executed one of our int3s, moves
 * the instruction pointer back onto the breakpoint's address (the trap
 * left it one byte past) and returns the breakpoint. Otherwise NULL.
 */
breakpoint_t *bp_hit(bp_table_t *t, process_t *p);

/*
 * If the program is stopped on an enabled breakpoint, executes the real
 * instruction underneath it: put the original byte back, single-step, and
 * put the int3 back. Needed before every continue or step from a
 * breakpoint. Returns 0 or -1.
 */
int bp_step_over(bp_table_t *t, process_t *p);

#endif /* BREAKPOINT_H */
