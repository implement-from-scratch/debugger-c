# Chapter 01: What a Debugger Does

A debugger can stop a running program at any instruction, look at its registers and memory, change them, and let it go on. None of that is magic: on Linux it is one system call, `ptrace`, plus a few facts about the processor and the executable file format. This guide builds `mdb`, a small debugger for x86-64 Linux, in about 1,200 lines of C.

This session is from the integration test's log in CI, with the commands (`break fact`, `continue`, `print rdi`, `backtrace`, `x add`, `x counter`) interleaved by hand:

```text
$ ./mdb build/target
Started build/target (process 2275), stopped before its first instruction
break fact
Breakpoint 1 at 0x555555555181: fact
continue
add: 5
Breakpoint 1 hit in fact at 0x555555555181
print rdi
rdi = 5 (0x5)
backtrace
#0  0x0000555555555181 in fact
#1  0x0000555555555234 in main+132
x add
0x555555555169: 0xe5894855fa1e0ff3
x counter
0x55555555801c: 0x0000000000000005
```

`add: 5` is the program's own output. The exact addresses depend on the compiler and its version; the names and values do not.

## What it can do

| Command | Effect |
| :--- | :--- |
| `break SYM` or `break 0xADDR` | stop when execution reaches a function or address |
| `delete N` | remove breakpoint N |
| `continue` | run until a breakpoint, a signal, or the end |
| `step [N]` | execute N machine instructions (default 1) |
| `regs`, `print REG` | show all registers, or one |
| `x SYM [N]` | show N 8-byte words of memory at a variable or address |
| `backtrace` | the chain of calls that led here |
| `info breakpoints`, `info symbol ADDR` | list breakpoints; name an address |
| `kill`, `quit` | stop the program; leave |

It reads commands from standard input, so the same program works interactively and from a test script.

## The pieces

```text
+-------------+     +---------------+     +---------------+
| main.c      | --> | debugger.c    | --> | breakpoint.c  |  int3 patching
| read lines  |     | commands,     |     +---------------+
+-------------+     | backtrace     | --> | process.c     |  ptrace, waitpid
                    |               |     +---------------+
                    |               | --> | elf_symbols.c |  names <-> addresses
                    +---------------+     +---------------+
```

| File | Responsibility | Chapter |
| :--- | :--- | :--- |
| `src/process.c` | starting a traced program, waiting for it, registers and memory | 2, 3 |
| `src/breakpoint.c` | software breakpoints | 4 |
| `src/elf_symbols.c` | reading function and variable names from the executable | 5 |
| `src/debugger.c` | commands, stepping, signals, backtraces | 6, 7 |
| `tests/debuggee/target.c` | the small program the tests debug | 8 |

## Limits

`mdb` works at the machine level: it knows function names but not source lines or variable types, which live in the DWARF debug information that chapter 8 describes. It supports x86-64 only, because breakpoints, registers, and stack frames are all specific to a processor. It debugs programs it starts, not running ones; attaching is a small step from here (chapter 8).
