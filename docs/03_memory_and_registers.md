# Chapter 03: Memory and Registers

While the program is stopped, the debugger can read and change anything in it. `ptrace` offers two kinds of access: words of memory, and the whole set of registers at once.

## Memory, a word at a time

```c
int process_read_word(process_t *p, uint64_t addr, uint64_t *out)
{
    /* PEEKDATA returns the word itself, so -1 is a valid value: errno is
     * the only way to tell a failure from a word of all ones. */
    errno = 0;
    long word = ptrace(PTRACE_PEEKDATA, p->pid, (void *)addr, NULL);
    if (word == -1 && errno != 0) {
        return -1;
    }
    *out = (uint64_t)word;
    return 0;
}
```

`PTRACE_PEEKDATA` reads the 8-byte word at an address in the tracee and returns it as the result of the call. That interface has a trap: `-1` is both the error return and a perfectly valid word (`0xffffffffffffffff`). The only way to tell them apart is to clear `errno` before the call and check it after.

`PTRACE_POKEDATA` writes a word. Changing one byte therefore means reading the word that holds it, changing the byte, and writing the word back, which is exactly what breakpoints do (chapter 4).

One system call per word is slow for large reads. Real debuggers use `process_vm_readv`, or read `/proc/PID/mem` like a file, to copy many bytes at once. For the few words `mdb` reads, `PEEKDATA` is enough and shows the mechanism plainly.

The `x` command uses it to show memory at a variable:

```text
x counter
0x55555555801c: 0x0000000000000005
```

`counter` is an `int`, so only the low four bytes (on little-endian x86, the last eight hex digits) are the variable; the rest is whatever follows it in memory.

## Registers, all at once

```c
int process_get_regs(process_t *p, struct user_regs_struct *regs)
{
    return ptrace(PTRACE_GETREGS, p->pid, NULL, regs) < 0 ? -1 : 0;
}
```

`PTRACE_GETREGS` fills a `struct user_regs_struct` (from `<sys/user.h>`) with every general-purpose register: `rip` (the instruction pointer), `rsp` (the stack pointer), `rbp` (the frame pointer), `rax` through `r15`, and the flags. `PTRACE_SETREGS` writes them back; breakpoints use it to move `rip`.

`mdb` names the registers with a table of offsets into that structure, so printing one by name needs no long `switch`:

```c
#define REG(r) {#r, offsetof(struct user_regs_struct, r)}
static const reg_name_t REGS[] = {
    REG(rip),
    REG(rsp),
    REG(rbp),
    ...
    REG(r15),
    REG(eflags),
};
```

`#r` turns the macro argument into a string, so `REG(rip)` becomes `{"rip", offsetof(struct user_regs_struct, rip)}`.

## Reading function arguments from registers

Registers are more useful than they look, because the **calling convention** says where everything is. On x86-64 Linux (the System V ABI), the first six integer arguments of a function are passed in `rdi`, `rsi`, `rdx`, `rcx`, `r8`, and `r9`, and the return value comes back in `rax`. So at a breakpoint on the first instruction of `add(2, 3)`:

```text
print rdi
rdi = 2 (0x2)
print rsi
rsi = 3 (0x3)
```

The unit test checks exactly this, and checks `rdi` at each recursive call of `fact` counting down from 5 to 1. This is how a debugger without type information can still show arguments: it knows the convention.
