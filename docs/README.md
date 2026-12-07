# debugger-c Documentation

This guide builds `mdb`, a small debugger for x86-64 Linux: breakpoints, single stepping, registers and memory, symbols from the ELF file, and backtraces. Read the chapters in order; each one explains one part of the code and names the file it lives in.

## Part 1: Controlling a Program

1. [What a Debugger Does](./01_what_a_debugger_does.md): the commands, the pieces, and the limits.
2. [Starting a Program under ptrace](./02_starting_under_ptrace.md): fork, `PTRACE_TRACEME`, exec, and waiting (`src/process.c`).
3. [Memory and Registers](./03_memory_and_registers.md): `PEEKDATA`, `GETREGS`, and the calling convention (`src/process.c`).

## Part 2: Stopping It

4. [Breakpoints](./04_breakpoints.md): `int3`, moving `rip` back, and stepping over (`src/breakpoint.c`).
5. [Symbols from the ELF File](./05_symbols_from_elf.md): the symbol table, and load addresses of position-independent executables (`src/elf_symbols.c`).
6. [Stepping and Signals](./06_stepping_and_signals.md): single steps, why a program stopped, and passing signals on (`src/debugger.c`).

## Part 3: Understanding Where It Is

7. [Walking the Stack](./07_walking_the_stack.md): frame pointers, the prologue, and `endbr64` (`src/debugger.c`).
8. [Testing and Next Steps](./08_testing_and_next_steps.md): a real traced child in the tests; source lines, variables, watchpoints (`tests/`).
