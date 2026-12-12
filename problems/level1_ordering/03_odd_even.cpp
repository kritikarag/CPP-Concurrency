// Odd-Even printer: two threads print 1..N in order, one prints odds, the other evens.
// Idea: shared counter + mutex + condition_variable; each thread waits for its parity.

// KEY LEARNING POINTS
//  - One shared counter `next`; a thread may print only when next's parity is its own.
//  - The predicate also checks `next > N` so the waiting thread wakes up and exits at the end
//    — forgetting the exit condition in the predicate is a classic hang.
#include <iostream>
#include <thread>
#include <mutex>
#include <condition_variable>
#include <vector>
#include <cassert>
#include <string>
#include <chrono>
#include <functional>
using namespace std;

// =====================================================================================
// SOLUTION 1 — beginner-friendly. Read this first.
// Plain class, while(...) cv.wait(lock), simple names. This is what to write in an interview.
// =====================================================================================

// NEW IN THIS FILE (explained in BASICS.md):
//  - the exit check inside the loop: when `current > limit` the thread must return, and must also notify, or the other thread sleeps forever

namespace followups { void run(); }
namespace advanced { void run(); }

class OddEven {
    mutex m;
    condition_variable cv;
    int current;                    // next number to print
    int limit;

public:
    vector<int> printed;

    OddEven(int n) {
        current = 1;
        limit = n;
    }

    void printOdd() {
        while (true) {
            unique_lock<mutex> lock(m);
            while (current <= limit && current % 2 == 0) cv.wait(lock);   // wait while it's even's turn
            if (current > limit) {                                         // finished
                cv.notify_all();
                return;
            }
            printed.push_back(current);
            current++;
            cv.notify_all();
        }
    }

    void printEven() {
        while (true) {
            unique_lock<mutex> lock(m);
            while (current <= limit && current % 2 == 1) cv.wait(lock);   // wait while it's odd's turn
            if (current > limit) {
                cv.notify_all();
                return;
            }
            printed.push_back(current);
            current++;
            cv.notify_all();
        }
    }
};

// ---------- test ----------
OddEven* oe;
void runOdd()  { oe->printOdd(); }
void runEven() { oe->printEven(); }

int main() {
    oe = new OddEven(20);
    thread a(runOdd), b(runEven);
    a.join(); b.join();
    for (int i = 0; i < 20; i++) assert(oe->printed[i] == i + 1);
    for (int x : oe->printed) cout << x << " ";
    cout << "\nSolution 1 OK\n";
    delete oe;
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
// FOLLOW-UP 1: "Now use N threads: thread k prints the numbers k+1, k+1+N, k+1+2N, ..."
// Why they ask: odd/even is the N = 2 case. They want the general rule, not two copies.
// What we propose: number x belongs to thread (x - 1) % N. Each thread waits until the current
//   number belongs to it. Same loop as Solution 1, with `% N` instead of `% 2`.
//
// FOLLOW-UP 2: "With N threads, notify_all wakes everyone. Can you avoid that?"
// Why they ask: with 8 threads, each number wakes 7 threads that just go back to sleep.
// What we propose: one CV per thread. After printing x, wake only the owner of x + 1:
//   cvs[(x) % N].notify_one(). Safe because only that thread waits on that CV.
//
// FOLLOW-UP 3: "How do all N threads finish? Who wakes them at the end?"
// Why they ask: the classic bug is threads still asleep after the last number (a hang).
// What we propose: every wait also stops when current > limit, and the thread that prints the
//   LAST number notifies ALL CVs, so every thread wakes, sees the end, and returns.
// ---------------------------------------------------------------------------------------
class RoundRobinCounter {
    int numThreads;
    int current;
    int limit;
    mutex m;
    vector<condition_variable> cvs;             // cvs[k]: where thread k sleeps

public:
    vector<int> printed;
    vector<int> printedBy;                      // which thread printed each number (for the test)

    RoundRobinCounter(int numThreads, int limit) : cvs(numThreads) {
        this->numThreads = numThreads;
        this->limit = limit;
        current = 1;
    }

    void runThread(int k) {
        while (true) {
            unique_lock<mutex> lock(m);
            while (current <= limit && (current - 1) % numThreads != k) cvs[k].wait(lock);
            if (current > limit) return;        // finished (follow-up 3)
            printed.push_back(current);
            printedBy.push_back(k);
            current++;
            if (current > limit) {
                for (int i = 0; i < numThreads; i++) cvs[i].notify_one();   // wake everyone to exit
            } else {
                cvs[(current - 1) % numThreads].notify_one();               // wake only the next owner
            }
        }
    }
};

RoundRobinCounter* rr;
void runOne(int k) { rr->runThread(k); }

void run() {
    rr = new RoundRobinCounter(4, 50);
    vector<thread> threads;
    for (int k = 3; k >= 0; k--) threads.push_back(thread(runOne, k));
    for (int i = 0; i < (int)threads.size(); i++) threads[i].join();
    assert((int)rr->printed.size() == 50);
    for (int i = 0; i < 50; i++) {
        assert(rr->printed[i] == i + 1);
        assert(rr->printedBy[i] == i % 4);      // thread k printed every 4th number
    }
    delete rr;
    cout << "Solution 2 OK: 4 threads printed 1..50 in turn, each waking only the next\n";
}

}  // namespace followups

// =====================================================================================
// SOLUTION 3 — advanced. Same ideas with more idiomatic C++ (RAII helpers, lambdas,
// templates, std::optional) plus extra variants and follow-ups. Read after Solution 2.
// =====================================================================================

// NEW IN THIS FILE (explained in BASICS.md):
//  - lambdas and a worker shared by both threads, passed the parity as an argument — BASICS §13

namespace advanced {
void run() {
    const int N = 20;
    std::mutex m; std::condition_variable cv;
    int next = 1; std::vector<int> out;

    auto worker = [&](int parity) {
        for (;;) {
            std::unique_lock lk(m);
            cv.wait(lk, [&] { return next > N || next % 2 == parity; });
            if (next > N) return;
            out.push_back(next++);
            cv.notify_all();               // the other thread's turn now
        }
    };
    std::thread odd(worker, 1), even(worker, 0);
    odd.join(); even.join();
    for (int i = 0; i < N; ++i) assert(out[i] == i + 1);
    for (int x : out) std::cout << x << ' ';
    std::cout << "\nSolution 3 OK\n";
}
// Generalise: K threads printing 1..N round-robin (thread i prints numbers with n % K == i).
}  // namespace advanced
