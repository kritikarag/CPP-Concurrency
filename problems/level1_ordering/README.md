# Level 1 — Making threads take turns

Problems 01–06. Several threads must do their work in a fixed order (first, second, third, or A, B, C, A, B, C…). Each one is solved by a shared variable saying whose turn it is, a mutex around it, and a condition variable to sleep on until the turn comes round.

These are warm-ups. Interviewers rarely ask them alone, but the turn-taking pattern comes back in every later level, so get them fast and clean first.

| # | Problem | What you build | Follow-ups covered | Practise online |
|---|---|---|---|---|
| 01 | [Print in Order](01_print_in_order.cpp) | Three threads print first, second, third, whatever order they start in | N stages; wake only the next thread; repeat the sequence; give up after a timeout | [LC 1114](https://leetcode.com/problems/print-in-order/) |
| 02 | [Print FooBar Alternately](02_foobar_alternate.cpp) | Two threads print "foo" and "bar" in turn | Stop both threads early; is `notify_all` needed with two threads; semaphore version | [LC 1115](https://leetcode.com/problems/print-foobar-alternately/) |
| 03 | [Odd–Even Printer](03_odd_even.cpp) | One thread prints odd numbers, another even, in order | N threads round-robin; avoid waking everyone; how all N finish | — |
| 04 | [Print Zero Even Odd](04_zero_even_odd.cpp) | Three threads print 0 1 0 2 0 3… | Don't precompute loop counts; wake only the next thread; clean exit | [LC 1116](https://leetcode.com/problems/print-zero-even-odd/) |
| 05 | [FizzBuzz Multithreaded](05_fizzbuzz_multithreaded.cpp) | Four threads share one counter, each printing its own kind of number | Add a new rule; why `notify_one` hangs here; stopping after n | [LC 1195](https://leetcode.com/problems/fizz-buzz-multithreaded/) |
| 06 | [ABCABC Printing](06_abc_printing.cpp) | Three threads print A, B, C in a repeating cycle | K threads and any letters; stop after exactly M letters; wake only the next thread | — |

**Suggested order:** 01 → 02 → 03 → 06 → 04 → 05. Problem 05 is the one that teaches why `notify_one` can hang a program, so don't skip it.

**What to be able to say after this level:** why every wait is `while (condition) cv.wait(lock)` and not `if`; when `notify_one` is enough and when you need `notify_all`; and how threads that are waiting get told to stop.
