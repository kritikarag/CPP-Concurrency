// Deadlock Simulation and Detection
// Part 1 (simulation): two threads take two locks in opposite orders. Run long enough and
// each holds one lock while waiting for the other, forever. (concepts/06 shows the real hang.)
// Part 2 (detection): build a lock manager that NOTICES the deadlock instead of hanging.
// Before a thread goes to sleep waiting for a lock, the manager checks: "if I let this thread
// wait, is there now a cycle of threads each waiting for the next?" If yes, refuse: lock()
// returns false, and the caller backs off (releases what it holds) and retries.
//
// The tool is a WAIT-FOR GRAPH: an arrow T1 -> T2 means "thread T1 is waiting for a lock
// that T2 holds". A deadlock is exactly a cycle in this graph.

// KEY LEARNING POINTS
//  - In this lock manager a thread waits for at most ONE lock at a time, so each thread has at
//    most one outgoing arrow. Finding a cycle is then just "follow the arrows from the lock's
//    owner; if you come back to me, it's a cycle" — no general graph search needed.
//  - Detection vs prevention: lock ordering (concepts/06, problem 10) PREVENTS deadlock by
//    making cycles impossible. Detection lets cycles start, spots them, and breaks them by
//    choosing a victim. Databases do detection; most application code does prevention.
//  - Solution 2 detects POTENTIAL deadlocks that didn't happen this run: it records the order
//    in which locks are taken and warns if two orders conflict. Linux's lockdep and
//    ThreadSanitizer's "lock-order-inversion" warning do exactly this.
#include <iostream>
#include <thread>
#include <mutex>
#include <condition_variable>
#include <unordered_map>
#include <unordered_set>
#include <vector>
#include <string>
#include <atomic>
#include <cassert>
#include <chrono>
#include <functional>
#include <map>
#include <set>
#include <deque>
#include <random>
#include <stdexcept>
#include <algorithm>
using namespace std;

// =====================================================================================
// SOLUTION 1 — beginner-friendly. Read this first.
// One mutex guards the whole lock table; while(...) cv.wait(lock); simple names.
// =====================================================================================

// NEW IN THIS FILE (explained in BASICS.md and GLOSSARY.md):
//  - a wait-for graph stored as two maps: owner[lock] and waitingFor[thread] — GLOSSARY
//  - unordered_map lookups with find()/count() — BASICS §10

namespace followups { void run(); }
namespace advanced { void run(); }

class LockManager {
    mutex m;
    condition_variable cv;
    unordered_map<int, int> owner;          // lockId -> threadId holding it (absent = free)
    unordered_map<int, int> waitingFor;     // threadId -> lockId it's waiting for (absent = not waiting)

    // Would `me` waiting for `lockId` close a cycle? Follow: lock's owner -> what the owner
    // waits for -> that lock's owner -> ... If we reach `me`, every thread on the path waits
    // on the next one and the last waits on me: deadlock.
    bool wouldDeadlock(int me, int lockId) {
        int lock = lockId;
        while (owner.count(lock)) {
            int holder = owner[lock];
            if (holder == me) return true;
            if (!waitingFor.count(holder)) return false;   // holder is running: it'll finish
            lock = waitingFor[holder];
        }
        return false;                                       // reached a free lock
    }

public:
    int deadlocksDetected = 0;

    // Returns true once the lock is held, false if waiting would deadlock.
    bool lock(int me, int lockId) {
        unique_lock<mutex> guard(m);
        while (owner.count(lockId)) {                        // someone else holds it
            if (wouldDeadlock(me, lockId)) {
                deadlocksDetected++;
                return false;                                // refuse: caller must back off
            }
            waitingFor[me] = lockId;                         // add my arrow, then sleep
            cv.wait(guard);
            waitingFor.erase(me);
        }
        owner[lockId] = me;
        return true;
    }

    void unlock(int me, int lockId) {
        lock_guard<mutex> guard(m);
        assert(owner.count(lockId) && owner[lockId] == me);
        owner.erase(lockId);
        cv.notify_all();
    }
};

// ---------- simulation ----------
// Two "bank transfer" threads: thread 1 locks account 1 then 2, thread 2 locks 2 then 1.
// Without detection this can hang forever. With it, the loser backs off and retries.
LockManager* manager;
int balance[3] = {0, 1000, 1000};
atomic<int> retries(0);

void transfer(int me, int from, int to, int amount) {
    while (true) {
        if (!manager->lock(me, from)) { retries++; continue; }
        this_thread::yield();                                // widen the window for the deadlock
        if (!manager->lock(me, to)) {                        // deadlock detected: I'm the victim
            manager->unlock(me, from);                       // back off: release what I hold
            retries++;
            this_thread::yield();
            continue;                                        // and try the whole thing again
        }
        balance[from] -= amount;                             // safe: I hold both accounts
        balance[to] += amount;
        manager->unlock(me, to);
        manager->unlock(me, from);
        return;
    }
}

void runThread1() { for (int i = 0; i < 2000; i++) transfer(1, 1, 2, 1); }
void runThread2() { for (int i = 0; i < 2000; i++) transfer(2, 2, 1, 1); }

int main() {
    manager = new LockManager();
    thread a(runThread1), b(runThread2);
    a.join(); b.join();
    assert(balance[1] + balance[2] == 2000);                 // no money lost
    assert(balance[1] == 1000 && balance[2] == 1000);        // equal transfers each way
    cout << "Solution 1 OK: " << manager->deadlocksDetected << " deadlocks detected and broken, "
         << retries << " retries\n";
    delete manager;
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
// FOLLOW-UP 1: "When you find a deadlock, which thread should give up?"
// Why they ask: Solution 1 always makes the thread that CLOSED the cycle give up. That thread
//   may have done the most work, or it may be the same unlucky thread every time.
// What we propose: give each thread a priority (here: its start time — older = more
//   important, as databases do) and make the YOUNGEST thread in the cycle the victim. The
//   victim's waiting lock() returns false; it releases everything and retries. Because a
//   retried thread keeps its original start time, it gets older and eventually wins — no
//   thread can be the victim forever (no starvation).
//
// FOLLOW-UP 2: "Victims retry immediately and collide again. Now what?"
// What we propose: back off for a random, growing time before retrying (concept 7, livelock).
//
// FOLLOW-UP 3: "Simpler alternative to building a wait-for graph?"
// What we propose (explain): lock with a timeout (try_lock_for) and treat a timeout as "maybe a
//   deadlock". Simple, but it can't tell a deadlock from a slow lock holder, so it gives up
//   more often than needed. Prevention (a global lock order) avoids the problem entirely and is
//   the usual choice in application code.
// ---------------------------------------------------------------------------------------
class VictimLockManager {
    mutex m;
    condition_variable cv;
    map<int, int> owner;            // lockId -> thread holding it
    map<int, int> waitingFor;       // threadId -> lockId it waits for
    map<int, long long> startTime;  // threadId -> priority (smaller = older = wins)
    set<int> victims;               // threads told to give up

    // If `me` waiting for lockId closes a cycle, return the youngest thread in it; else -1.
    int youngestInCycle(int me, int lockId) {
        int youngest = me;
        int lock = lockId;
        while (owner.count(lock)) {
            int holder = owner[lock];
            if (startTime[holder] > startTime[youngest]) youngest = holder;
            if (holder == me) return youngest;
            if (!waitingFor.count(holder)) return -1;
            lock = waitingFor[holder];
        }
        return -1;
    }

public:
    int victimsChosen = 0;

    void begin(int me, long long priority) {    // call once per "transaction", keep it on retry
        lock_guard<mutex> lock(m);
        if (!startTime.count(me)) startTime[me] = priority;
    }

    // Returns true once the lock is held, false if this thread was chosen as the victim.
    bool lock(int me, int lockId) {
        unique_lock<mutex> guard(m);
        while (owner.count(lockId)) {
            int victim = youngestInCycle(me, lockId);
            if (victim != -1) {
                victimsChosen++;
                if (victim == me) return false;
                victims.insert(victim);         // someone else gives up...
                cv.notify_all();                // ...wake it so it notices
            }
            if (victims.count(me)) {
                victims.erase(me);
                return false;
            }
            waitingFor[me] = lockId;
            cv.wait(guard);
            waitingFor.erase(me);
            if (victims.count(me)) {
                victims.erase(me);
                return false;
            }
        }
        owner[lockId] = me;
        return true;
    }

    void unlock(int me, int lockId) {
        lock_guard<mutex> guard(m);
        if (owner.count(lockId) && owner[lockId] == me) owner.erase(lockId);
        cv.notify_all();
    }

    void finished(int me) {                     // transaction done: forget its priority
        lock_guard<mutex> guard(m);
        startTime.erase(me);
    }
};

VictimLockManager* manager;
int balance[3] = {0, 1000, 1000};
atomic<int> retries(0);

void transfer(int me, long long priority, int from, int to) {
    manager->begin(me, priority);
    mt19937 rng(me * 7919 + priority);
    int attempt = 0;
    while (true) {
        bool gotFrom = manager->lock(me, from);
        bool gotTo = gotFrom && manager->lock(me, to);
        if (gotFrom && gotTo) break;
        if (gotFrom) manager->unlock(me, from); // victim: release what I hold
        retries++;
        attempt++;
        int maxWait = 20 << min(attempt, 5);    // follow-up 2: random, growing back-off
        this_thread::sleep_for(chrono::microseconds(rng() % maxWait));
    }
    balance[from] -= 1;
    balance[to] += 1;
    manager->unlock(me, to);
    manager->unlock(me, from);
    manager->finished(me);
}

void runner(int me, int from, int to) {
    for (int i = 0; i < 1000; i++) transfer(me, (long long)i * 10 + me, from, to);
}

void run() {
    manager = new VictimLockManager();
    thread a(runner, 1, 1, 2), b(runner, 2, 2, 1);
    a.join();
    b.join();
    assert(balance[1] == 1000 && balance[2] == 1000);
    cout << "Solution 2 OK: " << manager->victimsChosen << " deadlocks broken by picking the youngest, "
         << retries << " retries\n";
    delete manager;
}

}  // namespace followups

// =====================================================================================
// SOLUTION 3 — advanced. Detect POTENTIAL deadlocks from lock order, even in runs that
// happened not to hang (a simple "lockdep"). Read after Solution 2.
// =====================================================================================

// NEW IN THIS FILE (explained in BASICS.md):
//  - thread_local: a variable each thread has its own copy of — BASICS §20
//  - depth-first search for a path in a small directed graph

namespace advanced {
// Every time a thread takes lock B while already holding lock A, record the edge A -> B
// ("A is taken before B"). If some thread ever takes A while holding B, the edge B -> A would
// close a cycle A -> B -> A: two threads COULD deadlock, even if they didn't this time.
class OrderChecker {
    std::mutex m;
    std::unordered_map<std::string, std::unordered_set<std::string>> before;   // edges A -> B
    static thread_local std::vector<std::string> held;                           // my locks, in order

    bool reachable(const std::string& from, const std::string& to, std::unordered_set<std::string>& seen) {
        if (from == to) return true;
        if (!seen.insert(from).second) return false;
        for (auto& next : before[from]) if (reachable(next, to, seen)) return true;
        return false;
    }
public:
    std::vector<std::string> warnings;

    void acquired(const std::string& lockName) {
        std::lock_guard lk(m);
        for (auto& h : held) {
            std::unordered_set<std::string> seen;
            if (reachable(lockName, h, seen))   // already an order lockName ... -> h: new h -> lockName closes a cycle
                warnings.push_back("possible deadlock: " + h + " and " + lockName + " taken in both orders");
            before[h].insert(lockName);
        }
        held.push_back(lockName);
    }
    void released(const std::string& lockName) {
        std::erase(held, lockName);
    }
};
thread_local std::vector<std::string> OrderChecker::held;

void run() {
    OrderChecker checker;
    // In real code, take() would lock a real mutex and then call checker.acquired(name).
    // Here we only record the names: ThreadSanitizer runs THIS SAME CHECK on real mutexes and
    // would (rightly) report our deliberately bad order as "lock-order-inversion".
    auto take = [&](const std::string& name) { checker.acquired(name); };
    auto drop = [&](const std::string& name) { checker.released(name); };

    // These threads run one after another, so they could never actually deadlock here.
    std::thread t1([&] { take("A"); take("B"); drop("B"); drop("A"); });
    t1.join();
    std::thread t2([&] { take("B"); take("C"); drop("C"); drop("B"); });
    t2.join();
    assert(checker.warnings.empty());                       // A -> B -> C so far: consistent
    std::thread t3([&] { take("C"); take("A"); drop("A"); drop("C"); });
    t3.join();                                               // C -> A closes A -> B -> C -> A
    assert(checker.warnings.size() == 1);
    std::cout << "Solution 3 OK: " << checker.warnings[0] << " (via a 3-lock cycle that never hung)\n";
}
// Discuss: how to break a detected deadlock — pick a victim (youngest transaction, fewest locks,
// least work done), make it release everything and retry, as Solution 1 does. Livelock risk:
// two threads can keep killing each other's attempts; add random back-off (concepts/07).
// Alternatives: timeouts (try_lock_for — simple, but can't tell a deadlock from a slow holder)
// and prevention by a global lock order (no runtime cost, needs discipline).
}  // namespace advanced
