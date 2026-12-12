// Q8: Producer–consumer with a bounded blocking queue (one mutex + two condition variables).
// Producers block when the buffer is full, consumers block when it's empty. close() lets
// consumers exit cleanly once everything has been consumed.

// KEY LEARNING POINTS
//  - Condition variable recipe: lock the mutex, `while (not ready) cv.wait(lock);`, act, notify.
//    wait() RELEASES the mutex while sleeping and RE-TAKES it before returning.
//  - Always wait in a while loop (or with a predicate): threads can wake up for no reason
//    (spurious wakeups), or another thread can take the item between the notify and your wake-up.
//  - Two CVs (notFull / notEmpty) so each notify wakes a thread that can actually make progress.
//  - Shutdown: close() + notify_all, and pop() returns false once the queue is closed AND empty.
//  - The full interview version: problems/level2_synchronization/08_bounded_blocking_queue.cpp
#include <iostream>
#include <thread>
#include <mutex>
#include <condition_variable>
#include <queue>
#include <optional>
#include <vector>
#include <atomic>
#include <cassert>
using namespace std;

// =====================================================================================
// SOLUTION 1 — beginner-friendly. Read this first.
// A queue of ints, while(...) cv.wait(lock), simple names. This is what to write in an interview.
// =====================================================================================

// NEW IN THIS FILE (explained in BASICS.md):
//  - condition_variable: wait / notify_one / notify_all — BASICS §5
//  - unique_lock (cv.wait needs it, lock_guard won't do) — BASICS §4
//  - queue: push / front / pop — BASICS §10

namespace advanced { void run(); }

class BoundedQueue {
    queue<int> items;
    int capacity;
    bool closed;
    mutex m;
    condition_variable notFull;     // producers sleep here when the queue is full
    condition_variable notEmpty;    // consumers sleep here when the queue is empty

public:
    BoundedQueue(int capacity) {
        this->capacity = capacity;
        closed = false;
    }

    void push(int item) {
        unique_lock<mutex> lock(m);
        while ((int)items.size() == capacity) notFull.wait(lock);   // full: sleep until a pop
        items.push(item);
        notEmpty.notify_one();                                      // wake one sleeping consumer
    }

    // Puts the next item in `item` and returns true, or returns false when closed and empty.
    bool pop(int& item) {
        unique_lock<mutex> lock(m);
        while (items.empty() && !closed) notEmpty.wait(lock);       // empty: sleep until a push or close
        if (items.empty()) return false;                            // closed and nothing left
        item = items.front();
        items.pop();
        notFull.notify_one();                                       // wake one sleeping producer
        return true;
    }

    void close() {                                                  // "no more items are coming"
        lock_guard<mutex> lock(m);
        closed = true;
        notEmpty.notify_all();                                      // wake ALL consumers so they can exit
    }
};

// ---------- demo ----------
BoundedQueue buffer(10);
mutex printMutex;
atomic<int> totalConsumed(0);

void producer() {
    for (int i = 0; i < 100; i++) buffer.push(i);
    buffer.close();
}

void consumer(int id) {
    int item, count = 0;
    while (buffer.pop(item)) count++;
    totalConsumed += count;
    lock_guard<mutex> lock(printMutex);
    cout << "Consumer " << id << " consumed " << count << " items\n";
}

int main() {
    thread p(producer);
    thread c0(consumer, 0), c1(consumer, 1);
    p.join(); c0.join(); c1.join();
    assert(totalConsumed == 100);
    advanced::run();
}

// =====================================================================================
// SOLUTION 2 — advanced. The same queue as a template, with predicate waits and optional.
// Read after Solution 1.
// =====================================================================================

// NEW IN THIS FILE (explained in BASICS.md):
//  - templates and optional — BASICS §14
//  - std::move — BASICS §15
//  - cv.wait(lock, predicate) and lambdas — BASICS §5, §13

namespace advanced {
template <typename T>
class BoundedQueue {
public:
    explicit BoundedQueue(size_t cap) : cap_(cap) {}

    void push(T item) {
        std::unique_lock<std::mutex> lk(m_);
        notFull_.wait(lk, [&] { return q_.size() < cap_; });   // same as the while loop above
        q_.push(std::move(item));
        notEmpty_.notify_one();
    }

    std::optional<T> pop() {                                    // empty optional = closed and drained
        std::unique_lock<std::mutex> lk(m_);
        notEmpty_.wait(lk, [&] { return !q_.empty() || closed_; });
        if (q_.empty()) return std::nullopt;
        T item = std::move(q_.front()); q_.pop();
        notFull_.notify_one();
        return item;
    }

    void close() {
        std::lock_guard<std::mutex> lk(m_);
        closed_ = true;
        notEmpty_.notify_all();
    }

private:
    std::mutex m_;
    std::condition_variable notFull_, notEmpty_;
    std::queue<T> q_;
    size_t cap_;
    bool closed_ = false;
};

void run() {
    BoundedQueue<int> buffer(10);
    std::thread producer([&] {
        for (int i = 0; i < 100; ++i) buffer.push(i);
        buffer.close();
    });
    std::vector<std::thread> consumers;
    for (int c = 0; c < 2; ++c) {
        consumers.emplace_back([&, c] {
            int count = 0;
            while (auto item = buffer.pop()) ++count;
            std::lock_guard<std::mutex> lk(printMutex);
            std::cout << "[advanced] Consumer " << c << " consumed " << count << " items\n";
        });
    }
    producer.join();
    for (auto& t : consumers) t.join();
}
}  // namespace advanced
