# Chapter 05: Symbols from the ELF File

`break fact` needs the address of `fact`, and a backtrace is far more useful as `fact` and `main+132` than as raw hex. Both directions come from the executable's **symbol table**, which the compiler and linker leave in the ELF file unless it is stripped.

## Finding the symbol table

An ELF file starts with a header saying where everything else is:

```text
+-------------+---------------------------+--------------------+
| ELF header  | ... code, data, ...       | section headers    |
| e_shoff ------------------------------->| [0] [1] ... [n]    |
+-------------+---------------------------+--------------------+
                                            .symtab: sh_offset, sh_size, sh_link
                                            .strtab: the names
```

The **section headers** describe each section's type, position, and size. `symtab_load` maps the whole file into memory and walks them looking for the one of type `SHT_SYMTAB`:

```c
    const Elf64_Ehdr *eh = (const Elf64_Ehdr *)file;
    if (memcmp(eh->e_ident, ELFMAG, SELFMAG) != 0 || eh->e_ident[EI_CLASS] != ELFCLASS64) {
        munmap((void *)file, size);
        snprintf(err, errlen, "%s is not a 64-bit ELF file", path);
        return -1;
    }
```

The structures (`Elf64_Ehdr`, `Elf64_Shdr`, `Elf64_Sym`) come from `<elf.h>`, so parsing is pointer arithmetic over the mapped bytes. Every offset is checked against the file size first, because a damaged or hostile file must not make the debugger read outside the mapping.

## Symbols and their names

The symbol table is an array of `Elf64_Sym`. Each symbol has a value (its address), a size, a type, and a name, stored as an offset into a separate string table whose section index is in the symbol table's `sh_link`:

```c
        for (size_t k = 0; k < n; k++) {
            int type = ELF64_ST_TYPE(syms[k].st_info);
            /* Only things with an address in this file: functions and
             * variables that are defined here (section index not UNDEF). */
            if ((type != STT_FUNC && type != STT_OBJECT) || syms[k].st_shndx == SHN_UNDEF ||
                syms[k].st_value == 0 || syms[k].st_name >= strsh->sh_size) {
                continue;
            }
            ...
        }
```

`mdb` keeps functions (`STT_FUNC`) and variables (`STT_OBJECT`) that are defined in this file. Symbols like `printf` appear too, but as undefined references to be resolved from the C library at run time, so they have no address here.

The kept symbols are sorted by address. Name lookup is a linear search (it happens once per command); address lookup is a binary search for the last symbol starting at or below the address, then a check that the address lies within its size:

```c
const symbol_t *symtab_lookup(const symtab_t *t, uint64_t addr)
{
    /* Binary search for the last symbol starting at or below addr. */
    size_t lo = 0;
    size_t hi = t->count;
    while (lo < hi) {
        size_t mid = lo + (hi - lo) / 2;
        if (t->syms[mid].addr <= addr) {
            lo = mid + 1;
        } else {
            hi = mid;
        }
    }
    ...
}
```

## Position-independent executables

Modern Linux distributions build programs as **position-independent executables** (PIE), so the kernel can load them at a random address each run, making exploits harder. In a PIE (ELF type `ET_DYN`), symbol values are offsets from wherever the program ends up, not addresses. The debugger must add the **load base**:

```text
symbol value of fact      0x1181            (from the file)
load base                 0x555555554000    (from /proc/PID/maps)
runtime address of fact   0x555555555181
```

The load base comes from the kernel's map of the process's memory:

```c
    /* Each line: start-end perms offset dev inode path. The executable's
     * first mapping (file offset 0) starts at its load base. */
    char line[PATH_MAX + 128];
    int result = -1;
    while (fgets(line, sizeof(line), f)) {
        unsigned long long start;
        unsigned long long offset;
        char file[PATH_MAX];
        file[0] = '\0';
        if (sscanf(line, "%llx-%*x %*s %llx %*s %*s %4095s", &start, &offset, file) == 3 &&
            offset == 0 && strcmp(file, resolved) == 0) {
            *base = start;
            result = 0;
            break;
        }
    }
```

The kernel maps the executable during `exec`, before the program's first instruction, so the base is already known at the initial stop. With randomization turned off (chapter 2), it is the same every run.

```c
static uint64_t load_bias(const debugger_t *d)
{
    return d->syms.pie ? d->proc.base : 0;
}
```

Every conversion between symbol values and runtime addresses goes through `load_bias`, so the rest of the debugger never thinks about PIE.

## What the symbol table does not have

Function names and sizes are all the symbol table holds. Which source line an address belongs to, the names and types of local variables, and where each variable lives (a register, or an offset from the frame pointer) are in the **DWARF** debug information, separate sections (`.debug_info`, `.debug_line`, ...) produced by `-g`. Reading DWARF is a substantial project on its own; chapter 8 outlines it. A stripped binary (`strip`) has neither, and then `mdb` can only work with raw addresses.
