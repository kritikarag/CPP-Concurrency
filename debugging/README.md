# Debugging drills

Intentionally buggy programs for "find and fix the bugs in this code" rounds. Most are a solution from `problems/` with bugs planted in it, written in the same beginner style as the Solution 1 code. Each file's header lists how many bugs it has, the symptoms you'll see, and a timebox.

**How to use them**
1. Set a timer for the timebox. Read the code before running it.
2. Run it, plain and with ThreadSanitizer (`-fsanitize=thread`), and match what you see to the symptoms in the header.
3. For each bug, say the **symptom**, the **cause** and the **fix** out loud, as you would in the interview.
4. Check [ANSWERS.md](ANSWERS.md). Bugs hide behind each other: one hang can stop you seeing the next bug.

| Drill | Built from | Bugs | Timebox |
|---|---|---|---|
| [04 Odd–even printer](04_buggy_odd_even.cpp) — **warm-up, start here** | problem 03 | 3 | 15 min |
| [01 Producer–consumer](01_buggy_producer_consumer.cpp) | concept 08 | 4 | 20 min |
| [02 Bank transfers](02_buggy_bank.cpp) | problem 18 | 3 | 20 min |
| [05 Linked-list stack](05_buggy_stack.cpp) | problem 07 | 4 | 20 min |
| [06 Reader–writer lock](06_buggy_reader_writer.cpp) | problem 09 | 3 | 20 min |
| [07 LRU cache](07_buggy_lru_cache.cpp) | problem 20 | 3 | 20 min |
| [03 Thread pool](03_buggy_thread_pool.cpp) | concept 11 | 4 | 25 min |
| [08 Web crawler](08_buggy_web_crawler.cpp) | problem 26 | 3 | 25 min |
| [09 Job scheduler](09_buggy_job_scheduler.cpp) | problem 25 | 3 | 25 min |
| [10 Delayed task scheduler](10_buggy_delayed_scheduler.cpp) | problem 24 | 4 | 25 min |
| [11 Restaurant pipeline](11_buggy_restaurant.cpp) | problem 31 | 3 | 25 min |

The table is in suggested order, easiest first. The usual suspects, in roughly the order you'll meet them: `if` instead of `while` around a wait, a missing notify, shared data touched without the lock, locks taken in different orders, work done while holding the lock, and shutdown that wakes nobody.
