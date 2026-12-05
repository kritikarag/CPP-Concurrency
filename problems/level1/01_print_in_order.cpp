// Print in Order (LeetCode 1114)
// Three threads call first(), second(), third() in any order.
// Guarantee the output is always "firstsecondthird".
// Idea: a `turn` counter guarded by a mutex; each call waits for its turn.

// KEY LEARNING POINTS
//  - The OS starts threads in any order; you enforce order with shared state + waiting.
//  - `turn` says whose turn it is (called `stage` in Solution 2). Each method waits until stage == its number, works, then
//    advances stage and wakes everyone.
//  - notify_all, not notify_one: two threads may be waiting, and only one of them is next.
#include <iostream>
#include <thread>
#include <mutex>
#include <condition_variable>
#include <functional>
#include <string>
#include <cassert>
#include <vector>
#include <chrono>
using namespace std;

// =====================================================================================
// SOLUTION 1 — beginner-friendly. Read this first.
// Plain class, while(...) cv.wait(lock), simple names. This is what to write in an interview.
// =====================================================================================

// NEW IN THIS FILE (explained in BASICS.md):
//  - mutex + condition_variable + `while (...) cv.wait(lock)` — BASICS §2, §4, §5
//  - function<void()>: the print functions LeetCode passes in — BASICS §7
//  - how the test at the bottom works (global object, new/delete, assert) — BASICS §8

namespace followups { void run(); }
namespace advanced { void run(); }

class Foo {
    mutex m;
    condition_variable cv;
    int turn;                       // whose turn it is: 1, 2 or 3

public:
    Foo() {
        turn = 1;
    }

    void first(function<void()> printFirst) {
        unique_lock<mutex> lock(m);
        while (turn != 1) cv.wait(lock);   // sleep until it's my turn (the while handles spurious wakeups)
        printFirst();
        turn = 2;
        cv.notify_all();                   // wake everyone; only the thread whose turn it is will continue
    }

    void second(function<void()> printSecond) {
        unique_lock<mutex> lock(m);
        while (turn != 2) cv.wait(lock);
        printSecond();
        turn = 3;
        cv.notify_all();
    }

    void third(function<void()> printThird) {
        unique_lock<mutex> lock(m);
        while (turn != 3) cv.wait(lock);
        printThird();
        turn = 0;
        cv.notify_all();
    }
};

// ---------- test ----------
Foo* foo;
string output;
void printFirst()  { output += "first"; }
void printSecond() { output += "second"; }
void printThird()  { output += "third"; }
void callFirst()  { foo->first(printFirst); }
void callSecond() { foo->second(printSecond); }
void callThird()  { foo->third(printThird); }

int main() {
    for (int trial = 0; trial < 100; trial++) {
        foo = new Foo();
        output = "";
        thread t3(callThird), t2(callSecond), t1(callFirst);   // started in the "wrong" order on purpose
        t1.join(); t2.join(); t3.join();
        assert(output == "firstsecondthird");
        delete foo;
    }
    cout << "Solution 1 OK: always firstsecondthird\n";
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
// FOLLOW-UP 1: "What if there are N stages instead of 3?"
// Why they ask: three hard-coded methods don't scale; they want to see the pattern, not a
//   copy-paste. Stage k runs only after stage k-1.
// What we propose: one method runStage(k, work). The shared `turn` says which stage may run.
//   This is the same idea as Solution 1, just with a number instead of three functions.
//
// FOLLOW-UP 2: "notify_all wakes every thread each time. Can you wake only the next one?"
// Why they ask: with N waiting threads, notify_all wakes N threads and N-1 go straight back to
//   sleep (the "thundering herd"). It's correct but wasteful.
// What we propose: one condition_variable PER stage. Stage k waits on cvs[k]; when it's done
//   it notifies cvs[k+1] only. notify_one is now safe, because the only thread waiting on
//   cvs[k+1] is the one whose turn it is.
//
// FOLLOW-UP 3: "Run the whole sequence again and again (1,2,3,1,2,3...)."
// Why they ask: checks that the turn wraps around and nothing is "used up".
// What we propose: after the last stage, turn goes back to 0: turn = (turn + 1) % numStages.
//
// FOLLOW-UP 4: "What if a stage never comes? Don't wait forever."
// Why they ask: in real systems a missing step shouldn't hang everything.
// What we propose: wait with a deadline (wait_until). If the turn hasn't come by then, return
//   false so the caller can report an error. We use wait_until, not wait_for in a loop, so
//   spurious wakeups don't keep extending the total wait.
// Alternative: semaphores — one per stage, stage k acquires sem[k] and releases sem[k+1].
//   Fine too, but a condition variable makes the timeout and the wrap-around easier to see.
// ---------------------------------------------------------------------------------------
class StageRunner {
    int numStages;
    int turn;                                   // which stage may run next
    mutex m;
    vector<condition_variable> cvs;             // cvs[k]: where stage k waits (follow-up 2)

public:
    StageRunner(int numStages) : cvs(numStages) {
        this->numStages = numStages;
        turn = 0;
    }

    // Runs `work` when it's stage k's turn. Returns false if the turn doesn't come in time.
    bool runStage(int k, function<void()> work, int timeoutMs) {
        unique_lock<mutex> lock(m);
        chrono::steady_clock::time_point deadline = chrono::steady_clock::now() + chrono::milliseconds(timeoutMs);
        while (turn != k) {
            if (cvs[k].wait_until(lock, deadline) == cv_status::timeout && turn != k) {
                return false;                   // follow-up 4: gave up
            }
        }
        work();
        turn = (turn + 1) % numStages;          // follow-up 3: wrap around
        cvs[turn].notify_one();                 // follow-up 2: wake only the next stage
        return true;
    }
};

// ---------- test ----------
StageRunner* runner;
string output;
void addLetter(char c) { output += c; }         // each call is made by the stage holding the turn

void stageThread(int k) {                       // stage k runs 3 rounds
    for (int round = 0; round < 3; round++) {
        bool ok = runner->runStage(k, bind(addLetter, (char)('A' + k)), 2000);
        assert(ok);
    }
}

bool lateResult = true;
void waitForStageThatNeverComes() {             // stage 1 waits, but stage 0 never runs
    lateResult = runner->runStage(1, bind(addLetter, 'x'), 50);
}

void run() {
    runner = new StageRunner(5);
    vector<thread> threads;
    for (int k = 4; k >= 0; k--) threads.push_back(thread(stageThread, k));   // started in reverse
    for (int i = 0; i < (int)threads.size(); i++) threads[i].join();
    assert(output == "ABCDEABCDEABCDE");
    delete runner;

    runner = new StageRunner(3);
    thread lonely(waitForStageThatNeverComes);
    lonely.join();
    assert(lateResult == false);                // timed out instead of hanging
    delete runner;
    cout << "Solution 2 OK: 5 stages x 3 rounds in order, and a missing stage times out\n";
}

}  // namespace followups

// =====================================================================================
// SOLUTION 3 — advanced. Same ideas with more idiomatic C++ (RAII helpers, lambdas,
// templates, std::optional) plus extra variants and follow-ups. Read after Solution 2.
// =====================================================================================

// NEW IN THIS FILE (explained in BASICS.md):
//  - lambdas `[&] { ... }` and `cv.wait(lock, predicate)` — BASICS §13
//  - a private helper runAt() so the three methods share one implementation

namespace advanced {
class Foo {
    std::mutex m;
    std::condition_variable cv;
    int stage = 1;
    void runAt(int myStage, const std::function<void()>& work) {
        std::unique_lock lk(m);
        cv.wait(lk, [&] { return stage == myStage; });
        work();
        ++stage;
        cv.notify_all();
    }
public:
    void first(std::function<void()> f)  { runAt(1, f); }
    void second(std::function<void()> f) { runAt(2, f); }
    void third(std::function<void()> f)  { runAt(3, f); }
};

void run() {
    for (int trial = 0; trial < 200; ++trial) {
        Foo foo; std::string out;
        std::thread c([&] { foo.third([&] { out += "third"; }); });
        std::thread b([&] { foo.second([&] { out += "second"; }); });
        std::thread a([&] { foo.first([&] { out += "first"; }); });
        a.join(); b.join(); c.join();
        assert(out == "firstsecondthird");
    }
    std::cout << "Solution 3 OK: 200 trials, always firstsecondthird\n";
}
// Follow-ups: solve with two std::binary_semaphore (s2, s3 start at 0) or two std::promise<void>.
}  // namespace advanced
