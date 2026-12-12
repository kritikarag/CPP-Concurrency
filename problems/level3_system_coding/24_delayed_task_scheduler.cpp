// Delayed / scheduled task executor.
// schedule(task, delay) runs the task after `delay`; tasks run in deadline order.
// Core: a min-heap by deadline + one condition variable, waiting until the earliest deadline.
// The subtle case: a new task with an EARLIER deadline arrives while the consumer is asleep
// waiting for a later one — push() must notify so it wakes and recomputes.
//
// Three versions, simplest first:
//   Solution 1: a DelayedQueue with push/pop, and main starts a producer and a consumer thread
//               (the same shape as the bounded blocking queue, problem 8).
//   Solution 2: a Scheduler class that starts its own background thread and runs functions.
//   Solution 3: advanced C++ (FIFO for equal deadlines, lambdas, move).
#include <iostream>
#include <thread>
#include <mutex>
#include <condition_variable>
#include <chrono>
#include <functional>
#include <string>
#include <vector>
#include <queue>
#include <cassert>
using namespace std;

// =====================================================================================
// SOLUTION 1 — beginner-friendly. Read this first.
// Like the bounded queue: push() and pop(), with main starting a producer and a consumer.
// =====================================================================================

// NEW IN THIS FILE (explained in BASICS.md):
//  - priority_queue of pairs with greater<>: smallest (earliest) on top — BASICS §10
//  - cv.wait_for(lock, time): sleep for a while OR until a notify — BASICS §9
//  - chrono::steady_clock and duration_cast, wrapped in nowMs() so the rest is plain numbers — BASICS §9

namespace followups { void run(); }
namespace advanced { void run(); }

// Milliseconds since the program started: a plain number is easier to read than chrono types.
chrono::steady_clock::time_point startTime = chrono::steady_clock::now();
long long nowMs() {
    return chrono::duration_cast<chrono::milliseconds>(chrono::steady_clock::now() - startTime).count();
}

class DelayedQueue {
    // Each entry is (dueTime, taskId). greater<> turns the priority_queue into a MIN-heap,
    // so the task with the SMALLEST due time is always on top.
    priority_queue<pair<long long, int>, vector<pair<long long, int>>, greater<pair<long long, int>>> tasks;
    bool closed;
    mutex m;
    condition_variable cv;

public:
    DelayedQueue() {
        closed = false;
    }

    // Called by the producer: "run task `taskId` after `delayMs` milliseconds".
    void push(int taskId, int delayMs) {
        lock_guard<mutex> lock(m);
        tasks.push(make_pair(nowMs() + delayMs, taskId));
        cv.notify_one();        // the new task may be due EARLIER than the one pop() is waiting for
    }

    // Called by the consumer. Waits until the earliest task is due, then gives it back.
    // Returns false when the queue is closed and empty: time to stop.
    bool pop(int& taskId) {
        unique_lock<mutex> lock(m);
        while (true) {
            if (tasks.empty()) {
                if (closed) return false;          // nothing left and nothing coming
                cv.wait(lock);                     // sleep until push() or close()
                continue;                          // woke up: check everything again
            }
            long long due = tasks.top().first;
            long long now = nowMs();
            if (now < due) {                       // earliest task isn't due yet
                cv.wait_for(lock, chrono::milliseconds(due - now));   // sleep till then, or a push
                continue;                          // woke up: the earliest task may have changed
            }
            taskId = tasks.top().second;           // due now: hand it out
            tasks.pop();
            return true;
        }
    }

    void close() {                                 // "no more tasks are coming"
        lock_guard<mutex> lock(m);
        closed = true;
        cv.notify_all();
    }
};

DelayedQueue q;
vector<int> runOrder;                              // only the consumer writes this

void producer() {
    q.push(1, 300);                                // task 1: run at ~300 ms
    q.push(2, 100);                                // task 2: run at ~100 ms
    this_thread::sleep_for(chrono::milliseconds(50));
    q.push(3, 100);                                // task 3: pushed at 50 ms, run at ~150 ms
    q.close();
}

void consumer() {
    int taskId;
    while (q.pop(taskId)) {                        // blocks until a task is due
        cout << "running task " << taskId << " at " << nowMs() << " ms\n";
        runOrder.push_back(taskId);
    }
}

int main() {
    thread p(producer);
    thread c(consumer);
    p.join();
    c.join();
    assert(runOrder.size() == 3 && runOrder[0] == 2 && runOrder[1] == 3 && runOrder[2] == 1);
    cout << "Solution 1 OK: order 2, 3, 1\n";
    followups::run();
    advanced::run();
}

// =====================================================================================
// SOLUTION 2 — the follow-ups. Solution 1 again, extended with the questions an interviewer
// asks next. Each FOLLOW-UP block says what is asked, why it matters, and what we propose.
// Read after Solution 1.
// =====================================================================================

// FOLLOW-UP 1: "Callers shouldn't manage threads. Give me schedule(job, delay) and that's it."
// Why they ask: Solution 1 needs main to start the consumer thread and run each task itself.
// What we propose: a Scheduler class that starts its own background thread in the constructor
//   and joins it in stop(). Tasks are function<void()>, so any code can be scheduled.
//
// FOLLOW-UP 2: "A new task is due EARLIER than the one the thread is sleeping for."
// What we propose: schedule() notifies; the background thread wakes, looks at the top of the
//   heap again and recomputes how long to sleep (wait_until the new earliest deadline).
//
// FOLLOW-UP 3: "A task takes 5 seconds. What happens to the tasks due meanwhile?"
// What we propose: the task runs WITHOUT the lock, so schedule() never blocks behind it — but
//   with one background thread, the next due task still waits. The real fix is to split the
//   roles: one timer thread decides WHEN, and hands due tasks to a thread pool that runs them.
//
// FOLLOW-UP 4: "Shutdown." stop() sets a flag, notifies, and joins; tasks not yet due are
//   dropped. (Solution 3 also keeps tasks with the same deadline in FIFO order.)

namespace followups {

// NEW IN THIS FILE (explained in BASICS.md):
//  - priority_queue with a custom comparator (earliest first) — BASICS §10
//  - cv.wait_until(lock, time): sleep until a deadline OR a notify — BASICS §9
//  - thread(&Scheduler::dispatchLoop, this): a class starting its own thread — BASICS §8
//  - lock.unlock() / lock.lock() around running the task — BASICS §4

// A task and the time it should run.
struct ScheduledTask {
    chrono::steady_clock::time_point runAt;
    function<void()> job;
};

// priority_queue puts the LARGEST first, so "greater runAt" must count as "less important"
// to get the EARLIEST task on top.
// A comparator is a small struct whose operator() answers "should a come after b?" (BASICS §10).
struct EarliestFirst {
    bool operator()(const ScheduledTask& a, const ScheduledTask& b) const {
        return a.runAt > b.runAt;
    }
};

class Scheduler {
    priority_queue<ScheduledTask, vector<ScheduledTask>, EarliestFirst> tasks;
    mutex m;
    condition_variable cv;
    bool stopping;
    thread dispatcher;                  // one background thread that runs tasks when they're due

    void dispatchLoop() {
        unique_lock<mutex> lock(m);
        while (true) {
            if (tasks.empty()) {
                if (stopping) return;
                cv.wait(lock);          // nothing scheduled: sleep until schedule() or stop
                continue;
            }
            auto due = tasks.top().runAt;
            if (chrono::steady_clock::now() < due) {
                // Sleep until the earliest task is due. We may wake EARLY if a new task with
                // an even earlier time arrives (schedule() notifies us); the loop re-checks.
                cv.wait_until(lock, due);   // like cv.wait, but also wakes at time `due` (BASICS §9)
                continue;
            }
            ScheduledTask task = tasks.top();
            tasks.pop();
            lock.unlock();              // release while running the task... (BASICS §4)
            task.job();                 // run without the lock so schedule() isn't blocked
            lock.lock();                // ...and take it back before touching `tasks` again
        }
    }

public:
    Scheduler() {
        stopping = false;
        // Start a thread that runs this object's dispatchLoop() (BASICS §8).
        dispatcher = thread(&Scheduler::dispatchLoop, this);
    }

    void schedule(function<void()> job, int delayMs) {
        {
            lock_guard<mutex> lock(m);
            ScheduledTask t;
            t.runAt = chrono::steady_clock::now() + chrono::milliseconds(delayMs);
            t.job = job;
            tasks.push(t);
        }
        cv.notify_one();                // wake the dispatcher: this task might be the earliest now
    }

    ~Scheduler() {
        {
            lock_guard<mutex> lock(m);
            stopping = true;            // dispatcher finishes everything already scheduled
        }
        cv.notify_one();
        dispatcher.join();
    }
};

// ---------- test ----------
mutex orderMutex;
string order;
void taskA() { lock_guard<mutex> lock(orderMutex); order += 'A'; }
void taskB() { lock_guard<mutex> lock(orderMutex); order += 'B'; }
void taskC() { lock_guard<mutex> lock(orderMutex); order += 'C'; }

void run() {
    {
        Scheduler s;
        s.schedule(taskC, 300);
        s.schedule(taskA, 100);         // scheduled later but due EARLIER than C
        this_thread::sleep_for(chrono::milliseconds(20));
        s.schedule(taskB, 150);
        this_thread::sleep_for(chrono::milliseconds(400));
    }
    assert(order == "ABC");
    cout << "Solution 2 OK: order " << order << "\n";
}
}  // namespace followups

// =====================================================================================
// SOLUTION 3 — advanced. Same ideas with more idiomatic C++ (RAII helpers, lambdas,
// templates, std::optional) plus extra variants and follow-ups. Read after Solution 2.
// =====================================================================================

// NEW IN THIS FILE (explained in BASICS.md):
//  - a sequence number so tasks with the same deadline run in FIFO order
//  - lambdas and std::move — BASICS §13, §15

namespace advanced {
class DelayedScheduler {
    using Clock = std::chrono::steady_clock;
    struct Item { Clock::time_point due; uint64_t seq; std::function<void()> fn; };
    struct Later { bool operator()(const Item& a, const Item& b) const {
        return a.due != b.due ? a.due > b.due : a.seq > b.seq; } };   // ties: FIFO
    std::priority_queue<Item, std::vector<Item>, Later> heap;
    std::mutex m; std::condition_variable cv;
    uint64_t seq = 0; bool stopping = false;
    std::thread dispatcher;

    void run() {
        std::unique_lock lk(m);
        for (;;) {
            if (stopping && heap.empty()) return;
            if (heap.empty()) { cv.wait(lk); continue; }
            auto due = heap.top().due;
            if (Clock::now() < due) { cv.wait_until(lk, due); continue; }   // re-check: maybe an earlier task arrived
            auto fn = std::move(const_cast<Item&>(heap.top()).fn);
            heap.pop();
            lk.unlock();
            fn();                                   // never run user code under the lock
            lk.lock();
        }
    }
public:
    DelayedScheduler() : dispatcher([this] { run(); }) {}
    ~DelayedScheduler() { { std::lock_guard lk(m); stopping = true; } cv.notify_all(); dispatcher.join(); }
    void schedule(std::function<void()> fn, std::chrono::milliseconds delay) {
        { std::lock_guard lk(m); heap.push({Clock::now() + delay, seq++, std::move(fn)}); }
        cv.notify_one();
    }
};

void run() {
    std::mutex om; std::string order;
    auto rec = [&](char c) { return [&, c] { std::lock_guard lk(om); order += c; }; };
    {
        DelayedScheduler s;
        s.schedule(rec('C'), std::chrono::milliseconds(300));
        s.schedule(rec('A'), std::chrono::milliseconds(100));   // earlier deadline arrives later
        std::this_thread::sleep_for(std::chrono::milliseconds(20));
        s.schedule(rec('B'), std::chrono::milliseconds(150));
        std::this_thread::sleep_for(std::chrono::milliseconds(400));
    }
    assert(order == "ABC");
    std::cout << "Order: " << order << "\nSolution 3 OK\n";
}
// Follow-ups: run tasks on a worker pool instead of the dispatcher thread; cancel(id)
// (lazy deletion with a cancelled set); recurring tasks (re-push with next deadline).
}  // namespace advanced
