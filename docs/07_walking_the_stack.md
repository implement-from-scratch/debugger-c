# Chapter 07: Walking the Stack

`backtrace` answers "how did we get here?": the current function, the function that called it, and so on up to `main`. The processor keeps no list of calls. The debugger reconstructs it from the stack, using the convention that each function saves its caller's **frame pointer**.

## Frames linked through rbp

A function compiled with frame pointers begins with a fixed **prologue**:

```text
fact:
    endbr64                 (4 bytes; present when compiled with CET, Ubuntu's default)
    push %rbp               save the caller's frame pointer
    mov  %rsp,%rbp          this function's frame starts here
    ...
```

`call` pushed the return address just before, so once the prologue has run, the stack looks like this:

```text
high addresses
| ...                      |
| return address into main |  <- rbp + 8
| main's saved rbp         |  <- rbp       (this frame's rbp points here)
| fact's locals            |
| ...                      |  <- rsp
low addresses
```

`[rbp + 8]` is where this function will return to, which identifies the caller, and `[rbp]` is the caller's own `rbp`, which leads to the caller's frame. The frames form a linked list through memory, and walking it is a loop:

```c
    for (int i = 1; ok && i < 64; i++) {
        debugger_describe(d, ret, where, sizeof(where));
        fprintf(d->out, "#%d  0x%016llx in %s\n", i, (unsigned long long)ret, where);
        const symbol_t *caller = function_at(d, ret);
        /* Stop at main: what calls it is the C library's startup code. */
        if (caller == NULL || strcmp(caller->name, "main") == 0 || fp == 0) {
            break;
        }
        uint64_t next_fp = 0;
        ok = process_read_word(&d->proc, fp + 8, &ret) == 0 &&
             process_read_word(&d->proc, fp, &next_fp) == 0;
        fp = next_fp;
    }
```

Each return address names a function via the symbol table; `main+132` means "132 bytes into `main`", just after the `call` that is still waiting to return.

The walk stops at `main`. Above it is the C library's startup code, which the program's symbol table does not cover and which is usually built without frame pointers.

## Stopped in the prologue

A breakpoint on a function stops on its **first** instruction, before the prologue has built the frame. At that moment `rbp` still belongs to the caller, and following it would skip a frame. The return address is instead where `call` left it, at the top of the stack:

```c
        uint64_t skip = (first & 0xffffffff) == 0xfa1e0ff3 ? 4 : 0; /* endbr64 */
        if (pc - start <= skip) {
            ok = process_read_word(&d->proc, regs.rsp, &ret) == 0; /* nothing pushed yet */
        } else if (pc - start == skip + 1) {
            ok = process_read_word(&d->proc, regs.rsp + 8, &ret) == 0; /* rbp pushed */
        } else {
            ok = process_read_word(&d->proc, fp + 8, &ret) == 0 &&
                 process_read_word(&d->proc, fp, &fp) == 0;
        }
```

- Before `push %rbp` (at the start, or after `endbr64`): the return address is `[rsp]`, and `rbp` is already the caller's frame pointer.
- After `push %rbp` but before `mov %rsp,%rbp`: the return address is `[rsp + 8]`.
- Anywhere else in the body: the normal case.

`endbr64` is recognized by its four bytes (`f3 0f 1e fa`, read as the little-endian word `0xfa1e0ff3`). It is a marker for Intel's Control-flow Enforcement Technology, and Ubuntu's compilers emit it by default, so without this check every backtrace taken at a breakpoint would be wrong.

The integration test takes backtraces both at a function's first instruction and several steps into its body, and from inside five nested calls of `fact`.

## When there are no frame pointers

Optimizing compilers omit the frame pointer by default (`-fomit-frame-pointer` is part of `-O1` and up) and use `rbp` as an ordinary register. Then `[rbp]` is meaningless and this walk breaks. That is why the test program is built with `-fno-omit-frame-pointer`.

Real debuggers do not rely on frame pointers. The compiler records, for every instruction address, how to find the return address and the caller's registers from the current ones: the **call frame information** in the `.eh_frame` section (the same tables C++ exceptions use to unwind). Interpreting those tables is the robust way to unwind, and it is what gdb, lldb, and `perf` do. Several distributions (Fedora, Ubuntu 24.04) have recently turned frame pointers back on by default because they make profiling so much cheaper.
