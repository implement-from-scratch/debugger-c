#ifndef DEBUGGER_H
#define DEBUGGER_H

#include "breakpoint.h"
#include "elf_symbols.h"
#include "process.h"

#include <stdbool.h>
#include <stdio.h>

typedef struct {
    process_t proc;
    bool running; /* a process exists and is stopped */
    symtab_t syms;
    bp_table_t bps;
    int pending_signal; /* delivered on the next continue */
    FILE *out;
} debugger_t;

/* Loads path's symbols and starts it, stopped before its first
 * instruction. Returns 0, or -1 after printing why. */
int debugger_start(debugger_t *d, const char *path, char *const argv[], FILE *out);

/* Runs one command line. Returns false when the user asked to quit. */
bool debugger_command(debugger_t *d, char *line);

/* Kills the program if it is still there and frees everything. */
void debugger_stop(debugger_t *d);

/* "fact+12" for an address inside fact, or the address in hex. */
void debugger_describe(const debugger_t *d, uint64_t addr, char *out, size_t len);

/* Turns "fact" or "0x401136" into an address in the running program.
 * Returns 0 or -1. */
int debugger_resolve(const debugger_t *d, const char *spec, uint64_t *addr);

#endif /* DEBUGGER_H */
