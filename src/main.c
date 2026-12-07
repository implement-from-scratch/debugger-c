/* mdb: a minimal debugger for x86-64 Linux. Reads commands from standard
 * input, so it can be used interactively or driven by a script. */
#include "debugger.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

static debugger_t g_d;

int main(int argc, char *argv[])
{
#if !defined(__x86_64__)
    fprintf(stderr, "mdb only supports x86-64\n");
    return 2;
#endif
    if (argc < 2) {
        fprintf(stderr, "Usage: %s PROGRAM [ARGS...]   (commands on standard input)\n", argv[0]);
        return 2;
    }
    setvbuf(stdout, NULL, _IOLBF, 0);
    if (debugger_start(&g_d, argv[1], &argv[1], stdout) != 0) {
        return 1;
    }
    bool interactive = isatty(STDIN_FILENO);
    char *line = NULL;
    size_t cap = 0;
    for (;;) {
        if (interactive) {
            fputs("(mdb) ", stdout);
            fflush(stdout);
        }
        ssize_t len = getline(&line, &cap, stdin);
        if (len < 0) {
            break;
        }
        if (len > 0 && line[len - 1] == '\n') {
            line[len - 1] = '\0';
        }
        if (!debugger_command(&g_d, line)) {
            break;
        }
    }
    free(line);
    debugger_stop(&g_d);
    return 0;
}
