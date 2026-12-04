# Debugging drill answers

> Unfamiliar word? See the [glossary](../GLOSSARY.md).

Try each drill under a timer first. For every bug, say the **symptom**, the **cause** and the **fix** out loud, the way you would in the interview. Every fix below has been applied and the fixed program run under ThreadSanitizer.

Bugs often hide behind each other: a crash or hang from one bug can stop you from seeing the next. That's why the symptoms in each file say "once that's fixed…".

## Drill 1 — producer–consumer (4 bugs)

1. **`if` instead of `while` around `cv.wait` (push and pop).** A thread can wake without the condition being true: a spurious wakeup, or another thread took the slot or item first. Push then overfills the queue, and pop calls `front()` on an empty queue (crash). Fix: `while ((int)items.size() == capacity) ...wait(lock);` and `while (items.empty() && !closed) ...wait(lock);`.
2. **One condition variable for two different conditions, with `notify_one`.** A consumer's `notify_one` can wake another *consumer* instead of the blocked producer. That consumer goes back to sleep, and the wake-up is lost. Fix: two CVs, `notFull` (producers wait) and `notEmpty` (consumers wait), or `notify_all`.
3. **`close()` writes `closed` without the mutex.** That's a data race, which is undefined behaviour, and a consumer can check `closed`, decide to sleep, and miss the change. Fix: set it under `lock_guard`.
4. **`close()` doesn't notify.** Consumers asleep on an empty queue never wake, so `join()` hangs. Fix: `notEmpty.notify_all()` after setting `closed`.

## Drill 2 — bank transfers (3 bugs)

1. **Deadlock from lock order.** One thread transfers 1→2 (locks 1, then 2) while another transfers 2→1 (locks 2, then 1). Each holds one lock and waits for the other forever. Fix: always lock the smaller account number first: `int first = min(from, to), second = max(from, to);`.
2. **Transfer to the same account locks one mutex twice.** When `from == to`, the second `lock_guard` locks a mutex the thread already holds. That's undefined behaviour, and in practice the thread deadlocks on itself. Fix: `if (from == to) return;` before locking.
3. **`audit()` reads balances without locks.** It races with transfers (undefined behaviour) and can see money in transit: taken from one account, not yet added to the other. Fix: lock **every** account, in index order (the same order transfers use, so no deadlock), add up, then unlock them all.

## Drill 3 — thread pool (4 bugs)

1. **The task gets a reference to the loop variable: `bind(printTask, ref(i))` and `int& id`.** Tasks run later, after `i` has changed, or after the loop has ended and `i` no longer exists. So they print wrong numbers, and reading `i` after the loop is undefined behaviour. Fix: pass a copy: `bind(printTask, i)` and `void printTask(int id)`.
2. **`task()` runs while holding the lock.** Only one task can run at a time, defeating the pool. Fix: take the task inside a `{ }` block that holds the lock, and call `task()` after the block ends.
3. **The destructor sets `stopping` without the lock and never notifies.** Idle workers sleep forever, so `join()` hangs, and the unlocked write is a data race. Fix: `{ lock_guard<mutex> lock(m); stopping = true; } cv.notify_all();`
4. **`if (stopping) return;` throws away queued tasks.** Workers quit as soon as `stopping` is set, even with tasks still queued, which is why only 2 or 3 tasks print. Fix: `if (tasks.empty()) return;`, so workers only quit once the queue is empty. (Whether to finish or drop queued work on shutdown is a design choice. Say which you chose and why.)

## Drill 4 — odd–even printer (3 bugs)

1. **`printEven` never notifies inside its loop.** Its `notify_one` is after the loop. After printing 2 it waits for an odd turn, but the odd thread is asleep and nobody wakes it, so the program hangs after "1 2". Fix: `cv.notify_one();` right after `current++`, inside the loop.
2. **Hang at the end: the wait doesn't check `current <= n`.** After 20 is printed, `current` is 21, which is odd. The even thread loops and waits for an even turn that will never come. Fix: wait with `while (current % 2 == 1 && current <= n)`, the same for odd, and `cv.notify_one()` before returning, so the other thread wakes up and sees it's over too.
3. **`if` instead of `while` in `printOdd`.** After a spurious wakeup the odd thread would print during the even thread's turn: numbers out of order. Fix: `while`. This rarely happens in a test run, which is exactly why interviewers plant it.

## Drill 5 — linked-list stack (4 bugs)

1. **`push` reads `head` before taking the lock.** Two pushers can both read the same old `head`. Both new nodes point at it, one becomes `head`, and the other is lost, so the poppers wait forever for values that never arrive. Fix: take the lock first, then `node->next = head; head = node;`. Creating the node with `new` can stay outside the lock.
2. **Check-then-act across two calls: `if (!s.isEmpty()) s.pop()`.** Between the two calls another popper can take the last item, so `pop()` runs on an empty stack and dereferences `nullptr` (crash). Fix: one call that checks and pops under the same lock: `bool pop(int& value)` that returns `false` when empty.
3. **`pop` deletes the node and then reads `oldTop->value`.** Reading freed memory gives garbage, or a crash. Fix: copy the value first, then `delete oldTop`.
4. **`size()` reads `count` without the lock.** It's a data race, and it can print a value that was never true. Fix: `lock_guard` in `size()`.

## Drill 6 — reader–writer lock (3 bugs)

1. **`unlockRead` changes `readers` without the mutex.** Two readers leaving at once can lose an update to `readers`. If it never gets back to 0, writers wait forever (the hang). If it drops early, a writer gets in while a reader is still reading (x != y). The unlocked `notify` can also slip between a writer's check and its `wait`, and be lost. Fix: `lock_guard<mutex> lock(m);` at the start of `unlockRead`.
2. **`if` instead of `while` in `lockWrite`.** A woken writer doesn't check again. Another writer, or a new reader, may have got in first, and then two threads are "writing" together. Fix: `while (writing || readers > 0) cv.wait(lock);`.
3. **`notify_one` when readers and writers share one CV.** When the writer leaves, *all* waiting readers could go in together, but `notify_one` lets one in. Worse, the one woken may be a thread that can't proceed (a writer while readers are inside). It goes back to sleep and the wake-up is lost. Fix: `notify_all` in `unlockWrite`, and in `unlockRead` when `readers` reaches 0.

Follow-up the interviewer will ask: with readers constantly arriving, can a writer starve? Yes. See problem 9 for writer preference.

## Drill 7 — LRU cache (3 bugs)

1. **`get` takes no lock "because it only reads".** It doesn't only read: `splice` moves the node to the front of the list, which is a write. Two threads changing the list at once corrupt it (crash). Fix: `lock_guard` in `get` too. This is also why a reader–writer lock doesn't help an LRU cache: every `get` writes.
2. **Eviction removes the node from the list but not from the map.** The map still points at the freed node, and the next `get` of that key uses a dangling iterator (crash, even single-threaded). Fix: `where.erase(order.back().first);` **before** `order.pop_back();`.
3. **Updating an existing key doesn't mark it as recently used.** That's not a concurrency bug: `put(1, 10)` changes the value but leaves key 1 at the back, so it's the next one evicted. Fix: `order.splice(order.begin(), order, where[key]);` after updating the value.

## Drill 8 — web crawler (3 bugs)

1. **`inFlight--` happens before the page's links are added.** After crawling page 0, `inFlight` drops to 0 before its links are queued, so the worker declares the crawl `done`. Everyone stops after one page. Fix: queue the new links first (each `inFlight++`), and only then `inFlight--` and check for 0. "Finished" means nothing queued *and* nothing in progress.
2. **"Seen yet?" and "mark as seen" are in two separate locked blocks.** Two workers can both find a link unseen, and both queue it: the page is crawled twice. Fix: check and insert under one lock, `if (visited.count(link) == 0) { visited.insert(link); ... }`. (Or use the return value of `visited.insert(link).second`.)
3. **The start page is never added to `visited`.** Every page links back to page 0, so page 0 is crawled a second time. Fix: `visited.insert(start)` in the constructor. Not a threading bug: a plain BFS mistake.

## Drill 9 — job scheduler (3 bugs)

1. **The job runs while holding the lock.** The 20 ms "work" happens with `m` locked, so the 4 workers take turns: about 240 ms instead of about 100. Fix: `lock.unlock()` before running the job, `lock.lock()` after.
2. **`remaining[child]--` happens without the lock.** Two parents finishing together can both decrement from 2 and lose one update (the child never becomes ready), or both see 0 (the child runs twice). Fix: do the decrement and the "is it ready?" check under the lock.
3. **Nobody wakes the idle workers when the last job finishes.** They're asleep in `cv.wait` with `finished < JOBS` as their condition, and nothing notifies them when it changes, so `join()` hangs. It only showed up once bug 1 was fixed: before that, workers queued on the mutex instead of sleeping in the wait. Fix: `if (finished == JOBS) cv.notify_all();`.

## Drill 10 — delayed task scheduler (4 bugs)

1. **`schedule()` doesn't notify.** The background thread is asleep (`cv.wait` on an empty queue, or `wait_until` an old due time) and never hears about the new task. Nothing runs, or an earlier task runs late. Fix: `cv.notify_one();` after `tasks.push(t)`.
2. **`stop()` doesn't notify.** The background thread sleeps until the 10-second task is due before it notices `stopping`, so `stop()` takes 10 s (or forever, if it's in a plain `wait`). Fix: `cv.notify_one();` after setting `stopping`, then `join()`.
3. **The comparison is the wrong way round.** `priority_queue` puts the *largest* element on top. With `a.runAt < b.runAt`, the largest is the **latest** time, so the scheduler waits for the last task and runs the overdue ones afterwards. Fix: `return a.runAt > b.runAt;`, so the earliest time is on top.
4. **`task.job()` runs while holding the lock.** A slow task blocks every `schedule()` call until it finishes. Fix: pop the task, `lock.unlock()`, run it, `lock.lock()`.

## Drill 11 — restaurant (3 bugs)

1. **Wrong shutdown order: `toDeliver` is closed before the chefs have finished.** Drivers see "closed and empty" and go home while chefs are still cooking the backlog, so those orders are never delivered. Fix: close `toCook`, **join the chefs**, then close `toDeliver` and join the drivers. Close each stage only after the stage feeding it has finished.
2. **`placeOrder` reads the size under the lock but calls `push_back` outside it.** Two customers can get the same id, and `push_back` can race with a driver writing `delivered[id]` (corruption or crash). Fix: do both inside the same locked block.
3. **`if` instead of `while` in `pop`.** With 3 chefs on one queue, a chef can wake to find another chef already took the order, then call `front()` on an empty queue (crash). Fix: `while (orders.empty() && !closed) cv.wait(lock);`.

## How to practise with these
- **Warm up with drill 4**, then do 1, 2, 5 and 6 (one data structure each), then the bigger systems: 3, 7, 8, 9, 10 and 11.
- **Run them under ThreadSanitizer** (`-fsanitize=thread`). It finds the data races, such as `close()` in drill 1, `unlockRead` in drill 6 and `remaining[child]--` in drill 9. It does **not** find deadlocks, lost wake-ups, wrong shutdown order or plain logic bugs (drills 7 and 8 each have one). You have to reason about those.
- **Then break your own solutions** in `problems/` the same way: change a `while` to `if`, swap a lock order, move a `notify` out of the loop, unlock one line too early. See whether you can spot it a day later.
