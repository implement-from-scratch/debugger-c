#include "breakpoint.h"

#include <signal.h>
#include <string.h>

void bp_init(bp_table_t *t)
{
    memset(t, 0, sizeof(*t));
    t->next_id = 1;
}

/*
 * ptrace reads and writes whole 8-byte words, so changing one byte means
 * reading the word that holds it, replacing the low byte (x86 is
 * little-endian: the byte at addr is the lowest), and writing it back.
 */
static int write_byte(process_t *p, uint64_t addr, uint8_t byte, uint8_t *old)
{
    uint64_t word;
    if (process_read_word(p, addr, &word) != 0) {
        return -1;
    }
    if (old) {
        *old = (uint8_t)(word & 0xff);
    }
    word = (word & ~(uint64_t)0xff) | byte;
    return process_write_word(p, addr, word);
}

int bp_enable(process_t *p, breakpoint_t *bp)
{
    if (bp->enabled) {
        return 0;
    }
    if (write_byte(p, bp->addr, INT3, &bp->saved) != 0) {
        return -1;
    }
    bp->enabled = true;
    return 0;
}

int bp_disable(process_t *p, breakpoint_t *bp)
{
    if (!bp->enabled) {
        return 0;
    }
    if (write_byte(p, bp->addr, bp->saved, NULL) != 0) {
        return -1;
    }
    bp->enabled = false;
    return 0;
}

breakpoint_t *bp_at(bp_table_t *t, uint64_t addr)
{
    for (int i = 0; i < MAX_BREAKPOINTS; i++) {
        if (t->bps[i].id != 0 && t->bps[i].enabled && t->bps[i].addr == addr) {
            return &t->bps[i];
        }
    }
    return NULL;
}

breakpoint_t *bp_add(bp_table_t *t, process_t *p, uint64_t addr)
{
    breakpoint_t *free_slot = NULL;
    for (int i = 0; i < MAX_BREAKPOINTS; i++) {
        if (t->bps[i].id != 0 && t->bps[i].addr == addr) {
            return NULL; /* already set */
        }
        if (t->bps[i].id == 0 && free_slot == NULL) {
            free_slot = &t->bps[i];
        }
    }
    if (free_slot == NULL) {
        return NULL;
    }
    breakpoint_t bp = {.id = t->next_id, .addr = addr, .saved = 0, .enabled = false, .hits = 0};
    if (bp_enable(p, &bp) != 0) {
        return NULL;
    }
    *free_slot = bp;
    t->next_id++;
    return free_slot;
}

int bp_remove(bp_table_t *t, process_t *p, int id)
{
    for (int i = 0; i < MAX_BREAKPOINTS; i++) {
        if (t->bps[i].id == id) {
            if (bp_disable(p, &t->bps[i]) != 0) {
                return -1;
            }
            memset(&t->bps[i], 0, sizeof(t->bps[i]));
            return 0;
        }
    }
    return -1;
}

breakpoint_t *bp_hit(bp_table_t *t, process_t *p)
{
    if (p->state != PROC_STOPPED || p->status != SIGTRAP) {
        return NULL;
    }
    struct user_regs_struct regs;
    if (process_get_regs(p, &regs) != 0) {
        return NULL;
    }
    breakpoint_t *bp = bp_at(t, regs.rip - 1);
    if (bp == NULL) {
        return NULL; /* a single step, or some other trap */
    }
    /* The int3 has executed; the real instruction at addr has not. */
    regs.rip = bp->addr;
    if (process_set_regs(p, &regs) != 0) {
        return NULL;
    }
    bp->hits++;
    return bp;
}

int bp_step_over(bp_table_t *t, process_t *p)
{
    struct user_regs_struct regs;
    if (process_get_regs(p, &regs) != 0) {
        return -1;
    }
    breakpoint_t *bp = bp_at(t, regs.rip);
    if (bp == NULL) {
        return 0; /* not on a breakpoint: nothing to do */
    }
    if (bp_disable(p, bp) != 0 || process_step(p) != 0) {
        return -1;
    }
    /* The program may have exited during that one instruction (an exit
     * system call); then there is nothing to put back. */
    if (p->state != PROC_STOPPED) {
        return 0;
    }
    return bp_enable(p, bp);
}
