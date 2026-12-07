#include "process.h"

#include <errno.h>
#include <limits.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/personality.h>
#include <sys/ptrace.h>
#include <sys/wait.h>
#include <unistd.h>

/* Waits for the next change in the program's state and records it. */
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

int process_load_base(pid_t pid, const char *path, uint64_t *base)
{
    char resolved[PATH_MAX];
    if (realpath(path, resolved) == NULL) {
        return -1;
    }
    char maps[64];
    snprintf(maps, sizeof(maps), "/proc/%d/maps", (int)pid);
    FILE *f = fopen(maps, "r");
    if (f == NULL) {
        return -1;
    }
    /* Each line: start-end perms offset dev inode path. The executable's
     * first mapping (file offset 0) starts at its load base. */
    char line[PATH_MAX + 128];
    int result = -1;
    while (fgets(line, sizeof(line), f)) {
        unsigned long long start;
        unsigned long long offset;
        char file[PATH_MAX];
        file[0] = '\0';
        if (sscanf(line, "%llx-%*x %*s %llx %*s %*s %4095s", &start, &offset, file) == 3 &&
            offset == 0 && strcmp(file, resolved) == 0) {
            *base = start;
            result = 0;
            break;
        }
    }
    fclose(f);
    return result;
}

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
    /* If the debugger dies, take the program with it. */
    ptrace(PTRACE_SETOPTIONS, pid, NULL, (void *)(long)PTRACE_O_EXITKILL);
    p->base = 0;
    process_load_base(pid, path, &p->base);
    return 0;
}

int process_continue(process_t *p, int sig)
{
    if (ptrace(PTRACE_CONT, p->pid, NULL, (void *)(long)sig) < 0) {
        return -1;
    }
    return wait_for(p);
}

int process_step(process_t *p)
{
    if (ptrace(PTRACE_SINGLESTEP, p->pid, NULL, NULL) < 0) {
        return -1;
    }
    return wait_for(p);
}

void process_kill(process_t *p)
{
    if (p->pid > 0 && p->state == PROC_STOPPED) {
        kill(p->pid, SIGKILL);
        wait_for(p);
    }
}

int process_get_regs(process_t *p, struct user_regs_struct *regs)
{
    return ptrace(PTRACE_GETREGS, p->pid, NULL, regs) < 0 ? -1 : 0;
}

int process_set_regs(process_t *p, const struct user_regs_struct *regs)
{
    return ptrace(PTRACE_SETREGS, p->pid, NULL, (void *)regs) < 0 ? -1 : 0;
}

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

int process_write_word(process_t *p, uint64_t addr, uint64_t value)
{
    return ptrace(PTRACE_POKEDATA, p->pid, (void *)addr, (void *)value) < 0 ? -1 : 0;
}
