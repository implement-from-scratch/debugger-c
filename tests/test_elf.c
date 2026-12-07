/* Unit tests for src/elf_symbols.c, on the program the tests debug. */
#include "check.h"
#include "elf_symbols.h"

#include <stdio.h>
#include <string.h>

#define DEBUGGEE "build/target"

int main(void)
{
    symtab_t t;
    char err[256];
    CHECK(symtab_load(&t, DEBUGGEE, err, sizeof(err)) == 0);
    CHECK(t.count > 3);

    const symbol_t *fact = symtab_find(&t, "fact");
    const symbol_t *add = symtab_find(&t, "add");
    const symbol_t *main_fn = symtab_find(&t, "main");
    const symbol_t *counter = symtab_find(&t, "counter");
    CHECK(fact && add && main_fn && counter);
    CHECK(fact->is_function && add->is_function && !counter->is_function);
    CHECK(fact->size > 0 && counter->size == sizeof(int));
    CHECK(symtab_find(&t, "no_such_symbol") == NULL);

    /* Sorted by address, and lookup finds the symbol containing an address. */
    for (size_t i = 1; i < t.count; i++) {
        CHECK(t.syms[i - 1].addr <= t.syms[i].addr);
    }
    CHECK(symtab_lookup(&t, fact->addr) == fact);
    CHECK(symtab_lookup(&t, fact->addr + fact->size - 1) == fact);
    CHECK(symtab_lookup(&t, add->addr + 1) == add);

    /* Not ELF, or missing. */
    symtab_t text;
    CHECK(symtab_load(&text, "tests/check.h", err, sizeof(err)) == -1);
    CHECK(strstr(err, "not a 64-bit ELF file") != NULL);
    symtab_t missing;
    CHECK(symtab_load(&missing, "/nonexistent", err, sizeof(err)) == -1);
    CHECK(strstr(err, "cannot open") != NULL);

    symtab_t again;
    CHECK(symtab_load(&again, DEBUGGEE, err, sizeof(err)) == 0);
    symtab_free(&again);
    printf("elf tests passed (%s)\n", t.pie ? "position-independent" : "fixed address");
    symtab_free(&t);
    return 0;
}
