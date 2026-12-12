// Q11: A fixed-size thread pool: N worker threads share one queue of tasks.

// KEY LEARNING POINTS
//  - Creating a thread per task is slow (and thousands of threads thrash the CPU). A pool creates N
//    threads once; each loops: wait for a task, take it, run it, repeat.
//  - Take the task UNDER the lock, but RUN it OUTSIDE the lock. Running it under the lock would let
//    only one worker work at a time.
//  - Shutdown: set `stopping` under the lock, notify_all, join. Workers only exit once the queue is
//    empty, so no submitted task is lost.
//  - Interview follow-ups (exceptions, timeouts, reclaiming threads): problems/level3_system_coding/21_thread_pool_executor.cpp
#include <iostream>
#include <thread>
#include <mutex>
#include <condition_variable>
#include <queue>
#include <vector>
#include <functional>
#include <future>
#include <cassert>
using namespace std;

// =====================================================================================
// SOLUTION 1 — beginner-friendly. Read this first.
// Tasks are function<void()>, workers use while(...) cv.wait(lock), no templates or futures.
// =====================================================================================

// NEW IN THIS FILE (explained in BASICS.md):
//  - function<void()>: "any piece of code to run later" — BASICS §7
//  - starting threads on a member function: thread(&ThreadPool::workerLoop, this) — BASICS §8
//  - braces { } to unlock before running the task — BASICS §3
//  - bind(f, x): a function<void()> that calls f(x) later — BASICS §7

namespace advanced { void run(); }

class ThreadPool {
    vector<thread> workers;
    queue<function<void()>> tasks;
    mutex m;
    condition_variable cv;
    bool stopping;

    void workerLoop() {
        while (true) {
            function<void()> task;
            {
                unique_lock<mutex> lock(m);
                while (tasks.empty() && !stopping) cv.wait(lock);   // nothing to do: sleep
                if (tasks.empty()) return;                           // stopping and no work left
                task = tasks.front();
                tasks.pop();
            }                                                        // unlocked here...
            task();                                                  // ...so other workers can take tasks meanwhile
        }
    }

public:
    ThreadPool(int numThreads) {
        stopping = false;
        for (int i = 0; i < numThreads; i++) workers.push_back(thread(&ThreadPool::workerLoop, this));
    }

    void submit(function<void()> task) {
        lock_guard<mutex> lock(m);
        tasks.push(task);
        cv.notify_one();                                             // wake one sleeping worker
    }

    ~ThreadPool() {                                                  // finish queued tasks, then stop
        {
            lock_guard<mutex> lock(m);
            stopping = true;
        }
        cv.notify_all();
        for (int i = 0; i < (int)workers.size(); i++) workers[i].join();
    }
};

// ---------- demo ----------
int squares[10];                     // each task writes its own slot, so no lock is needed for it

void computeSquare(int i) { squares[i] = i * i; }

int main() {
    {
        ThreadPool pool(5);
        for (int i = 0; i < 10; i++) pool.submit(bind(computeSquare, i));   // bind: "computeSquare with i filled in"
    }                                // pool's destructor runs here and waits for all 10 tasks
    for (int i = 0; i < 10; i++) {
        assert(squares[i] == i * i);
        cout << "Task " << i << " -> " << squares[i] << "\n";
    }
    advanced::run();
}

// =====================================================================================
// SOLUTION 2 — advanced. submit() returns a future, so the caller gets each task's result
// (or the exception it threw). Read after Solution 1.
// =====================================================================================

// NEW IN THIS FILE (explained in BASICS.md):
//  - future, packaged_task — BASICS §17
//  - shared_ptr, std::move — BASICS §15
//  - templates and lambdas — BASICS §13, §14

namespace advanced {
class ThreadPool {
public:
    explicit ThreadPool(size_t n) {
        for (size_t i = 0; i < n; ++i)
            workers_.emplace_back([this] { workerLoop(); });
    }

    ~ThreadPool() {
        { std::lock_guard<std::mutex> lk(m_); stopping_ = true; }
        cv_.notify_all();
        for (auto& w : workers_) w.join();
    }

    // packaged_task is move-only but std::function needs a copyable callable, hence the shared_ptr.
    template <typename F>
    auto submit(F f) -> std::future<decltype(f())> {
        using R = decltype(f());
        auto task = std::make_shared<std::packaged_task<R()>>(std::move(f));
        std::future<R> fut = task->get_future();
        {
            std::lock_guard<std::mutex> lk(m_);
            tasks_.emplace([task] { (*task)(); });
        }
        cv_.notify_one();
        return fut;
    }

private:
    void workerLoop() {
        for (;;) {
            std::function<void()> job;
            {
                std::unique_lock<std::mutex> lk(m_);
                cv_.wait(lk, [&] { return stopping_ || !tasks_.empty(); });
                if (stopping_ && tasks_.empty()) return;
                job = std::move(tasks_.front()); tasks_.pop();
            }
            job();
        }
    }

    std::vector<std::thread> workers_;
    std::queue<std::function<void()>> tasks_;
    std::mutex m_;
    std::condition_variable cv_;
    bool stopping_ = false;
};

void run() {
    ThreadPool pool(5);
    std::vector<std::future<int>> results;
    for (int i = 0; i < 10; ++i)
        results.push_back(pool.submit([i] { return i * i; }));
    int sum = 0;
    for (auto& r : results) sum += r.get();          // get() waits for that task's result
    std::cout << "[advanced] sum of squares via futures: " << sum << "\n";
}
}  // namespace advanced
