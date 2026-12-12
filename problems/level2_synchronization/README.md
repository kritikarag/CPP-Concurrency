# Level 2 — Classic synchronisation problems

Problems 07–20. Shared data structures and the textbook coordination puzzles. This is where the follow-ups that decide interviews show up: **starvation**, **fairness**, **deadlock** and **timeouts**.

| # | Problem | What you build | Follow-ups covered | Practise online |
|---|---|---|---|---|
| 07 | [Thread-safe Stack](07_thread_safe_stack.cpp) | A stack on a linked list (and on a vector) that many threads can push and pop | Why `top()` + `pop()` race; blocking pop; maximum size; lock-free version | — |
| 08 | [Bounded Blocking Queue](08_bounded_blocking_queue.cpp) | The producer–consumer queue: `enqueue` waits when full, `dequeue` waits when empty | Timed `offer`/`poll`; shutdown with blocked consumers; non-blocking versions; why two CVs | [LC 1188](https://leetcode.com/problems/design-bounded-blocking-queue/) (Premium) |
| 09 | [Reader–Writer Lock](09_reader_writer_lock.cpp) | Many readers together, one writer alone: reader-preferring and writer-preferring | Readers starving; fair ticket version; write with a timeout; upgrading a reader | — |
| 10 | [Party Bathroom](10_party_bathroom.cpp) | Up to 3 people from one party at a time, parties never mix | First-come-first-served vs a bypass limit; leaving the queue after a timeout; any capacity | — |
| 11 | [Shared Playground](11_shared_playground.cpp) | One team on the field at a time, at most 10 players, nobody starves | Tickets vs turns; three or more teams; giving up after a timeout | — |
| 12 | [Traffic Light Intersection](12_traffic_light.cpp) | Cars from one road cross together; the light switches only when the crossing is empty | Same-road cars crossing together; the quiet road starving; emergency vehicles | [LC 1279](https://leetcode.com/problems/traffic-light-controlled-intersection/) (Premium) |
| 13 | [Search–Insert–Delete](13_search_insert_delete.cpp) | A shared list: searches in parallel, one insert at a time alongside searches, deletes alone | A real linked list; deleters starving searchers and back; parallel deletes | — |
| 14 | [Building H2O](14_building_h2o.cpp) | Hydrogen and oxygen threads form water molecules in groups of 2 + 1 | Any molecule; atoms leave together; H atoms flooding in | [LC 1117](https://leetcode.com/problems/building-h2o/) |
| 15 | [Sleeping Barber](15_sleeping_barber.cpp) | A barber sleeps until customers come; a full waiting room turns them away | Several barbers; impatient customers; closing time | — |
| 16 | [Cyclic Barrier](16_cyclic_barrier.cpp) | N threads wait for each other, round after round | An action once per round; a thread that never arrives; a worker leaving early | — |
| 17 | [Dining Philosophers](17_dining_philosophers.cpp) | Five philosophers, five forks, no deadlock | Fixes without lock ordering; breaking hold-and-wait; starvation; N philosophers | [LC 1226](https://leetcode.com/problems/the-dining-philosophers/) |
| 18 | [Deadlock Detection](18_deadlock_detection.cpp) | Spot a deadlock with a wait-for graph and make one thread back off | Choosing the victim; retry collisions and random back-off; simpler alternatives | — |
| 19 | [Reentrant Lock](19_reentrant_lock.cpp) | A lock the same thread can take again: owner + count | Fairness; `tryLockFor`; waiting on a condition while holding it several levels deep | — |
| 20 | [Thread-safe LRU Cache](20_thread_safe_lru_cache.cpp) | An LRU cache many threads can use | O(1) get and put; why a reader–writer lock doesn't help; sharding | [LC 146](https://leetcode.com/problems/lru-cache/) |

**Suggested order:** 07 → 08 → 09 → 10 → 11 → 12 → 13, then 17 → 18 → 19, then the rest. 08 is the most important problem in the repo; 09–13 are one family (who gets in, and in what order) and are best done back to back.

**What to be able to say after this level:** what starvation is and two ways to prevent it (tickets, or a limit on how many can overtake); the four conditions for deadlock and which one each fix breaks; why a lock-protected operation must not hand out a reference to the data; and how to add a timeout to any wait.
