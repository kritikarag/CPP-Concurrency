// Custom Reentrant Lock
// Build a lock that the thread ALREADY holding it can lock again without blocking itself
// (a plain std::mutex would deadlock: the thread waits for itself forever).
// Each lock() by the owner must be matched by an unlock(); the lock is only really released
// when the count gets back to zero. Other threads wait as usual.
//
// Where it comes up: a method that holds the lock calls another public method of the same
// class that also locks it, or a recursive function over a shared structure.

// KEY LEARNING POINTS
//  - Two pieces of state: WHO owns the lock (a thread id) and HOW MANY times they've locked it.
//  - unlock() by a thread that doesn't own the lock is a bug: throw (std::mutex just says
//    "undefined behaviour"; a good custom lock checks).
//  - std::recursive_mutex is the built-in version. Needing one is often a design smell: it
//    hides the question "what state is the object in when the inner call runs?". The usual
//    fix is a private unlocked helper (doWorkLocked) that public methods call while locked.
#include <iostream>
#include <thread>
#include <mutex>
#include <condition_variable>
#include <atomic>
#include <vector>
#include <stdexcept>
#include <functional>
#include <cassert>
using namespace std;

// =====================================================================================
// SOLUTION 1 — beginner-friendly. Read this first.
// Plain class, while(...) cv.wait(lock), simple names. This is what to write in an interview.
// =====================================================================================

// NEW IN THIS FILE (explained in BASICS.md):
//  - this_thread::get_id() and thread::id: "which thread am I?" — BASICS §20
//  - thread::id() with no argument means "no thread" — BASICS §20

namespace advanced { void run(); }

class ReentrantLock {
    mutex m;
    condition_variable cv;
    thread::id owner;               // thread holding the lock; thread::id() = nobody
    int count;                      // how many times the owner has locked it

public:
    ReentrantLock() { count = 0; }

    void lock() {
        unique_lock<mutex> guard(m);
        thread::id me = this_thread::get_id();
        if (owner == me) {          // I already hold it: just count one more
            count++;
            return;
        }
        while (count > 0) cv.wait(guard);   // someone else holds it: wait until free
        owner = me;
        count = 1;
    }

    bool tryLock() {                // lock if possible without waiting
        lock_guard<mutex> guard(m);
        thread::id me = this_thread::get_id();
        if (owner == me) { count++; return true; }
        if (count > 0) return false;
        owner = me;
        count = 1;
        return true;
    }

    void unlock() {
        lock_guard<mutex> guard(m);
        if (owner != this_thread::get_id()) throw runtime_error("unlock by a thread that doesn't own the lock");
        count--;
        if (count == 0) {           // fully released
            owner = thread::id();
            cv.notify_one();        // one waiter can now take it
        }
    }
};

// ---------- test ----------
ReentrantLock* rlock;
int counter = 0;                    // protected by rlock

void addRecursive(int depth) {      // locks again at every level of recursion
    rlock->lock();
    counter++;
    if (depth > 1) addRecursive(depth - 1);
    rlock->unlock();
}

void runWorker() { for (int i = 0; i < 1000; i++) addRecursive(3); }

bool threw = false;                 // set by unlockFromOtherThread
bool got = true;                    // set by tryLockFromOtherThread

void unlockFromOtherThread() {      // this thread doesn't own the lock, so unlock() must throw
    try {
        rlock->unlock();
    } catch (runtime_error&) {
        threw = true;
    }
}

void tryLockFromOtherThread() {     // must fail while main holds the lock
    got = rlock->tryLock();
}

int main() {
    rlock = new ReentrantLock();
    vector<thread> threads;
    for (int i = 0; i < 4; i++) threads.push_back(thread(runWorker));
    for (int i = 0; i < (int)threads.size(); i++) threads[i].join();
    assert(counter == 4 * 1000 * 3);

    // unlock from the wrong thread must throw
    rlock->lock();
    thread intruder(unlockFromOtherThread);
    intruder.join();
    assert(threw);
    // tryLock from another thread fails while we hold it
    thread other(tryLockFromOtherThread);
    other.join();
    assert(!got);
    rlock->unlock();
    delete rlock;
    cout << "Solution 1 OK\n";
    advanced::run();
}

// =====================================================================================
// SOLUTION 2 — advanced. Built on top of a real std::mutex plus an atomic owner, the way
// library recursive mutexes work: the owner's re-entry never touches the mutex at all.
// Also: usable with lock_guard / scoped_lock, and a fair (first-come first-served) variant.
// Read after Solution 1.
// =====================================================================================

// NEW IN THIS FILE (explained in BASICS.md):
//  - atomic<thread::id> — BASICS §6, §20
//  - naming methods lock()/unlock()/try_lock() makes the class work with lock_guard — BASICS §3

namespace advanced {
class RecursiveMutex {
    std::mutex m;                                  // the real lock
    std::atomic<std::thread::id> owner{};
    int count = 0;                                 // only touched by the owner
public:
    void lock() {
        auto me = std::this_thread::get_id();
        if (owner.load(std::memory_order_relaxed) == me) { ++count; return; }
        // Only I can write my own id into `owner`, so if it isn't me now, it won't
        // suddenly become me: a relaxed read is enough for this check.
        m.lock();
        owner.store(me, std::memory_order_relaxed);
        count = 1;
    }
    bool try_lock() {
        auto me = std::this_thread::get_id();
        if (owner.load(std::memory_order_relaxed) == me) { ++count; return true; }
        if (!m.try_lock()) return false;
        owner.store(me, std::memory_order_relaxed);
        count = 1;
        return true;
    }
    void unlock() {
        if (owner.load(std::memory_order_relaxed) != std::this_thread::get_id())
            throw std::runtime_error("not the owner");
        if (--count == 0) {
            owner.store(std::thread::id(), std::memory_order_relaxed);
            m.unlock();                            // the mutex's unlock publishes our writes
        }
    }
};

// Fair version: tickets (as in the party bathroom, problem 11), so waiters get the lock in
// arrival order instead of whoever the OS happens to wake first.
class FairReentrantLock {
    std::mutex m; std::condition_variable cv;
    std::thread::id owner{}; int count = 0;
    unsigned long nextTicket = 0, nowServing = 0;
public:
    void lock() {
        std::unique_lock lk(m);
        auto me = std::this_thread::get_id();
        if (owner == me) { ++count; return; }
        unsigned long my = nextTicket++;
        cv.wait(lk, [&] { return my == nowServing && count == 0; });
        owner = me; count = 1;
    }
    void unlock() {
        std::lock_guard lk(m);
        if (owner != std::this_thread::get_id()) throw std::runtime_error("not the owner");
        if (--count == 0) { owner = {}; ++nowServing; cv.notify_all(); }
    }
};

template <class Lock>
int hammer(Lock& l) {
    int value = 0;
    std::vector<std::thread> ts;
    std::function<void(int)> nested = [&](int d) {
        std::lock_guard g(l);                      // RAII works because of lock()/unlock()
        ++value;
        if (d > 1) nested(d - 1);
    };
    for (int t = 0; t < 4; ++t) ts.emplace_back([&] { for (int i = 0; i < 1000; ++i) nested(4); });
    for (auto& t : ts) t.join();
    return value;
}

void run() {
    RecursiveMutex a; FairReentrantLock b;
    assert(hammer(a) == 16000);
    assert(hammer(b) == 16000);
    std::cout << "Solution 2 OK: recursive mutex on std::mutex, and a fair ticket version\n";
}
// Discuss: what about a condition variable with a reentrant lock? cv.wait must release the lock
// COMPLETELY (all `count` levels) and restore the count afterwards — std::condition_variable_any
// with std::recursive_mutex only releases one level, which is one more reason to avoid them.
}  // namespace advanced
