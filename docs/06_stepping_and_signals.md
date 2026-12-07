# Chapter 06: Stepping and Signals

## One instruction at a time

```c
int process_step(process_t *p)
{
    if (ptrace(PTRACE_SINGLESTEP, p->pid, NULL, NULL) < 0) {
        return -1;
    }
    return wait_for(p);
}
```

`PTRACE_SINGLESTEP` resumes the program for exactly one instruction. The kernel sets the processor's **trap flag** (bit 8 of `eflags`), which makes the CPU raise a debug exception after the next instruction completes; the kernel turns it into a `SIGTRAP` stop.

The `step` command uses it, with one complication: stepping from a breakpoint must execute the real instruction under the `0xCC`, which is exactly what `bp_step_over` does (chapter 4):

```c
        if (bp_at(&d->bps, regs.rip)) {
            /* Stepping off a breakpoint: bp_step_over executes the real
             * instruction, which is the step. */
            if (bp_step_over(&d->bps, &d->proc) != 0) {
                fprintf(d->out, "Cannot step\n");
                return;
            }
        } else if (process_step(&d->proc) != 0) {
```

After each step `mdb` prints where it stopped, as an address followed by a function and offset, such as `in fact+12`. Without source line information, stepping is per machine instruction; a source-level `next` would step until the line number changes (chapter 8).

## Why the program stopped

After `continue`, the program can stop for several reasons, and `report_stop` sorts them out:

```c
static void report_stop(debugger_t *d)
{
    char where[128];
    process_t *p = &d->proc;
    if (p->state == PROC_EXITED) {
        fprintf(d->out, "Program exited with status %d\n", p->status);
        d->running = false;
        return;
    }
    if (p->state == PROC_KILLED) {
        fprintf(d->out, "Program terminated by signal %s\n", signal_name(p->status));
        d->running = false;
        return;
    }
    breakpoint_t *bp = bp_hit(&d->bps, p);
    ...
}
```

- It **exited**, or was **killed** by a signal: report it; there is no process any more.
- It stopped with `SIGTRAP` at one of our breakpoints: report the breakpoint.
- It stopped with **any other signal**: the program's own business, such as a segmentation fault.

## Signals belong to the program

A traced process stops whenever a signal is about to be delivered to it, and the signal is **not** delivered until the tracer says so. That is how gdb can show you a crash before the program dies of it:

```text
continue
add: 5
Program received signal SIGSEGV (Segmentation fault) in main+N at 0x...
```

(with the real offset and address of the faulting store).

If the debugger then resumed with `PTRACE_CONT` and signal 0, the signal would be thrown away. For a `SIGSEGV` the faulting instruction would simply run again and fault again, forever. For other signals the program would silently miss them: a `SIGTERM` it should have handled, a `SIGCHLD` its child sent. So `mdb` remembers the signal and passes it on with the next continue:

```c
    /* Any other signal is the program's own (a crash, an abort). Remember
     * it, so continuing delivers it, as it would without a debugger. */
    if (p->status != SIGTRAP) {
        d->pending_signal = p->status;
    }
```

```c
    if (d->proc.state == PROC_STOPPED) {
        int sig = d->pending_signal;
        d->pending_signal = 0;
        fflush(d->out); /* our output before the program's */
        if (process_continue(&d->proc, sig) != 0) {
```

Continuing after the `SIGSEGV` above delivers it, the program dies as it would have without a debugger, and `mdb` reports `Program terminated by signal SIGSEGV`. The integration test runs exactly this sequence.

`SIGTRAP` itself is not passed on: it is the debugger's signal, raised by its own breakpoints and steps. (A program that raises `SIGTRAP` on purpose would lose it; gdb distinguishes the two cases with `PTRACE_GETSIGINFO`.)

## Keeping output in order

The program writes to the same terminal as the debugger. `mdb` flushes its own output before every resume, and the test program makes its standard output unbuffered, so the lines appear in the order things happened: `add: 5` before the breakpoint report that follows it.
