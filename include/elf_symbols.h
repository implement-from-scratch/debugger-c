#ifndef ELF_SYMBOLS_H
#define ELF_SYMBOLS_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/*
 * Function and variable names from an ELF executable's symbol table, so the
 * debugger can turn "break fact" into an address and an address back into
 * "fact+12". Addresses here are as the file states them; for a
 * position-independent executable they are offsets from wherever the
 * program is loaded.
 */

typedef struct {
    char *name;
    uint64_t addr;
    uint64_t size;
    bool is_function;
} symbol_t;

typedef struct {
    symbol_t *syms; /* sorted by address */
    size_t count;
    bool pie; /* ET_DYN: addresses are relative to the load base */
} symtab_t;

/* Reads the symbol table of an ELF64 file. Returns 0, or -1 with a reason
 * in err. */
int symtab_load(symtab_t *t, const char *path, char *err, size_t errlen);
void symtab_free(symtab_t *t);

/* The symbol with this exact name, or NULL. */
const symbol_t *symtab_find(const symtab_t *t, const char *name);

/* The symbol whose range [addr, addr + size) contains addr, or NULL. */
const symbol_t *symtab_lookup(const symtab_t *t, uint64_t addr);

#endif /* ELF_SYMBOLS_H */
