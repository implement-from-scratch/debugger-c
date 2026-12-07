# Chapter 02: Starting a Program under ptrace

`ptrace` ("process trace") lets one process, the **tracer**, control another, the **tracee**. While the tracee is stopped, the tracer can read and write its memory and registers; whenever the tracee is about to receive a signal, it stops instead and the tracer is told. gdb, strace, and every Linux debugger are built on it.

## Fork, ask to be traced, exec

```c
int process_launch(process_t *p, const char *path, char *const argv[])
{
    memset(p, 0, sizeof(*p));
    pid_t pid = fork();
    if (pid < 0) {
        return -1;
    }
    if (pid == 0) {
        /* The child: ask to be traced, turn off address randomization (as
         * gdb does), and become the program. The exec stops it with
         * SIGTRAP before its first instruction runs. */
        if (ptrace(PTRACE_TRACEME, 0, NULL, NULL) < 0) {
            _exit(127);
        }
        personality(ADDR_NO_RANDOMIZE);
        execv(path, argv);
        _exit(127); /* exec failed */
    }
    p->pid = pid;
    if (wait_for(p) != 0 || p->state != PROC_STOPPED) {
        return -1; /* the exec failed and the child exited */
    }
    ...
}
```

1. `fork` creates the child.
2. The child calls `ptrace(PTRACE_TRACEME)`: its parent becomes its tracer.
3. The child turns off address space randomization for itself (`personality(ADDR_NO_RANDOMIZE)`), so the program loads at the same addresses every run. A breakpoint address from one run then works in the next, which is why gdb does the same.
4. The child calls `execv`. For a traced process, a successful exec ends with a `SIGTRAP`, so the new program stops before running a single instruction of its own.
5. The parent waits for that stop. Now it can set breakpoints before the program has done anything.

If the exec fails, the child exits with status 127 instead of stopping, and `process_launch` reports failure.

## Waiting

The tracer learns everything through `waitpid`:

```c
static int wait_for(process_t *p)
{
    int st;
    for (;;) {
        if (waitpid(p->pid, &st, 0) < 0) {
            if (errno == EINTR) {
                continue;
            }
            return -1;
        }
        break;
    }
    if (WIFSTOPPED(st)) {
        p->state = PROC_STOPPED;
        p->status = WSTOPSIG(st);
    } else if (WIFEXITED(st)) {
        p->state = PROC_EXITED;
        p->status = WEXITSTATUS(st);
    } else {
        p->state = PROC_KILLED;
        p->status = WTERMSIG(st);
    }
    return 0;
}
```

There are three outcomes: the program **stopped** (with a signal: `SIGTRAP` for breakpoints and steps, anything else for a real signal such as `SIGSEGV`), **exited**, or was **killed** by a signal. Every command that resumes the program ends by calling `wait_for`, so the debugger always knows which state it is in.

## Resuming

```c
int process_continue(process_t *p, int sig)
{
    if (ptrace(PTRACE_CONT, p->pid, NULL, (void *)(long)sig) < 0) {
        return -1;
    }
    return wait_for(p);
}
```

`PTRACE_CONT` lets the program run until its next stop. Its last argument is a signal to deliver as it resumes, or 0 for none; chapter 6 explains why that matters.

## Taking the program with us

```c
    /* If the debugger dies, take the program with it. */
    ptrace(PTRACE_SETOPTIONS, pid, NULL, (void *)(long)PTRACE_O_EXITKILL);
```

Without `PTRACE_O_EXITKILL`, a debugger that crashed would leave its tracee stopped forever, holding whatever resources it had. With it, the kernel kills the tracee when the tracer exits.

## Permissions

A process may trace only its own children, or processes it could send signals to, and many systems restrict even that: Ubuntu's Yama security module (`/proc/sys/kernel/yama/ptrace_scope`) allows only tracing of descendants by default. `mdb` always starts its program as a child, which is allowed. Docker blocks `ptrace` unless the container is given `--cap-add=SYS_PTRACE`, which this repository's `make docker-check` passes.
