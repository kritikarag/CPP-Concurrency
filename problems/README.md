# Problems

36 interview problems, numbered 01–36 from easiest to hardest across four levels. Each level folder has its own README with what each problem asks, the follow-ups it covers, and a suggested order.

| Level | Problems | What it covers |
|---|---|---|
| [1 — Making threads take turns](level1_ordering/) | 01–06 | Turn-taking with a mutex and condition variable |
| [2 — Classic synchronisation](level2_synchronization/) | 07–20 | Shared data structures, reader–writer problems, starvation, deadlock |
| [3 — System coding](level3_system_coding/) | 21–31 | Thread pools, schedulers, crawlers, rate limiters |
| [4 — Memory management and file systems](level4_memory_and_files/) | 32–36 | Allocation, page caches, file copy, crash recovery |

## How every problem file is laid out

Each file contains three solutions, in the order to read them:

- **Solution 1 — basic.** The simplest version that works: a plain class, one mutex, `while (...) cv.wait(lock)`, and a test built from ordinary functions. Write this one first in an interview.
- **Solution 2 — the follow-ups.** Solution 1 extended with what the interviewer asks next: timeouts, shutdown, starvation, failures, scaling. Each starts with a `// FOLLOW-UP n:` comment saying what is asked, why it's asked, and what we propose.
- **Solution 3 — advanced.** The same ideas in more idiomatic C++ (RAII helpers, lambdas, templates, `std::optional`, futures), plus extra variants. Useful to read; rarely expected in an interview.

Running a file tests all three and prints `Solution 1 OK`, `Solution 2 OK`, `Solution 3 OK`. A failed assertion or a hang means something is wrong.
