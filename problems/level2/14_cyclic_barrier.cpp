// Reusable (cyclic) barrier.
// N threads call arrive_and_wait(); nobody proceeds until all N arrive, and the barrier
// can be reused round after round. The classic bug: a fast thread races into the next
// round before slow ones leave the current one. The generation counter fixes that.
// (C++20 has std::barrier; interviewers want you to build it.)
#include <iostream>
#include <thread>
#include <mutex>
#include <condition_variable>
#include <atomic>
#include <vector>
#include <cassert>
#include <string>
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
// Plain class, while(...) cv.wait(lock), simple names. This is what to write in an interview.
// =====================================================================================

// NEW IN THIS FILE (explained in BASICS.md):
//  - a `round` counter so the same barrier can be reused — read the comment in wait()
//  - an array of atomic<int> in the test — BASICS §6

namespace followups { void run(); }
namespace advanced { void run(); }

class Barrier {
    mutex m;
    condition_variable cv;
    int total;                      // threads that must arrive
    int arrived;                    // threads waiting in the current round
    int round;                      // which round we're in; lets the barrier be reused

public:
    Barrier(int n) {
        total = n;
        arrived = 0;
        round = 0;
    }

    void wait() {
        unique_lock<mutex> lock(m);
        int myRound = round;
        arrived++;
        if (arrived == total) {         // I'm the last one: open the gate
            arrived = 0;
            round++;
            cv.notify_all();
            return;
        }
        // Wait until the round number changes. Waiting on "arrived == total" instead would break:
        // the last thread resets `arrived` to 0, so sleeping threads would never see it equal total.
        while (round == myRound) cv.wait(lock);
    }
};

// ---------- test ----------
const int THREADS = 5, ROUNDS = 300;
Barrier barrier(THREADS);
atomic<int> arrivals[ROUNDS];       // arrivals[r] = how many threads reached round r (atomic: BASICS §6)
void worker() {
    for (int r = 0; r < ROUNDS; r++) {
        arrivals[r]++;
        barrier.wait();
        assert(arrivals[r] == THREADS);     // nobody passes until everyone has arrived
    }
}

int main() {
    vector<thread> threads;
    for (int i = 0; i < THREADS; i++) threads.push_back(thread(worker));
    for (int i = 0; i < THREADS; i++) threads[i].join();
    cout << "Solution 1 OK: " << ROUNDS << " rounds\n";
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
// FOLLOW-UP 1: "Run an action once per round, when the last thread arrives."
// Why they ask: Java's CyclicBarrier has a 'barrier action' (e.g. merge the results of a
//   round before the next one starts).
// What we propose: the last thread to arrive runs the action BEFORE opening the gate, while
//   everyone else is still waiting — so the action sees a consistent state.
//
// FOLLOW-UP 2: "What if a thread never arrives? Others shouldn't wait forever."
// Why they ask: one crashed or stuck worker would hang every other worker.
// What we propose: waitFor(timeoutMs). If it times out, the barrier becomes BROKEN: every
//   waiter (now and later) returns false, so all threads learn something went wrong instead
//   of some passing and some hanging. reset() makes it usable again.
//
// FOLLOW-UP 3: "A worker finishes early and won't come back."
// Why they ask: with a fixed count, the others would wait for it forever.
// What we propose: arriveAndLeave(): count this thread as arrived for this round AND lower the
//   number of parties for later rounds (Java's Phaser.arriveAndDeregister).
// ---------------------------------------------------------------------------------------
typedef chrono::steady_clock Clock;

class Barrier2 {
    mutex m;
    condition_variable cv;
    int parties;
    int arrived;
    int round;
    bool broken;
    function<void()> action;

    void openGate() {               // call with the lock held, when the last thread arrives
        if (action) action();       // follow-up 1: runs while everyone else is still waiting
        arrived = 0;
        round++;
        cv.notify_all();
    }

public:
    Barrier2(int parties, function<void()> action) {
        this->parties = parties;
        this->action = action;
        arrived = 0;
        round = 0;
        broken = false;
    }

    // Returns true when everyone arrived; false if the barrier is (or becomes) broken.
    bool waitFor(int timeoutMs) {
        unique_lock<mutex> lock(m);
        if (broken) return false;
        int myRound = round;
        arrived++;
        if (arrived == parties) {
            openGate();
            return true;
        }
        Clock::time_point deadline = Clock::now() + chrono::milliseconds(timeoutMs);
        while (round == myRound && !broken) {
            if (cv.wait_until(lock, deadline) == cv_status::timeout && round == myRound) {
                broken = true;              // follow-up 2: tell everybody
                cv.notify_all();
                return false;
            }
        }
        return round != myRound;            // false if we were woken because it broke
    }

    void arriveAndLeave() {                 // follow-up 3
        lock_guard<mutex> lock(m);
        parties--;
        if (parties > 0 && arrived == parties) openGate();   // I was the last one they waited for
    }

    void reset() {
        lock_guard<mutex> lock(m);
        broken = false;
        arrived = 0;
        round++;
        cv.notify_all();
    }
};

int roundsCompleted = 0;                    // changed only by the action, under the barrier's lock
void countRound() { roundsCompleted++; }

Barrier2* barrier2;
atomic<int> failures(0);

void worker(int rounds) {
    for (int r = 0; r < rounds; r++) {
        if (!barrier2->waitFor(2000)) failures++;
    }
    barrier2->arriveAndLeave();             // done: don't make the others wait for me
}

void run() {
    // 4 workers that stop after different numbers of rounds.
    barrier2 = new Barrier2(4, countRound);
    thread a(worker, 10), b(worker, 20), c(worker, 30), d(worker, 30);
    a.join(); b.join(); c.join(); d.join();
    assert(failures == 0);
    assert(roundsCompleted == 30);
    delete barrier2;

    // A missing thread: the barrier breaks instead of hanging.
    barrier2 = new Barrier2(3, nullptr);
    bool first = barrier2->waitFor(30);     // only 1 of 3 arrives
    assert(!first);
    assert(!barrier2->waitFor(30));         // stays broken...
    barrier2->reset();                      // ...until reset
    delete barrier2;
    cout << "Solution 2 OK: round action, timeouts break the barrier, workers can leave early\n";
}

}  // namespace followups

// =====================================================================================
// SOLUTION 3 — advanced. Same ideas with more idiomatic C++ (RAII helpers, lambdas,
// templates, std::optional) plus extra variants and follow-ups. Read after Solution 2.
// =====================================================================================

// NEW IN THIS FILE (explained in BASICS.md):
//  - lambdas — BASICS §13

namespace advanced {
class CyclicBarrier {
    std::mutex m; std::condition_variable cv;
    const int parties; int waiting = 0; unsigned long generation = 0;
public:
    explicit CyclicBarrier(int n) : parties(n) {}
    void arrive_and_wait() {
        std::unique_lock lk(m);
        unsigned long gen = generation;
        if (++waiting == parties) {                 // last to arrive opens the gate
            waiting = 0; ++generation;
            cv.notify_all();
            return;
        }
        cv.wait(lk, [&] { return generation != gen; });
    }
};

void run() {
    const int N = 6, ROUNDS = 500;
    CyclicBarrier b(N);
    std::vector<std::atomic<int>> arrivals(ROUNDS);
    std::vector<std::thread> ts;
    for (int t = 0; t < N; ++t) ts.emplace_back([&] {
        for (int r = 0; r < ROUNDS; ++r) {
            ++arrivals[r];
            b.arrive_and_wait();
            assert(arrivals[r] == N);               // after the barrier, everyone has arrived
        }
    });
    for (auto& t : ts) t.join();
    std::cout << "Solution 3 OK: " << ROUNDS << " rounds, no thread ever ran ahead\n";
}
}  // namespace advanced
