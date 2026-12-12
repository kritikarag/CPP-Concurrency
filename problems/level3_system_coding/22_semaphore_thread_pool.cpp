// Semaphore-Controlled Thread Pool
// A thread pool whose queue can't grow without limit. A counting semaphore holds
// `maxInFlight` permits: submit() takes one (BLOCKING the caller when they're all gone),
// and a worker gives it back when the task finishes. So at most maxInFlight tasks are ever
// queued or running, and a fast producer is slowed down to the pool's speed. That's called
// BACK-PRESSURE.
//
// Then the follow-ups:
//  - trySubmit(task, timeout): give up (return false) if no permit frees up in time —
//    a "rejection policy" instead of blocking forever;
//  - a SECOND semaphore that limits one kind of task (e.g. at most 2 database calls at once)
//    even though the pool has more threads.

// KEY LEARNING POINTS
//  - A mutex says "one at a time". A counting semaphore says "at most N at a time". That's
//    exactly "at most N tasks in flight" or "at most 2 DB connections".
//  - The permit is taken in submit() (by the CALLER) and released by the WORKER — a different
//    thread. A mutex can't do that (only the owner may unlock); a semaphore can.
//  - Release the permit AFTER the task runs, even if it throws, or permits leak and the pool
//    eventually freezes.
//  - We use a hand-built Semaphore (mutex + CV). std::counting_semaphore works the same; this
//    repo avoids it because some standard-library versions have a lost-wakeup bug under heavy
//    contention (see problem 8).
#include <iostream>
#include <thread>
#include <mutex>
#include <condition_variable>
#include <queue>
#include <vector>
#include <functional>
#include <atomic>
#include <chrono>
#include <stdexcept>
#include <cassert>
#include <string>
#include <map>
#include <set>
#include <deque>
#include <list>
#include <random>
#include <algorithm>
using namespace std;

// =====================================================================================
// SOLUTION 1 — beginner-friendly. Read this first.
// Plain classes, while(...) cv.wait(lock), simple names. This is what to write in an interview.
// =====================================================================================

// NEW IN THIS FILE (explained in BASICS.md):
//  - a semaphore built from a mutex and a CV — BASICS §16
//  - back-pressure: the caller waits instead of the queue growing — GLOSSARY

namespace followups { void run(); }
namespace advanced { void run(); }

class Semaphore {
    mutex m;
    condition_variable cv;
    int permits;
public:
    Semaphore(int n) { permits = n; }
    void acquire() {
        unique_lock<mutex> lock(m);
        while (permits == 0) cv.wait(lock);
        permits--;
    }
    void release() {
        lock_guard<mutex> lock(m);
        permits++;
        cv.notify_one();
    }
};

class BoundedPool {
    Semaphore slots;                    // permits = tasks allowed in flight (queued + running)
    mutex m;
    condition_variable cv;
    queue<function<void()>> tasks;
    bool stopping;
    vector<thread> workers;

    void workerLoop() {
        while (true) {
            function<void()> task;
            {
                unique_lock<mutex> lock(m);
                while (tasks.empty() && !stopping) cv.wait(lock);
                if (tasks.empty()) return;          // stopping and nothing left
                task = tasks.front();
                tasks.pop();
            }
            try {
                task();                             // no lock held while running
            } catch (...) {
                // a real pool would record the error; we just make sure it can't kill the thread
            }
            slots.release();                        // ALWAYS give the permit back
        }
    }

public:
    BoundedPool(int numThreads, int maxInFlight) : slots(maxInFlight) {
        stopping = false;
        for (int i = 0; i < numThreads; i++) workers.push_back(thread(&BoundedPool::workerLoop, this));
    }

    void submit(function<void()> task) {
        slots.acquire();                            // blocks while maxInFlight tasks are in flight
        lock_guard<mutex> lock(m);
        tasks.push(task);
        cv.notify_one();
    }

    ~BoundedPool() {                                // finish everything queued, then stop
        {
            lock_guard<mutex> lock(m);
            stopping = true;
        }
        cv.notify_all();
        for (int i = 0; i < (int)workers.size(); i++) workers[i].join();
    }
};

// ---------- test ----------
// Count how many tasks are in flight at once (submitted and not yet finished) and check it
// never goes above the limit, even though the producer submits as fast as it can.
atomic<int> inFlight(0), maxSeen(0), done(0);

void recordMax(int now) {
    int seen = maxSeen.load();
    while (now > seen && !maxSeen.compare_exchange_weak(seen, now)) {}
}

void work() {
    this_thread::sleep_for(chrono::microseconds(200));
    if (done.fetch_add(1) % 50 == 0) { inFlight--; throw runtime_error("task failed"); }   // must not leak a permit
    inFlight--;
}

int main() {
    {
        BoundedPool pool(4, 6);
        for (int i = 0; i < 500; i++) {
            pool.submit(work);                      // a plain function fits in function<void()>
            recordMax(++inFlight);                  // counted after submit returned
        }
    }                                               // destructor waits for everything
    assert(done == 500);
    assert(maxSeen <= 6);                           // our count lags the real one, never leads it
    cout << "Solution 1 OK: at most " << maxSeen << " tasks in flight (limit 6)\n";
    followups::run();
    advanced::run();
}

// =====================================================================================
// SOLUTION 2 — the follow-ups. Solution 1 again, extended with the questions an interviewer
// asks next. Each FOLLOW-UP block says what is asked, why it matters, and what we propose.
// Read after Solution 1.
// =====================================================================================

namespace followups {

// ---------------------------------------------------------------------------------------
// FOLLOW-UP 1: "Blocking the caller forever isn't OK for a web server. Give up after a timeout."
// Why they ask: a request handler can't wait forever for a free slot.
// What we propose: trySubmitFor(task, ms): a semaphore acquire with a deadline. If no permit is
//   free by then, reject (return false) — the server answers "busy, try later".
//
// FOLLOW-UP 2: "Other ways to handle a full pool?" (rejection policies)
// What we propose: say the options and their trade-offs —
//   block the caller (Solution 1) · reject after a timeout (follow-up 1) ·
//   CALLER-RUNS: run the task on the caller's own thread, which naturally slows the producer
//   down (implemented below as submitOrRunHere) · drop the oldest queued task.
//
// FOLLOW-UP 3: "Only 2 tasks may use the database at once, though the pool has 6 threads."
// Why they ask: the pool size limits CPU work; a shared resource needs its own limit.
// What we propose: a second semaphore with 2 permits, taken only by tasks marked as DB tasks,
//   around the task itself. Note the cost: a DB task waiting for a DB permit still occupies a
//   worker thread. If most tasks are DB tasks, give them their own small pool instead
//   (the "bulkhead" pattern), so other work isn't stuck behind them.
//
// FOLLOW-UP 4: "Shut down NOW — don't run the queued tasks."
// What we propose: shutdownNow() empties the queue (returning how many tasks were dropped,
//   and giving their permits back), then stops the workers. The normal destructor still drains.
// ---------------------------------------------------------------------------------------
typedef chrono::steady_clock Clock;

class TimedSemaphore {
    int permits;
    mutex m;
    condition_variable cv;
public:
    TimedSemaphore(int n) { permits = n; }
    void acquire() {
        unique_lock<mutex> lock(m);
        while (permits == 0) cv.wait(lock);
        permits--;
    }
    bool tryAcquireFor(int timeoutMs) {
        unique_lock<mutex> lock(m);
        Clock::time_point deadline = Clock::now() + chrono::milliseconds(timeoutMs);
        while (permits == 0) {
            if (cv.wait_until(lock, deadline) == cv_status::timeout && permits == 0) return false;
        }
        permits--;
        return true;
    }
    bool tryAcquire() {
        lock_guard<mutex> lock(m);
        if (permits == 0) return false;
        permits--;
        return true;
    }
    void release() {
        lock_guard<mutex> lock(m);
        permits++;
        cv.notify_one();
    }
};

struct PoolTask {
    function<void()> work;
    bool usesDatabase;
};

class Pool2 {
    TimedSemaphore slots;               // tasks in flight (queued + running)
    TimedSemaphore dbPermits;           // follow-up 3
    queue<PoolTask> tasks;
    bool stopping = false;
    mutex m;
    condition_variable cv;
    vector<thread> workers;

    void workerLoop() {
        while (true) {
            PoolTask task;
            {
                unique_lock<mutex> lock(m);
                while (tasks.empty() && !stopping) cv.wait(lock);
                if (tasks.empty()) return;
                task = tasks.front();
                tasks.pop();
            }
            if (task.usesDatabase) dbPermits.acquire();
            try {
                task.work();
            } catch (...) {
                // a failing task must not kill the worker or leak permits
            }
            if (task.usesDatabase) dbPermits.release();
            slots.release();
        }
    }

    void enqueue(PoolTask task) {
        lock_guard<mutex> lock(m);
        tasks.push(task);
        cv.notify_one();
    }

public:
    Pool2(int threads, int maxInFlight, int dbLimit) : slots(maxInFlight), dbPermits(dbLimit) {
        for (int i = 0; i < threads; i++) workers.push_back(thread(&Pool2::workerLoop, this));
    }

    bool trySubmitFor(function<void()> work, bool usesDatabase, int timeoutMs) {   // follow-up 1
        if (!slots.tryAcquireFor(timeoutMs)) return false;
        PoolTask t;
        t.work = work;
        t.usesDatabase = usesDatabase;
        enqueue(t);
        return true;
    }

    // Follow-up 2, caller-runs: if the pool is full, run the task right here.
    // Returns true if it ran on the caller's thread.
    bool submitOrRunHere(function<void()> work) {
        if (slots.tryAcquire()) {
            PoolTask t;
            t.work = work;
            t.usesDatabase = false;
            enqueue(t);
            return false;
        }
        work();                         // the caller does the work, so it can't submit more meanwhile
        return true;
    }

    int shutdownNow() {                 // follow-up 4: drop queued tasks, stop workers
        int dropped = 0;
        {
            lock_guard<mutex> lock(m);
            while (!tasks.empty()) {
                tasks.pop();
                dropped++;
                slots.release();
            }
            stopping = true;
        }
        cv.notify_all();
        for (int i = 0; i < (int)workers.size(); i++) workers[i].join();
        workers.clear();
        return dropped;
    }

    ~Pool2() {                          // normal shutdown: finish what's queued
        {
            lock_guard<mutex> lock(m);
            stopping = true;
        }
        cv.notify_all();
        for (int i = 0; i < (int)workers.size(); i++) workers[i].join();
    }
};

mutex statsMutex;
int dbNow = 0, dbMax = 0, tasksRan = 0;

void dbTask() {
    {
        lock_guard<mutex> lock(statsMutex);
        dbNow++;
        if (dbNow > dbMax) dbMax = dbNow;
    }
    this_thread::sleep_for(chrono::microseconds(300));
    lock_guard<mutex> lock(statsMutex);
    dbNow--;
    tasksRan++;
}

void slowTask() {
    this_thread::sleep_for(chrono::milliseconds(20));
    lock_guard<mutex> lock(statsMutex);
    tasksRan++;
}

void quickTask() {
    lock_guard<mutex> lock(statsMutex);
    tasksRan++;
}

void run() {
    int accepted = 0;
    {
        Pool2 pool(6, 8, 2);
        for (int i = 0; i < 200; i++) {
            if (pool.trySubmitFor(dbTask, true, 1000)) accepted++;
        }
    }                                                   // destructor drains the queue
    assert(accepted == 200 && tasksRan == 200);
    assert(dbMax <= 2);                                 // never more than 2 DB tasks at once

    {
        Pool2 pool(1, 1, 1);
        assert(pool.trySubmitFor(slowTask, false, 10)); // takes the only slot for 20 ms
        assert(!pool.trySubmitFor(quickTask, false, 5));    // full: rejected after 5 ms
        assert(pool.submitOrRunHere(quickTask));        // full: ran on THIS thread instead
    }

    {
        Pool2 pool(1, 10, 1);
        for (int i = 0; i < 6; i++) pool.trySubmitFor(slowTask, false, 10);
        this_thread::sleep_for(chrono::milliseconds(5));  // the worker is busy with the first one
        int dropped = pool.shutdownNow();
        assert(dropped >= 4);                           // the queued ones never ran
    }
    cout << "Solution 2 OK: DB limit held at " << dbMax << ", timeouts reject, caller-runs, shutdownNow drops\n";
}

}  // namespace followups

// =====================================================================================
// SOLUTION 3 — advanced. Adds:
//  - trySubmitFor(task, timeout): a timed acquire, so callers can reject work instead of
//    waiting forever (return false -> e.g. HTTP 503 "try later");
//  - per-resource limits: tasks tagged "db" also take a permit from a second semaphore, so at
//    most dbLimit of them run at once although the pool has more threads;
//  - RAII permit guard, so the permit is returned even if the task throws.
// Read after Solution 2.
// =====================================================================================

// NEW IN THIS FILE (explained in BASICS.md):
//  - cv.wait_for with a predicate, returning false on timeout — BASICS §9
//  - an RAII guard class written by hand (like lock_guard, for a semaphore) — BASICS §3

namespace advanced {
class Semaphore {
    std::mutex m; std::condition_variable cv; int n;
public:
    explicit Semaphore(int n) : n(n) {}
    void acquire() { std::unique_lock lk(m); cv.wait(lk, [&] { return n > 0; }); --n; }
    bool try_acquire_for(std::chrono::milliseconds d) {
        std::unique_lock lk(m);
        if (!cv.wait_for(lk, d, [&] { return n > 0; })) return false;
        --n; return true;
    }
    void release() { { std::lock_guard lk(m); ++n; } cv.notify_one(); }
};

struct PermitGuard {                                     // releases on scope exit, even on throw
    Semaphore& s;
    explicit PermitGuard(Semaphore& s) : s(s) {}
    ~PermitGuard() { s.release(); }
    PermitGuard(const PermitGuard&) = delete;
    PermitGuard& operator=(const PermitGuard&) = delete;
};

class Pool {
    Semaphore slots, db;
    std::mutex m; std::condition_variable cv;
    std::queue<std::pair<std::function<void()>, bool>> q;  // (task, needsDb)
    bool stop = false;
    std::vector<std::thread> ws;
public:
    std::atomic<int> rejected{0}, failed{0};
    Pool(int threads, int maxInFlight, int dbLimit) : slots(maxInFlight), db(dbLimit) {
        for (int i = 0; i < threads; ++i) ws.emplace_back([this] {
            while (true) {
                std::pair<std::function<void()>, bool> item;
                {
                    std::unique_lock lk(m);
                    cv.wait(lk, [&] { return !q.empty() || stop; });
                    if (q.empty()) return;
                    item = std::move(q.front()); q.pop();
                }
                PermitGuard slot(slots);                  // returned however we leave this scope
                try {
                    if (item.second) { db.acquire(); PermitGuard g(db); item.first(); }
                    else item.first();
                } catch (...) { ++failed; }
            }
        });
    }
    ~Pool() { { std::lock_guard lk(m); stop = true; } cv.notify_all(); for (auto& w : ws) w.join(); }

    bool trySubmitFor(std::function<void()> f, bool needsDb, std::chrono::milliseconds timeout) {
        if (!slots.try_acquire_for(timeout)) { ++rejected; return false; }
        { std::lock_guard lk(m); q.push({std::move(f), needsDb}); }
        cv.notify_one();
        return true;
    }
};

void run() {
    std::atomic<int> dbNow{0}, dbMax{0}, ran{0};
    int accepted = 0;
    {
        Pool p(/*threads=*/6, /*maxInFlight=*/8, /*dbLimit=*/2);
        for (int i = 0; i < 400; ++i) {
            bool isDb = i % 3 == 0;
            bool ok = p.trySubmitFor([&, isDb] {
                if (isDb) {
                    int now = ++dbNow, seen = dbMax.load();
                    while (now > seen && !dbMax.compare_exchange_weak(seen, now)) {}
                    std::this_thread::sleep_for(std::chrono::microseconds(300));
                    --dbNow;
                } else {
                    std::this_thread::sleep_for(std::chrono::microseconds(100));
                }
                ++ran;
                if (ran % 97 == 0) throw std::runtime_error("boom");
            }, isDb, std::chrono::milliseconds(i < 200 ? 1000 : 0));   // second half: reject if full
            accepted += ok;
        }
        std::cout << "  (rejected " << p.rejected << " with a zero timeout)\n";
    }
    assert(ran == accepted);
    assert(dbMax <= 2);
    std::cout << "Solution 3 OK: " << accepted << " tasks ran, never more than " << dbMax
              << " DB tasks at once (limit 2)\n";
}
// Discuss: rejection policies — block the caller (Solution 1), fail fast or after a timeout
// (here), run the task on the caller's own thread (Java's CallerRunsPolicy: natural
// back-pressure), or drop the oldest queued task. A DB task waiting for a db permit still holds
// a worker thread: if most tasks are DB tasks, keep them in their own queue instead so other
// work isn't starved behind them (the "bulkhead" pattern).
}  // namespace advanced
