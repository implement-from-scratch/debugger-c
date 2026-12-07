/* The program the tests debug. Built with -O0 and frame pointers, so every
 * function has a real frame and the backtrace can walk it. */
#include <stdio.h>

int counter = 0;

int add(int a, int b)
{
    return a + b;
}

int fact(int n)
{
    if (n <= 1) {
        return 1;
    }
    return n * fact(n - 1);
}

int main(int argc, char *argv[])
{
    (void)argv;
    setvbuf(stdout, NULL, _IONBF, 0); /* output in order with the debugger's */
    counter = add(2, 3);
    printf("add: %d\n", counter);
    if (argc > 1) {
        volatile int *nowhere = NULL;
        /* Crash on purpose: the tests check how mdb reports a signal. */
        // cppcheck-suppress nullPointer
        *nowhere = 1;
    }
    printf("fact: %d\n", fact(5));
    return 7;
}
