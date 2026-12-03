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
using namespace std;

// =====================================================================================
// SOLUTION 1 — beginner-friendly. Read this first.
// Plain classes, while(...) cv.wait(lock), simple names. This is what to write in an interview.
// =====================================================================================

// NEW IN THIS FILE (explained in BASICS.md):
//  - a semaphore built from a mutex and a CV — BASICS §16
//  - back-pressure: the caller waits instead of the queue growing — GLOSSARY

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
    advanced::run();
}

// =====================================================================================
// SOLUTION 2 — advanced. Adds:
//  - trySubmitFor(task, timeout): a timed acquire, so callers can reject work instead of
//    waiting forever (return false -> e.g. HTTP 503 "try later");
//  - per-resource limits: tasks tagged "db" also take a permit from a second semaphore, so at
//    most dbLimit of them run at once although the pool has more threads;
//  - RAII permit guard, so the permit is returned even if the task throws.
// Read after Solution 1.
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
    std::cout << "Solution 2 OK: " << accepted << " tasks ran, never more than " << dbMax
              << " DB tasks at once (limit 2)\n";
}
// Discuss: rejection policies — block the caller (Solution 1), fail fast or after a timeout
// (here), run the task on the caller's own thread (Java's CallerRunsPolicy: natural
// back-pressure), or drop the oldest queued task. A DB task waiting for a db permit still holds
// a worker thread: if most tasks are DB tasks, keep them in their own queue instead so other
// work isn't starved behind them (the "bulkhead" pattern).
}  // namespace advanced
