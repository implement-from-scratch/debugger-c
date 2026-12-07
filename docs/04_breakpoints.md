# Chapter 04: Breakpoints

A breakpoint stops the program when it reaches a given instruction. x86 processors have a one-byte instruction made for this, `int3` (opcode `0xCC`): executing it raises a trap, and for a traced process the kernel turns that trap into a `SIGTRAP` stop. A **software breakpoint** is that byte, written over the first byte of the target instruction.

```text
before:   add:  f3 0f 1e fa    endbr64
                55             push %rbp
after:    add:  cc 0f 1e fa    int3, then the rest of the original bytes
```

(These are the real first bytes of `add` in the test program, from `x add` in CI: the word `0xe5894855fa1e0ff3`, read from its low byte up.)

## Writing one byte

```c
static int write_byte(process_t *p, uint64_t addr, uint8_t byte, uint8_t *old)
{
    uint64_t word;
    if (process_read_word(p, addr, &word) != 0) {
        return -1;
    }
    if (old) {
        *old = (uint8_t)(word & 0xff);
    }
    word = (word & ~(uint64_t)0xff) | byte;
    return process_write_word(p, addr, word);
}
```

`ptrace` writes whole words, so setting a breakpoint reads the 8 bytes at the address, replaces the lowest one (x86 is little-endian, so the byte at `addr` is the low byte of the word), and writes the word back. The original byte is saved in the breakpoint, to be restored later.

Code pages are mapped read-only, yet `PTRACE_POKEDATA` can write to them: the kernel makes a private copy of the page for the tracee. The program's file on disk is untouched, and other processes running the same program are unaffected.

## Hitting one

When the program executes the `0xCC`, it stops with `SIGTRAP`, and `rip` points one byte **past** the `int3`, because the processor has already moved past it. So after every `SIGTRAP`, the debugger checks whether the byte before `rip` is one of its breakpoints:

```c
breakpoint_t *bp_hit(bp_table_t *t, process_t *p)
{
    if (p->state != PROC_STOPPED || p->status != SIGTRAP) {
        return NULL;
    }
    struct user_regs_struct regs;
    if (process_get_regs(p, &regs) != 0) {
        return NULL;
    }
    breakpoint_t *bp = bp_at(t, regs.rip - 1);
    if (bp == NULL) {
        return NULL; /* a single step, or some other trap */
    }
    /* The int3 has executed; the real instruction at addr has not. */
    regs.rip = bp->addr;
    if (process_set_regs(p, &regs) != 0) {
        return NULL;
    }
    bp->hits++;
    return bp;
}
```

If so, it moves `rip` back onto the breakpoint's address. To the user, the program is stopped **at** the breakpoint, about to execute the instruction there.

## Continuing past one

Now there is a problem: the instruction at that address still starts with `0xCC`. Continuing would hit the same breakpoint again immediately. So before resuming from a breakpoint, the debugger executes the real instruction with the breakpoint briefly removed:

```c
int bp_step_over(bp_table_t *t, process_t *p)
{
    struct user_regs_struct regs;
    if (process_get_regs(p, &regs) != 0) {
        return -1;
    }
    breakpoint_t *bp = bp_at(t, regs.rip);
    if (bp == NULL) {
        return 0; /* not on a breakpoint: nothing to do */
    }
    if (bp_disable(p, bp) != 0 || process_step(p) != 0) {
        return -1;
    }
    /* The program may have exited during that one instruction (an exit
     * system call); then there is nothing to put back. */
    if (p->state != PROC_STOPPED) {
        return 0;
    }
    return bp_enable(p, bp);
}
```

Put the original byte back, single-step one instruction (chapter 6), and write the `0xCC` again. The breakpoint is armed for the next time, for example the next recursive call of `fact`, which the tests hit five times in a row.

This three-step dance is also why multi-threaded debugging is hard: while the breakpoint is removed for one thread's step, another thread could run through that address without stopping. gdb stops all threads for the step, or executes the instruction out of line somewhere else.

## Hardware breakpoints

x86 processors also have four **debug registers** (`DR0` to `DR3`) that can hold addresses to trap on, without changing any code. They are set with `PTRACE_POKEUSER` at offsets into the tracee's `struct user`. They are limited to four, but they can also trap on data access, which is how debuggers implement **watchpoints** ("stop when this variable changes"). That is a natural extension of `mdb` (chapter 8).
