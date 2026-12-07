#include "elf_symbols.h"

#include <elf.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <unistd.h>

static int by_addr(const void *a, const void *b)
{
    const symbol_t *x = a;
    const symbol_t *y = b;
    return x->addr < y->addr ? -1 : x->addr > y->addr ? 1 : 0;
}

/*
 * An ELF file starts with a header that says where the section headers
 * are. One section, .symtab (type SHT_SYMTAB), is an array of Elf64_Sym;
 * each names its symbol by an offset into another section, the string
 * table, whose index is in the symbol table's sh_link field.
 */
int symtab_load(symtab_t *t, const char *path, char *err, size_t errlen)
{
    memset(t, 0, sizeof(*t));
    int fd = open(path, O_RDONLY);
    if (fd < 0) {
        snprintf(err, errlen, "cannot open %s", path);
        return -1;
    }
    struct stat st;
    if (fstat(fd, &st) != 0 || (size_t)st.st_size < sizeof(Elf64_Ehdr)) {
        close(fd);
        snprintf(err, errlen, "%s is too small to be an ELF file", path);
        return -1;
    }
    size_t size = (size_t)st.st_size;
    /* Map the whole file read-only: the parsing below is then plain
     * pointer arithmetic over its bytes. */
    const uint8_t *file = mmap(NULL, size, PROT_READ, MAP_PRIVATE, fd, 0);
    close(fd);
    if (file == MAP_FAILED) {
        snprintf(err, errlen, "cannot map %s", path);
        return -1;
    }

    const Elf64_Ehdr *eh = (const Elf64_Ehdr *)file;
    if (memcmp(eh->e_ident, ELFMAG, SELFMAG) != 0 || eh->e_ident[EI_CLASS] != ELFCLASS64) {
        munmap((void *)file, size);
        snprintf(err, errlen, "%s is not a 64-bit ELF file", path);
        return -1;
    }
    if (eh->e_shoff == 0 || eh->e_shentsize != sizeof(Elf64_Shdr) ||
        eh->e_shoff + (uint64_t)eh->e_shnum * sizeof(Elf64_Shdr) > size) {
        munmap((void *)file, size);
        snprintf(err, errlen, "%s has no usable section headers", path);
        return -1;
    }
    t->pie = eh->e_type == ET_DYN;
    const Elf64_Shdr *sections = (const Elf64_Shdr *)(file + eh->e_shoff);

    int result = -1;
    snprintf(err, errlen, "%s has no symbol table (was it stripped?)", path);
    for (int i = 0; i < eh->e_shnum; i++) {
        const Elf64_Shdr *sh = &sections[i];
        if (sh->sh_type != SHT_SYMTAB || sh->sh_link >= eh->e_shnum ||
            sh->sh_offset + sh->sh_size > size) {
            continue;
        }
        const Elf64_Shdr *strsh = &sections[sh->sh_link];
        if (strsh->sh_offset + strsh->sh_size > size) {
            continue;
        }
        const Elf64_Sym *syms = (const Elf64_Sym *)(file + sh->sh_offset);
        const char *strings = (const char *)(file + strsh->sh_offset);
        size_t n = sh->sh_size / sizeof(Elf64_Sym);
        t->syms = calloc(n ? n : 1, sizeof(symbol_t));
        if (t->syms == NULL) {
            break;
        }
        for (size_t k = 0; k < n; k++) {
            int type = ELF64_ST_TYPE(syms[k].st_info);
            /* Only things with an address in this file: functions and
             * variables that are defined here (section index not UNDEF). */
            if ((type != STT_FUNC && type != STT_OBJECT) || syms[k].st_shndx == SHN_UNDEF ||
                syms[k].st_value == 0 || syms[k].st_name >= strsh->sh_size) {
                continue;
            }
            const char *name = strings + syms[k].st_name;
            if (name[0] == '\0') {
                continue;
            }
            symbol_t *s = &t->syms[t->count++];
            s->name = strdup(name);
            s->addr = syms[k].st_value;
            s->size = syms[k].st_size;
            s->is_function = type == STT_FUNC;
        }
        qsort(t->syms, t->count, sizeof(symbol_t), by_addr);
        result = 0;
        break;
    }
    munmap((void *)file, size);
    return result;
}

void symtab_free(symtab_t *t)
{
    for (size_t i = 0; i < t->count; i++) {
        free(t->syms[i].name);
    }
    free(t->syms);
    memset(t, 0, sizeof(*t));
}

const symbol_t *symtab_find(const symtab_t *t, const char *name)
{
    for (size_t i = 0; i < t->count; i++) {
        if (strcmp(t->syms[i].name, name) == 0) {
            return &t->syms[i];
        }
    }
    return NULL;
}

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
    for (size_t i = lo; i-- > 0;) {
        const symbol_t *s = &t->syms[i];
        if (addr < s->addr + (s->size ? s->size : 1)) {
            return s;
        }
        if (s->addr + 4096 < addr) {
            break; /* far below: no symbol covers addr */
        }
    }
    return NULL;
}
