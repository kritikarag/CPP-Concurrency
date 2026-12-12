# C++ Concurrency Interview Prep

A self-contained kit for multithreading and concurrency interviews in C++20. It has **36 interview problems** from easy to hard, each with a basic solution, the usual follow-ups, and an advanced version. It also has **11 timed debugging drills**, small concept programs, theory notes, and a two-week plan.

Every solution compiles cleanly, passes **ThreadSanitizer**, and checks itself with assertions, so you can run a file and see `OK`, or break something and watch it fail. The code is deliberately beginner-friendly: plain classes, `using namespace std`, and every new term explained in a comment.

## What's inside

| Folder / file | What it is |
|---|---|
| [BASICS.md](BASICS.md) | C++ threading from zero: `mutex`, `lock_guard`, `unique_lock`, condition variables, and why waits go in a `while` loop. **Start here if you're new to C++ threads.** |
| [THEORY.md](THEORY.md) | Concept notes with interview angles: races, deadlock, livelock, starvation, mutex vs semaphore, thread pools |
| [GLOSSARY.md](GLOSSARY.md) | Every term used in the repo, in plain words |
| [concepts/](concepts/) | One small program per concept; file numbers match THEORY sections |
| [problems/](problems/) | The 36 problems, in four levels |
| [debugging/](debugging/) | Buggy programs to fix against a timer, with answers |
| [PLAN.md](PLAN.md) | A day-by-day two-week schedule |

## How to use it

**You have two weeks.** Follow [PLAN.md](PLAN.md) top to bottom.

**You have two days.** Write Solution 1 of each of these from a blank file, then read its Solution 2 and practise saying the follow-up answers out loud:
1. [08 Bounded Blocking Queue](problems/level2_synchronization/08_bounded_blocking_queue.cpp) and [21 Thread Pool Executor](problems/level3_system_coding/21_thread_pool_executor.cpp)
2. [09 Reader–Writer Lock](problems/level2_synchronization/09_reader_writer_lock.cpp) and [13 Search–Insert–Delete](problems/level2_synchronization/13_search_insert_delete.cpp)
3. [25 Job Scheduler with Dependencies](problems/level3_system_coding/25_job_scheduler_dag.cpp) and [24 Delayed Task Scheduler](problems/level3_system_coding/24_delayed_task_scheduler.cpp)
4. [26 Web Crawler](problems/level3_system_coding/26_multithreaded_web_crawler.cpp) and [28 Request Counter](problems/level3_system_coding/28_request_counter_time_window.cpp)
5. [32 Car and Truck Parking](problems/level4_memory_and_files/32_car_truck_parking.cpp), [33 Page Cache](problems/level4_memory_and_files/33_page_cache.cpp), [35 `cp`](problems/level4_memory_and_files/35_cp_custom_file_interface.cpp)
6. Three [debugging drills](debugging/) under a timer

**You want one topic.** Use the topic index below.

## Problems

Every problem file has three solutions: **basic** (write this in the interview), **follow-ups** (what the interviewer asks next, with the reasoning in comments), and **advanced** (idiomatic C++, rarely expected). [problems/README.md](problems/README.md) explains the layout. Each level's README lists the follow-ups every problem covers.

### [Level 1 — Making threads take turns](problems/level1_ordering/)
| # | Problem | Key idea |
|---|---|---|
| 01 | [Print in Order](problems/level1_ordering/01_print_in_order.cpp) | Stage counter + condition variable |
| 02 | [Print FooBar Alternately](problems/level1_ordering/02_foobar_alternate.cpp) | Passing the turn back and forth |
| 03 | [Odd–Even Printer](problems/level1_ordering/03_odd_even.cpp) | Wait until it's your number |
| 04 | [Print Zero Even Odd](problems/level1_ordering/04_zero_even_odd.cpp) | Three-way turn |
| 05 | [FizzBuzz Multithreaded](problems/level1_ordering/05_fizzbuzz_multithreaded.cpp) | Why `notify_one` hangs |
| 06 | [ABCABC Printing](problems/level1_ordering/06_abc_printing.cpp) | A turn that wraps around |

### [Level 2 — Classic synchronisation](problems/level2_synchronization/)
| # | Problem | Key idea |
|---|---|---|
| 07 | [Thread-safe Stack](problems/level2_synchronization/07_thread_safe_stack.cpp) | Why `top()` + `pop()` races |
| 08 | [Bounded Blocking Queue](problems/level2_synchronization/08_bounded_blocking_queue.cpp) | Two condition variables; shutdown. **The most important problem here.** |
| 09 | [Reader–Writer Lock](problems/level2_synchronization/09_reader_writer_lock.cpp) | Reader vs writer preference; starvation; tickets |
| 10 | [Party Bathroom](problems/level2_synchronization/10_party_bathroom.cpp) | Groups that can't mix; first-come-first-served vs a bypass limit |
| 11 | [Shared Playground](problems/level2_synchronization/11_shared_playground.cpp) | One team at a time, capacity 10, nobody starves |
| 12 | [Traffic Light Intersection](problems/level2_synchronization/12_traffic_light.cpp) | Same road crosses together; switch only when empty |
| 13 | [Search–Insert–Delete](problems/level2_synchronization/13_search_insert_delete.cpp) | Three kinds of access with different rules |
| 14 | [Building H2O](problems/level2_synchronization/14_building_h2o.cpp) | Forming groups of threads |
| 15 | [Sleeping Barber](problems/level2_synchronization/15_sleeping_barber.cpp) | Producer–consumer that turns customers away |
| 16 | [Cyclic Barrier](problems/level2_synchronization/16_cyclic_barrier.cpp) | Generation counter for reuse |
| 17 | [Dining Philosophers](problems/level2_synchronization/17_dining_philosophers.cpp) | Lock ordering prevents deadlock |
| 18 | [Deadlock Detection](problems/level2_synchronization/18_deadlock_detection.cpp) | Wait-for graph; one thread backs off |
| 19 | [Reentrant Lock](problems/level2_synchronization/19_reentrant_lock.cpp) | Owner + count |
| 20 | [Thread-safe LRU Cache](problems/level2_synchronization/20_thread_safe_lru_cache.cpp) | Sharding; why a reader–writer lock doesn't help |

### [Level 3 — System coding](problems/level3_system_coding/)
| # | Problem | Key idea |
|---|---|---|
| 21 | [Thread Pool Executor](problems/level3_system_coding/21_thread_pool_executor.cpp) | Exceptions, timeouts, reclaiming idle threads |
| 22 | [Semaphore-Controlled Thread Pool](problems/level3_system_coding/22_semaphore_thread_pool.cpp) | Back-pressure and rejection |
| 23 | [Work-Stealing Thread Pool](problems/level3_system_coding/23_work_stealing_pool.cpp) | Per-worker deques; stealing the oldest task |
| 24 | [Delayed Task Scheduler](problems/level3_system_coding/24_delayed_task_scheduler.cpp) | Min-heap + `wait_until` |
| 25 | [Job Scheduler with Dependencies](problems/level3_system_coding/25_job_scheduler_dag.cpp) | Parallel topological sort |
| 26 | [Multithreaded Web Crawler](problems/level3_system_coding/26_multithreaded_web_crawler.cpp) | Knowing when the crawl is finished |
| 27 | [Token-bucket Rate Limiter](problems/level3_system_coding/27_token_bucket_rate_limiter.cpp) | Lazy refill; sleep outside the lock |
| 28 | [Request Counter over a Time Window](problems/level3_system_coding/28_request_counter_time_window.cpp) | Sliding window; injected clock |
| 29 | [Striped Concurrent HashMap](problems/level3_system_coding/29_striped_concurrent_hashmap.cpp) | Lock striping; safe resize |
| 30 | [Tasks across Worker Nodes](problems/level3_system_coding/30_worker_node_tasks.cpp) | Rebalancing by load; shutdown order |
| 31 | [Restaurant Delivery](problems/level3_system_coding/31_restaurant_delivery.cpp) | Two-stage pipeline; shutdown order |

### [Level 4 — Memory management and file systems](problems/level4_memory_and_files/)
| # | Problem | Key idea |
|---|---|---|
| 32 | [Car and Truck Parking](problems/level4_memory_and_files/32_car_truck_parking.cpp) | Allocation and fragmentation |
| 33 | [Page Cache](problems/level4_memory_and_files/33_page_cache.cpp) | No lock during disk reads; no double loads; LRU |
| 34 | [Backup Dependency Graph](problems/level4_memory_and_files/34_backup_dependency_graph.cpp) | Recovery chains; cascading expiry |
| 35 | [`cp` on a Custom File Interface](problems/level4_memory_and_files/35_cp_custom_file_interface.cpp) | Short reads and writes; reader–writer pipeline |
| 36 | [Parallel File Copy](problems/level4_memory_and_files/36_parallel_file_copy.cpp) | Chunks, checksums, retries, resume after a crash |

## Topic index

The follow-ups that decide interviews, and where to practise each.

| Topic | Problems |
|---|---|
| **Starvation and fairness** | 09, 10, 11, 12, 13, 14, 17, 19, 32 |
| **Deadlock** | [concept 06](concepts/06_deadlock.cpp), 17, 18, 19; [drill 02](debugging/02_buggy_bank.cpp) |
| **Timeouts and giving up** | 01, 08, 09, 10, 11, 16, 19, 22, 27, 32 |
| **Shutdown** | 02, 08, 15, 21, 22, 24, 30, 31, 35 |
| **Producer–consumer and back-pressure** | [concept 08](concepts/08_producer_consumer.cpp), 08, 15, 22, 31, 35 |
| **Thread pools** | [concept 11](concepts/11_thread_pool.cpp), 21, 22, 23 |
| **Failures and retries** | 21, 25, 26, 35, 36 |
| **Crash recovery and resume** | 36 |
| **Scaling: lock granularity and sharding** | 20, 23, 27, 28, 29, 30, 33 |
| **Time-based logic** | 24, 27, 28 |
| **Dependencies and graphs** | 18, 25, 34 |
| **Lock-free and compare-and-swap** | [concept 05](concepts/05_atomicity.cpp), 07, 23, 32 |
| **File I/O** | 35, 36 |

## Build and run

```bash
# one file
g++ -std=c++20 -pthread -Wall problems/level2_synchronization/08_bounded_blocking_queue.cpp -o bbq && ./bbq

# the same with ThreadSanitizer (do this for everything you write)
g++ -std=c++20 -pthread -fsanitize=thread -g problems/level2_synchronization/08_bounded_blocking_queue.cpp -o bbq && ./bbq

# everything
cmake -B build -DTSAN=ON && cmake --build build -j
```
You need GCC 11+ or Clang 14+ (C++20, for `std::counting_semaphore`). On macOS use Clang; on Windows use WSL. CI builds every file with ThreadSanitizer and runs every solution on each push.

## Where else to practise
- [LeetCode Concurrency](https://leetcode.com/problemset/concurrency/): the online judge for the LeetCode problems linked in the level READMEs.
- [The Little Book of Semaphores](https://greenteapress.com/wp/semaphores/): free; the best bank of synchronisation puzzles.
- [The Deadlock Empire](https://deadlockempire.github.io/): a game where you play the scheduler and break concurrent code.
- [CoderPad sandbox](https://app.coderpad.io/sandbox): practise in the editor many interviews use.
- [cppreference: Concurrency support](https://en.cppreference.com/w/cpp/thread): the API reference.
- *C++ Concurrency in Action*, Anthony Williams (2nd ed.): chapters 2–4 cover everything here.

## Credits
The concept topics follow the first 15 questions of [Devinterview-io/concurrency-interview-questions](https://github.com/Devinterview-io/concurrency-interview-questions); the C++ code and notes are original.
