# Chapter 08: Testing and Next Steps

```bash
make test                 # unit tests: ELF symbols, breakpoints on a live process
make integration-test     # scripted mdb sessions
make sanitize             # all of it under AddressSanitizer and UBSan
make valgrind             # all of it under valgrind
make docker-check         # inside the Dockerfile's image (with SYS_PTRACE)
```

## A program to debug

The tests debug `tests/debuggee/target.c`, a few lines with known behavior: `add(2, 3)` stored in a global, a recursive `fact(5)`, an exit status of 7, and a deliberate crash when given an argument. The Makefile always builds it the same way, regardless of sanitizer settings, because its exact machine code is what the tests step through:

```text
$(CC) -O0 -g -fno-omit-frame-pointer -o build/target tests/debuggee/target.c
```

## Unit tests on a real traced process

`tests/test_breakpoint.c` launches the target under `ptrace` and drives it directly through the library:

- A breakpoint changes exactly one byte to `0xCC` and remembers the original.
- Continuing hits it; `rip` is moved back onto the breakpoint; `rdi` and `rsi` hold 2 and 3.
- Stepping over executes the real instruction and leaves the `0xCC` in place.
- A breakpoint on `fact` is hit five times, with `rdi` counting down from 5 to 1.
- Removing it restores the byte, and the program exits with status 7.

`tests/test_elf.c` loads the target's symbol table and checks names, types, sizes, sorting, and address lookup, and that a non-ELF file and a missing file are refused.

## Scripted sessions

`tests/integration.py` runs `mdb` with commands on standard input and checks its output by pattern, never by exact address, since addresses change with the compiler: breaking by name, arguments in registers, backtraces at a function's entry, deep in its body, and five calls deep, stepping, deleting breakpoints, reading a variable, every register, a crash reported and then delivered, and error messages.

Running all of this under AddressSanitizer and valgrind checks the debugger's own memory use while it is tracing another process.

## Next steps

**Source lines.** Parse `.debug_line` from the DWARF information: it is a compact program that, when run, produces a table from addresses to file and line. Then `break target.c:15` becomes an address, every stop can print the source line, and a source-level `next` steps instructions until the line changes (stepping over `call` instructions by setting a temporary breakpoint at the return address).

**Variables.** `.debug_info` describes every function's parameters and locals: name, type, and location (often "at `rbp` minus 20"). With it, `print n` can read the right bytes and format them as an `int`.

**Watchpoints.** Set an address in debug register `DR0` and enable it in `DR7` (with `PTRACE_POKEUSER` into the `u_debugreg` array of `struct user`). The processor then traps on any write to that address, with no code changed: "stop when `counter` changes".

**Attaching.** `PTRACE_ATTACH` (or `PTRACE_SEIZE`) makes the debugger the tracer of an already running process, as `gdb -p PID` does. Most of `mdb` would work unchanged; the Yama setting from chapter 2 usually has to allow it.

**Threads and other architectures.** Each thread is traced separately (`PTRACE_O_TRACECLONE`), and breakpoint stepping must keep other threads away from a removed breakpoint. On ARM64, the breakpoint instruction is the 4-byte `brk #0`, the program counter is not advanced past it, and arguments are in `x0` to `x7`.

## Reading

- `man 2 ptrace`, which documents every request and many subtle cases.
- Sy Brand, *Building a Debugger* (No Starch Press, 2025), a book-length version of this project in C++.
- The System V ABI for x86-64, for the calling convention and stack layout.
- The DWARF Debugging Standard, version 5 (dwarfstd.org).
