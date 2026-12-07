"""Integration tests for mdb: scripted sessions against tests/target/target.c.

Addresses depend on the build, so the checks look at names, values, and the
order of events, never at raw addresses.

Usage: python3 tests/integration.py ./mdb build/target [wrapper...]
"""
import re
import subprocess
import sys

MDB, TARGET = sys.argv[1], sys.argv[2]
WRAPPER = sys.argv[3:]
failures = []


def check(name, ok, detail=""):
    print(("ok:   " if ok else "FAIL: ") + name + ("" if ok else f"\n{detail}"))
    if not ok:
        failures.append(name)


def session(commands, args=()):
    p = subprocess.run(WRAPPER + [MDB, TARGET, *args], input="\n".join(commands) + "\n",
                       capture_output=True, text=True, timeout=120)
    return p.returncode, p.stdout


def lines_matching(out, pattern):
    return [l for l in out.splitlines() if re.search(pattern, l)]


# Breaking on a function, reading arguments, and the backtrace.
rc, out = session(["break add", "continue", "print rdi", "print $rsi", "backtrace", "continue"])
check("break by name and stop there",
      re.search(r"^Breakpoint 1 at 0x[0-9a-f]+: add$", out, re.M) and
      re.search(r"^Breakpoint 1 hit in add at 0x[0-9a-f]+$", out, re.M), out)
check("arguments are in rdi and rsi",
      "rdi = 2 (0x2)" in out and "rsi = 3 (0x3)" in out, out)
bt = lines_matching(out, r"^#\d")
check("backtrace from a function's first instruction",
      len(bt) == 2 and bt[0].endswith(" in add") and re.search(r" in main\+\d+$", bt[1]), out)
check("the program runs to the end",
      "add: 5" in out and "fact: 120" in out and "Program exited with status 7" in out and rc == 0,
      out)

# Recursion: the fifth hit of fact has five fact frames above main.
rc, out = session(["break fact"] + ["continue"] * 5 + ["print rdi", "backtrace", "info breakpoints"])
bt = lines_matching(out, r"^#\d")
check("five nested calls in the backtrace",
      len(bt) == 6 and all(" in fact" in l for l in bt[:5]) and " in main+" in bt[5], out)
check("the innermost call has n = 1", "rdi = 1 (0x1)" in out, out)
check("info breakpoints counts hits", re.search(r"^1  0x[0-9a-f]+  fact  hit 5 times$", out, re.M), out)

# Deleting a breakpoint lets the program finish.
rc, out = session(["break fact", "continue", "delete 1", "delete 1", "continue"])
check("delete removes the breakpoint",
      "Deleted breakpoint 1" in out and "No breakpoint 1" in out and
      "fact: 120" in out and "Program exited with status 7" in out, out)

# Single-stepping moves through main one instruction at a time; a backtrace
# deep in a function body uses the frame pointer chain.
rc, out = session(["break main", "continue", "step", "step 3", "break fact", "continue", "step 6",
                   "backtrace"])
steps = lines_matching(out, r"^0x[0-9a-f]+ in ")
check("step reports where it stopped",
      len(steps) == 3 and re.search(r" in main\+\d+$", steps[0]) and
      re.search(r" in main\+\d+$", steps[1]) and re.search(r" in fact\+\d+$", steps[2]), out)
bt = lines_matching(out, r"^#\d")
check("backtrace from the body of a function",
      len(bt) == 2 and re.search(r" in fact\+\d+$", bt[0]) and " in main+" in bt[1], out)

# Memory: counter holds add's result once main has stored it.
rc, out = session(["break fact", "continue", "x counter", "info symbol counter"])
word = re.search(r"^0x[0-9a-f]+: 0x([0-9a-f]{16})$", out, re.M)
check("x reads a variable", word and int(word.group(1), 16) & 0xffffffff == 5, out)
check("info symbol names an address", re.search(r"^0x[0-9a-f]+ is counter$", out, re.M), out)

# Registers.
rc, out = session(["break add", "continue", "regs"])
regs = dict(re.findall(r"^(\w+)\s+0x([0-9a-f]{16})$", out, re.M))
check("regs prints every register", len(regs) == 18 and int(regs["rdi"], 16) == 2, out)

# A crash: the signal is reported, then delivered on continue.
rc, out = session(["continue", "backtrace", "continue"], args=["crash"])
check("a crash stops the program",
      re.search(r"^Program received signal SIGSEGV \(Segmentation fault\) in main\+\d+ at 0x[0-9a-f]+$",
                out, re.M), out)
check("continuing delivers the signal", "Program terminated by signal SIGSEGV" in out, out)

# Errors and the no-process state.
rc, out = session(["break nosuchfunction", "print rzz", "frobnicate", "kill", "continue", "regs"])
check("errors are reported",
      "No symbol or address 'nosuchfunction'" in out and "No register 'rzz'" in out and
      "Unknown command 'frobnicate' (try help)" in out and "Killed" in out and
      out.count("The program is not running.") == 2, out)

p = subprocess.run(WRAPPER + [MDB, "/nonexistent/program"], capture_output=True, text=True)
check("a missing program is refused", p.returncode == 1 and "cannot open" in p.stdout, p.stdout)

# One full session, printed for the record (the guide quotes it).
rc, out = session(["break fact", "continue", "print rdi", "backtrace", "x add", "x counter", "quit"])
print("---- sample session ----")
print(out, end="")
print("---- end of sample ----")

if failures:
    print(f"{len(failures)} integration test(s) failed.")
    sys.exit(1)
print("All integration tests passed.")
