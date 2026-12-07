# Debugger in C

`mdb`, a small debugger for x86-64 Linux built from scratch on `ptrace`: it starts a program stopped before its first instruction, sets breakpoints by patching in `int3`, single-steps, shows registers and memory, names addresses from the ELF symbol table (including position-independent executables), walks the stack through frame pointers, and reports signals and exit status. It is an educational implementation, not meant for production use.

```text
$ ./mdb build/target
break fact
continue
Breakpoint 1 hit in fact at 0x555555555181
backtrace
#0  0x0000555555555181 in fact
#1  0x0000555555555234 in main+132
```

## Architecture Overview

```text
+-------------+     +---------------+     +---------------+
| main.c      | --> | debugger.c    | --> | breakpoint.c  |  int3 patching
| read lines  |     | commands,     |     +---------------+
+-------------+     | backtrace     | --> | process.c     |  ptrace, waitpid
                    |               |     +---------------+
                    |               | --> | elf_symbols.c |  names <-> addresses
                    +---------------+     +---------------+
```

- **`src/process.c`**: fork, `PTRACE_TRACEME`, exec with randomization off; `waitpid` states; continue and single step; registers (`PTRACE_GETREGS`) and memory (`PTRACE_PEEKDATA`); the load base from `/proc/PID/maps`.
- **`src/breakpoint.c`**: writing `0xCC` over an instruction's first byte, recognizing a hit (`rip - 1`), and stepping over a breakpoint by restoring the byte for one instruction.
- **`src/elf_symbols.c`**: the `.symtab` section of an ELF64 file, sorted by address, looked up by name or by address.
- **`src/debugger.c`**: the commands, stop reports, signal pass-through, and the frame-pointer backtrace.

## Memory Layout

The debugger and the debugged program are separate processes; everything crosses over through `ptrace` while the program is stopped:

```text
mdb (tracer)                                 target (tracee), stopped
+---------------------------+               +------------------------------------+
| symtab_t: name, addr, size|               | 0x555555554000  ELF loaded here    |
|   fact  0x1181  ...       |  + load base  |   ...                              |
|   add   0x1169  ...       | ------------> | 0x555555555169 add:  cc 0f 1e fa   |  <- int3 written
| bp_table_t:               |               |   (saved byte f3 kept in mdb)      |     with POKEDATA
|   #1 0x555555555169  f3   |               | 0x55555555801c counter: 5          |  <- read with PEEKDATA
| user_regs_struct copy:    | <--GETREGS--  | registers: rip rsp rbp rdi ...     |
|   rip rsp rbp rdi rsi ... |               |                                    |
+---------------------------+               | stack (grows down):                |
                                            |   | return into main | <- rbp + 8  |
                                            |   | main's rbp       | <- rbp      |
                                            |   | fact's locals    |             |
                                            +------------------------------------+
```

A breakpoint costs one byte in the tracee and a small record (address, saved byte, hit count) in the debugger. The backtrace follows the chain of saved `rbp` values from frame to frame.

## How it Works

1. **Start**: fork; the child asks to be traced, turns off address randomization, and execs; the exec stops it with `SIGTRAP`; the debugger reads the load base.
2. **Break**: resolve a name through the symbol table plus the load base; save the byte there and write `0xCC`.
3. **Continue**: if on a breakpoint, restore its byte, single-step, re-arm; then `PTRACE_CONT` with any pending signal; `waitpid`.
4. **Stop**: a `SIGTRAP` with a breakpoint at `rip - 1` is a hit (move `rip` back); another signal is remembered for the next continue; exit and death are reported.
5. **Backtrace**: the return address from `rsp` while in a prologue, otherwise from `rbp + 8`, then follow saved `rbp` values to `main`.

## Building and Testing

x86-64 Linux only. Requires a C11 compiler, `make`, and Python 3 for the integration test.

```bash
make build                     # ./mdb
./mdb ./some_program [args]    # commands on standard input; type help
make test                      # unit tests (ELF symbols, breakpoints on a live child)
make test-one T=breakpoint     # one unit test
make integration-test          # scripted mdb sessions against tests/debuggee/target.c
make check                     # format-check, cppcheck, docs-check, unit and integration tests
make sanitize                  # everything under ASan and UBSan
make valgrind                  # everything under valgrind
make docker-check              # check and sanitize inside the Dockerfile's image
```

Formatting uses clang-format 18.1.8 (`pipx install clang-format==18.1.8`), the version CI pins.

## Documentation

The guide in [docs/](docs/README.md) explains the code chapter by chapter:

1. [What a Debugger Does](docs/01_what_a_debugger_does.md)
2. [Starting a Program under ptrace](docs/02_starting_under_ptrace.md)
3. [Memory and Registers](docs/03_memory_and_registers.md)
4. [Breakpoints](docs/04_breakpoints.md)
5. [Symbols from the ELF File](docs/05_symbols_from_elf.md)
6. [Stepping and Signals](docs/06_stepping_and_signals.md)
7. [Walking the Stack](docs/07_walking_the_stack.md)
8. [Testing and Next Steps](docs/08_testing_and_next_steps.md)

## Limitations

Machine level only: function names, no source lines or variable types (no DWARF). Backtraces need frame pointers. One thread, programs it starts (no attaching), x86-64 only.

## License

MIT. See [LICENSE](LICENSE).
