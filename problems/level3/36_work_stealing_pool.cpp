// Work-Stealing Thread Pool
// A normal thread pool (concepts/11) has ONE shared queue, so every submit and every take
// fights over one lock. A work-stealing pool gives each worker its OWN deque (double-ended
// queue):
//   - a worker pushes the tasks it creates onto the BACK of its own deque, and pops from the
//     BACK too (newest first: those tasks' data is still in this core's cache);
//   - a worker with nothing to do STEALS from the FRONT of another worker's deque (the oldest
//     task: usually the biggest chunk of work left, so one steal keeps it busy for a while).
// Owners and thieves work at opposite ends, so they rarely get in each other's way.
//
// Requirements: submit(task) from outside or from inside a running task; waitIdle() blocks
// until every task (including tasks created by tasks) has finished; clean shutdown.

// KEY LEARNING POINTS
//  - Where does a new task go? From a worker thread: its own deque (cheap, cache-friendly).
//    From outside: spread round-robin over the workers.
//  - Sleeping without losing wake-ups: an idle worker can't watch N deques at once, so we keep
//    one shared count of queued tasks, changed under one "sleep" mutex, and idle workers wait
//    on a CV for it to become non-zero. Every push bumps it and notifies.
//  - "Finished" is not "all deques empty": a running task may still create more work. Track
//    `pending` = submitted but not finished (the in-flight count from the web crawler, problem 18).
//  - Real pools (Java's ForkJoinPool, TBB, Go's scheduler) use a LOCK-FREE deque (Chase–Lev).
//    Here each deque has a small mutex: same design, much easier to get right in an interview.
#include <iostream>
#include <thread>
#include <mutex>
#include <condition_variable>
#include <deque>
#include <vector>
#include <functional>
#include <atomic>
#include <memory>
#include <future>
#include <random>
#include <cassert>
#include <chrono>
using namespace std;

// =====================================================================================
// SOLUTION 1 — the simplest version. Read this first.
// Plain code, one mutex, nothing fancy. Solution 2 adds the follow-ups an interviewer asks next.
// =====================================================================================

namespace followups { void run(); }
namespace advanced { void run(); }

// NEW IN THIS FILE (explained in BASICS.md):
//  - vector<deque<int>>: one deque of tasks per worker — BASICS §10
//  - deque: push_back / pop_back at one end, pop_front at the other — BASICS §10

// The simplest work-stealing pool: every worker has its OWN deque of tasks, but one mutex
// protects all of them (simple and correct). A worker takes from the BACK of its own deque;
// when that's empty it steals from the FRONT of another worker's deque. Tasks here are just
// numbers. Solution 2 gives each deque its own lock and lets running tasks submit new ones.
class WorkStealingPool {
    vector<deque<int>> queues;      // queues[w] = tasks waiting for worker w
    vector<thread> workers;
    mutex m;
    condition_variable cv;
    int pending;                    // tasks submitted but not finished yet
    bool stopping;

    // Find a task for worker `me`. Call only while holding the lock.
    bool takeTask(int me, int& task) {
        if (!queues[me].empty()) {                  // my own deque first, newest task
            task = queues[me].back();
            queues[me].pop_back();
            return true;
        }
        for (int other = 0; other < (int)queues.size(); other++) {
            if (other != me && !queues[other].empty()) {
                task = queues[other].front();       // steal someone else's OLDEST task
                queues[other].pop_front();
                steals++;
                return true;
            }
        }
        return false;
    }

    void workerLoop(int me) {
        while (true) {
            int task;
            {
                unique_lock<mutex> lock(m);
                while (!takeTask(me, task)) {       // nothing anywhere: sleep, or quit if stopping
                    if (stopping) return;
                    cv.wait(lock);
                }
            }
            runTask(me, task);                      // the work itself, without the lock
            {
                lock_guard<mutex> lock(m);
                pending--;
                if (pending == 0) cv.notify_all();  // wake waitAll()
            }
        }
    }

public:
    int steals = 0;                                 // only changed while holding the lock
    vector<int> ranBy;                              // ranBy[task] = worker that ran it (for the test)

    WorkStealingPool(int numWorkers, int numTasks) : queues(numWorkers), ranBy(numTasks, -1) {
        pending = 0;
        stopping = false;
        for (int w = 0; w < numWorkers; w++) workers.push_back(thread(&WorkStealingPool::workerLoop, this, w));
    }

    void submit(int worker, int task) {             // put a task on one worker's deque
        lock_guard<mutex> lock(m);
        queues[worker].push_back(task);
        pending++;
        cv.notify_all();                            // ANY idle worker may steal it, so wake them all
    }

    void waitAll() {                                // block until every task has finished
        unique_lock<mutex> lock(m);
        while (pending > 0) cv.wait(lock);
    }

    void runTask(int me, int task) {
        this_thread::sleep_for(chrono::microseconds(200));    // pretend to work
        ranBy[task] = me;                           // each task has its own slot: no lock needed
    }

    ~WorkStealingPool() {
        {
            lock_guard<mutex> lock(m);
            stopping = true;
        }
        cv.notify_all();
        for (int i = 0; i < (int)workers.size(); i++) workers[i].join();
    }
};

// ---------- test ----------
int main() {
    WorkStealingPool pool(4, 400);
    for (int t = 0; t < 400; t++) pool.submit(0, t);   // ALL tasks on worker 0: the others must steal
    pool.waitAll();
    int ranByOthers = 0;
    for (int t = 0; t < 400; t++) {
        assert(pool.ranBy[t] != -1);                // every task ran
        if (pool.ranBy[t] != 0) ranByOthers++;
    }
    cout << "Solution 1 OK: " << ranByOthers << " of 400 tasks were stolen by other workers\n";
    followups::run();
    advanced::run();
}

// =====================================================================================
// SOLUTION 2 — the follow-ups. Solution 1 again, extended with the questions an interviewer
// asks next. Each FOLLOW-UP block says what is asked, why it matters, and what we propose.
// Read after Solution 1.
// =====================================================================================

// FOLLOW-UP 1: "One lock for all deques means workers still fight over it."
// What we propose: each deque gets its OWN mutex. A worker usually touches only its own deque,
//   so locks are rarely contended; a thief locks just the victim's deque.
//
// FOLLOW-UP 2: "Running tasks create more tasks (divide and conquer). Where do those go?"
// What we propose: onto the CREATING worker's own deque (it's warm in that core's cache).
//   A thread_local variable lets submit() know which worker is calling it.
//
// FOLLOW-UP 3: "How does an idle worker sleep without missing new work in other deques?"
// What we propose: one shared count of queued tasks, changed under one 'sleep' mutex, and a
//   condition variable on it. Every submit increments it and notifies.
//
// FOLLOW-UP 4: "When is everything finished?" Not when the deques are empty — a running task may
//   still submit more. Track `pending` = submitted but not finished; waitIdle() waits for 0.
//
// FOLLOW-UP 5: "Lock-free?" (explain) The Chase–Lev deque: the owner pushes and pops without
//   locks; only stealing the last item needs a compare-and-swap. Solution 3 also shows waiting
//   for a sub-task without blocking the worker.

namespace followups {

// NEW IN THIS FILE (explained in BASICS.md):
//  - deque: push_back / pop_back at one end, pop_front at the other — BASICS §10
//  - bind(f, a, b): a function<void()> that calls f(a, b) later — BASICS §7
//  - thread_local: each thread's own "which worker am I?" — BASICS §20
//  - unique_ptr to hold mutexes in a vector (a mutex can't be copied or moved) — BASICS §15

thread_local int myWorkerIndex = -1;          // -1 = not a pool thread

class WorkStealingPool {
    struct WorkerQueue {
        mutex m;
        deque<function<void()>> tasks;
    };
    vector<unique_ptr<WorkerQueue>> queues;   // one per worker
    vector<thread> workers;

    mutex sleepMutex;                          // guards queuedCount, pending, stopping
    condition_variable workAvailable;          // idle workers sleep here
    condition_variable allDone;                // waitIdle() sleeps here
    int queuedCount;                           // tasks sitting in deques
    int pending;                               // tasks submitted but not finished
    bool stopping;
    int nextQueue;                             // round-robin for outside submits

public:
    atomic<int> steals;

    WorkStealingPool(int n) {
        queuedCount = 0; pending = 0; stopping = false; nextQueue = 0; steals = 0;
        for (int i = 0; i < n; i++) queues.push_back(make_unique<WorkerQueue>());
        for (int i = 0; i < n; i++) workers.push_back(thread(&WorkStealingPool::workerLoop, this, i));
    }

    void submit(function<void()> task) {
        {
            lock_guard<mutex> lock(sleepMutex);
            pending++;
            int target;
            if (myWorkerIndex >= 0) target = myWorkerIndex;          // from inside: my own deque
            else target = nextQueue++ % (int)queues.size();          // from outside: round-robin
            lock_guard<mutex> qlock(queues[target]->m);              // always sleepMutex FIRST, then a deque
            queues[target]->tasks.push_back(task);
            queuedCount++;                     // still holding sleepMutex, so a worker that grabs the
        }                                      // task can't decrement before this increment happens
        workAvailable.notify_one();
    }

    void waitIdle() {
        unique_lock<mutex> lock(sleepMutex);
        while (pending > 0) allDone.wait(lock);
    }

    ~WorkStealingPool() {
        waitIdle();
        {
            lock_guard<mutex> lock(sleepMutex);
            stopping = true;
        }
        workAvailable.notify_all();
        for (int i = 0; i < (int)workers.size(); i++) workers[i].join();
    }

private:
    // Try my own deque (back), then everyone else's (front). Returns false if all were empty.
    bool findTask(int me, function<void()>& task) {
        {
            lock_guard<mutex> lock(queues[me]->m);
            if (!queues[me]->tasks.empty()) {
                task = queues[me]->tasks.back();
                queues[me]->tasks.pop_back();
                return true;
            }
        }
        int n = queues.size();
        for (int k = 1; k < n; k++) {
            int victim = (me + k) % n;
            lock_guard<mutex> lock(queues[victim]->m);
            if (!queues[victim]->tasks.empty()) {
                task = queues[victim]->tasks.front();   // steal the OLDEST task
                queues[victim]->tasks.pop_front();
                steals++;
                return true;
            }
        }
        return false;
    }

    void workerLoop(int me) {
        myWorkerIndex = me;
        while (true) {
            function<void()> task;
            if (findTask(me, task)) {
                {
                    lock_guard<mutex> lock(sleepMutex);
                    queuedCount--;
                }
                task();                                  // run with no lock held
                lock_guard<mutex> lock(sleepMutex);
                pending--;
                if (pending == 0) allDone.notify_all();
                continue;
            }
            // Nothing found anywhere: sleep until something is queued (or we're stopping).
            unique_lock<mutex> lock(sleepMutex);
            while (queuedCount == 0 && !stopping) workAvailable.wait(lock);
            if (stopping && queuedCount == 0) return;
            // else: a task was queued; loop and look for it
        }
    }
};

// ---------- test ----------
// Parallel sum of 1..N by divide and conquer: each task splits its range in two and submits
// both halves FROM INSIDE the pool, so all work starts on one worker and must be stolen.
WorkStealingPool* pool;
atomic<long long> total(0);

void sumRange(long long lo, long long hi) {      // sums lo..hi-1
    if (hi - lo <= 1000) {
        long long s = 0;
        for (long long x = lo; x < hi; x++) s += x;
        total += s;
        return;
    }
    long long mid = (lo + hi) / 2;
    pool->submit(bind(sumRange, lo, mid));       // bind: "call sumRange(lo, mid) later"
    pool->submit(bind(sumRange, mid, hi));
}

void run() {
    pool = new WorkStealingPool(4);
    const long long N = 1000000;
    pool->submit(bind(sumRange, 0, N + 1));
    pool->waitIdle();
    assert(total == N * (N + 1) / 2);
    cout << "Solution 2 OK: " << pool->steals << " tasks stolen\n";
    delete pool;
}
}  // namespace followups

// =====================================================================================
// SOLUTION 3 — advanced. Same design with idiomatic C++, plus:
//  - thieves use try_lock and pick a random victim, so they never queue up behind a busy deque;
//  - submit returns a future, and tasks can wait for sub-tasks WITHOUT blocking a worker
//    ("help while waiting": run other tasks until the result is ready, else 4 workers all
//    waiting on children would deadlock the pool).
// Read after Solution 2.
// =====================================================================================

// NEW IN THIS FILE (explained in BASICS.md):
//  - packaged_task / future — BASICS §17
//  - try_lock — BASICS §16
//  - mt19937 random numbers — BASICS "Small extras"

namespace advanced {
class Pool {
    struct Q { std::mutex m; std::deque<std::function<void()>> d; };
    std::vector<std::unique_ptr<Q>> qs;
    std::vector<std::thread> ws;
    std::mutex sm; std::condition_variable cv;
    int queued = 0; bool stop = false;
    std::atomic<unsigned> rr{0};
    static thread_local int self;
    static thread_local Pool* owner;

    void push(std::function<void()> f) {
        int t = (owner == this && self >= 0) ? self : int(rr++ % qs.size());
        { std::lock_guard lk(sm); std::lock_guard q(qs[t]->m); qs[t]->d.push_back(std::move(f)); ++queued; }
        cv.notify_one();
    }
    bool tryRunOne(int me, std::mt19937& rng) {
        std::function<void()> f;
        if (me >= 0) {
            std::lock_guard lk(qs[me]->m);
            if (!qs[me]->d.empty()) { f = std::move(qs[me]->d.back()); qs[me]->d.pop_back(); }
        }
        for (int tries = 0; !f && tries < 2 * (int)qs.size(); ++tries) {
            int v = int(rng() % qs.size());
            if (v == me) continue;
            std::unique_lock lk(qs[v]->m, std::try_to_lock);     // busy? try someone else
            if (lk.owns_lock() && !qs[v]->d.empty()) { f = std::move(qs[v]->d.front()); qs[v]->d.pop_front(); ++steals; }
        }
        if (!f) {                                                  // random tries failed: sweep all
            for (size_t v = 0; !f && v < qs.size(); ++v) {
                std::lock_guard lk(qs[v]->m);
                if (!qs[v]->d.empty()) { f = std::move(qs[v]->d.front()); qs[v]->d.pop_front(); }
            }
        }
        if (!f) return false;
        { std::lock_guard lk(sm); --queued; }
        f();
        return true;
    }
public:
    std::atomic<int> steals{0};
    explicit Pool(int n) {
        for (int i = 0; i < n; ++i) qs.push_back(std::make_unique<Q>());
        for (int i = 0; i < n; ++i) ws.emplace_back([this, i] {
            self = i; owner = this;
            std::mt19937 rng(i + 1);
            while (true) {
                if (tryRunOne(i, rng)) continue;
                std::unique_lock lk(sm);
                cv.wait(lk, [&] { return queued > 0 || stop; });
                if (stop && queued == 0) return;
            }
        });
    }
    ~Pool() { { std::lock_guard lk(sm); stop = true; } cv.notify_all(); for (auto& w : ws) w.join(); }

    template <class F>
    auto submit(F f) -> std::future<decltype(f())> {
        auto task = std::make_shared<std::packaged_task<decltype(f())()>>(std::move(f));
        auto fut = task->get_future();
        push([task] { (*task)(); });
        return fut;
    }
    // Wait for a future, running other tasks meanwhile instead of blocking this worker.
    template <class T>
    T await(std::future<T>& fut) {
        std::mt19937 rng(12345);
        int me = (owner == this) ? self : -1;
        while (fut.wait_for(std::chrono::seconds(0)) != std::future_status::ready)
            if (!tryRunOne(me, rng)) std::this_thread::yield();
        return fut.get();
    }
};
thread_local int Pool::self = -1;
thread_local Pool* Pool::owner = nullptr;

long long fib(Pool& p, int n) {                  // deliberately tiny tasks: lots of stealing
    if (n < 15) { long long a = 0, b = 1; for (int i = 0; i < n; ++i) { long long c = a + b; a = b; b = c; } return a; }
    auto left = p.submit([&p, n] { return fib(p, n - 1); });
    long long right = fib(p, n - 2);
    return right + p.await(left);
}

void run() {
    Pool p(4);
    auto f = p.submit([&p] { return fib(p, 25); });
    long long r = p.await(f);
    assert(r == 75025);
    std::cout << "Solution 3 OK: fib(25) = " << r << " with " << p.steals << " random steals\n";
}
// Discuss: why newest-first for the owner and oldest-first for thieves (cache locality vs big
// chunks); why a naive "future.get() inside a task" can deadlock a fixed-size pool (all workers
// blocked on children nobody runs) and how await() avoids it; and the Chase–Lev deque, where
// the owner's push/pop are lock-free and only a steal of the LAST item needs a CAS.
}  // namespace advanced
