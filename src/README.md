# Source Code

`main.c` holds `main`; every other file here is linked into the unit tests as well.

| File | What it does |
| :--- | :--- |
| `process.c` | starts a traced program, waits for it, continues and steps it, reads registers and memory, finds its load base |
| `breakpoint.c` | software breakpoints: write `int3`, recognize a hit, step over |
| `elf_symbols.c` | reads the ELF symbol table; name and address lookup |
| `debugger.c` | the commands, stop reports, signal pass-through, backtraces |
| `main.c` | reads commands from standard input |
