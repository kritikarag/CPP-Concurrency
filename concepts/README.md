# Concepts

Small runnable programs, one idea each. **Each file's number matches its section in [THEORY.md](../THEORY.md)**: `06_deadlock.cpp` demonstrates THEORY §6. Sections 3, 9, 13 and 14 are explained in THEORY only, with no program, which is why those numbers are missing here.

| # | Concept | What the program shows | Run it |
|---|---|---|---|
| 01 | [Concurrency vs parallelism](01_concurrency_vs_parallelism.cpp) | Two tasks on their own threads, `std::thread` and `std::async` | `./a.out` |
| 02 | [Race condition](02_race_condition.cpp) | A shared counter coming out wrong, then fixed with a mutex and with an atomic | `./a.out` (races on purpose) |
| 04 | [Mutual exclusion](04_mutual_exclusion.cpp) | At most one thread in the critical section, with RAII locks | `./a.out` |
| 05 | [Atomicity](05_atomicity.cpp) | A multi-step update made atomic, and compare-and-swap loops | `./a.out` |
| 06 | [Deadlock](06_deadlock.cpp) | Two threads locking in opposite order, and the `scoped_lock` fix | `./a.out deadlock` hangs it |
| 07 | [Livelock](07_livelock.cpp) | Two polite threads backing off forever, fixed with random back-off | `./a.out fix` |
| 08 | [Producer–consumer](08_producer_consumer.cpp) | One mutex and two condition variables around a bounded queue | `./a.out` |
| 10 | [Creating threads](10_thread_creation.cpp) | Functions, arguments, `std::ref`, member functions, joining | `./a.out` |
| 11 | [Thread pool](11_thread_pool.cpp) | N workers sharing one task queue, returning futures | `./a.out` |
| 12 | [Context switching](12_context_switch.cpp) | Sleeping gives up the CPU, so two threads' output interleaves | `./a.out` |
| 15 | [Semaphore vs mutex](15_semaphore_vs_mutex.cpp) | Counting resources and signalling between threads, vs owning a lock | `./a.out` |

New to C++ threads? Read [BASICS.md](../BASICS.md) §1–§5 first.
