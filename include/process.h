#ifndef PROCESS_H
#define PROCESS_H

#include <stdbool.h>
#include <stdint.h>
#include <sys/types.h>
#include <sys/user.h>

/*
 * A program running under ptrace. The debugger is its tracer: whenever the
 * program stops (a breakpoint, a single step, a signal), the kernel tells
 * the debugger through waitpid, and while it is stopped the debugger can
 * read and write its memory and registers.
 */

typedef enum {
    PROC_STOPPED, /* stopped with a signal (SIGTRAP for breakpoints and steps) */
    PROC_EXITED,  /* exited; status holds the exit code */
    PROC_KILLED   /* killed by a signal; status holds it */
} proc_state_t;

typedef struct {
    pid_t pid;
    proc_state_t state;
    int status;    /* stop signal, exit code, or killing signal */
    uint64_t base; /* where the executable is loaded (PIE), else 0 */
} process_t;

/* Starts path with argv, stopped before its first instruction. Address
 * space randomization is turned off for it, so addresses are the same from
 * run to run. Returns 0 or -1. */
int process_launch(process_t *p, const char *path, char *const argv[]);

/* Resumes until the next stop; sig (0 for none) is delivered on resume. */
int process_continue(process_t *p, int sig);

/* Executes exactly one instruction. */
int process_step(process_t *p);

/* Kills the program and waits for it. */
void process_kill(process_t *p);

int process_get_regs(process_t *p, struct user_regs_struct *regs);
int process_set_regs(process_t *p, const struct user_regs_struct *regs);

/* Reads or writes one 8-byte word of the program's memory. */
int process_read_word(process_t *p, uint64_t addr, uint64_t *out);
int process_write_word(process_t *p, uint64_t addr, uint64_t value);

/* Where the program's executable starts in its address space, from
 * /proc/PID/maps. Returns 0 or -1. */
int process_load_base(pid_t pid, const char *path, uint64_t *base);

#endif /* PROCESS_H */
