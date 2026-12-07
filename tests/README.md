# Tests

- `debuggee/target.c`: the program the tests debug, built by the Makefile as
  `build/target` with `-O0 -g -fno-omit-frame-pointer` (never sanitized).
- `test_*.c`: unit tests, each a standalone program linked against everything
  in `src/` except `main.c`. They use `CHECK` from `check.h`.
  - `test_elf.c`: the target's symbols, sorting, and address lookup.
  - `test_breakpoint.c`: a real traced child: patching, hits, registers,
    stepping over, five recursive hits, removal, exit status.
- `integration.sh` and `integration.py`: scripted `mdb` sessions, checked by
  pattern (never by exact address). The shell script takes the program path
  and, optionally, a command to run it under.

```bash
make test                     # all unit tests
make test-one T=breakpoint    # only tests/test_breakpoint.c
make integration-test         # tests/integration.sh
```
