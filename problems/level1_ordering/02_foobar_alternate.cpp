// Print FooBar Alternately (LeetCode 1115)
// Thread A prints "foo" n times, thread B prints "bar" n times; output must be foobarfoobar...
// Idea: two binary semaphores passing a baton back and forth.

// KEY LEARNING POINTS
//  - "Baton passing": two semaphores, exactly one of which is available at any time.
//    fooTurn starts at 1 (foo goes first), barTurn at 0. Each thread takes its own baton and
//    hands the other thread its baton.
//  - Semaphores fit strict alternation better than a CV: no predicate, no shared flag.
#include <iostream>
#include <thread>
#include <mutex>
#include <condition_variable>
#include <semaphore>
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
//  - a bool flag `fooTurn` passed back and forth — BASICS §5
//  - `this->n = n` — BASICS §8

namespace followups { void run(); }
namespace advanced { void run(); }

class FooBar {
    int n;
    mutex m;
    condition_variable cv;
    bool fooTurn;                   // true: foo prints next, false: bar prints next

public:
    FooBar(int n) {
        this->n = n;
        fooTurn = true;
    }

    void foo(function<void()> printFoo) {
        for (int i = 0; i < n; i++) {
            unique_lock<mutex> lock(m);
            while (!fooTurn) cv.wait(lock);
            printFoo();
            fooTurn = false;        // hand the turn to bar
            cv.notify_all();
        }
    }

    void bar(function<void()> printBar) {
        for (int i = 0; i < n; i++) {
            unique_lock<mutex> lock(m);
            while (fooTurn) cv.wait(lock);
            printBar();
            fooTurn = true;         // hand the turn back to foo
            cv.notify_all();
        }
    }
};

// ---------- test ----------
FooBar* fb;
string output;
void printFoo() { output += "foo"; }
void printBar() { output += "bar"; }
void runFoo() { fb->foo(printFoo); }
void runBar() { fb->bar(printBar); }

int main() {
    fb = new FooBar(500);
    thread a(runBar), b(runFoo);
    a.join(); b.join();
    string expected;
    for (int i = 0; i < 500; i++) expected += "foobar";
    assert(output == expected);
    delete fb;
    cout << "Solution 1 OK\n";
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
// FOLLOW-UP 1: "Can you stop both threads early, even if one is waiting?"
// Why they ask: real worker threads must shut down cleanly. A thread asleep in cv.wait won't
//   notice a plain flag unless someone wakes it.
// What we propose: a `stopping` flag that is part of every wait condition, set under the lock,
//   followed by notify_all. Each loop also checks it before printing.
//
// FOLLOW-UP 2: "Only two threads — do you need notify_all?"
// Why they ask: tests whether you understand WHY notify_all was used.
// What we propose: notify_one is enough here. Only one other thread exists, so the one thread
//   woken is always the right one. With 3+ threads on one CV that stops being true (FizzBuzz).
//   stop() still uses notify_all, because BOTH threads might be asleep.
//
// FOLLOW-UP 3: "Do it with semaphores instead of a condition variable."
// Why they ask: semaphores are the classic textbook answer; they want to see you know both.
// What we propose: two semaphores used like a baton. fooSem starts at 1 (foo goes first),
//   barSem at 0. foo: acquire fooSem, print, release barSem. bar: acquire barSem, print,
//   release fooSem. No shared bool, no while loop — the semaphore count IS the turn.
// ---------------------------------------------------------------------------------------
class StoppableFooBar {
    int n;
    mutex m;
    condition_variable cv;
    bool fooTurn;
    bool stopping;                              // follow-up 1

public:
    string output;

    StoppableFooBar(int n) {
        this->n = n;
        fooTurn = true;
        stopping = false;
    }

    void foo() {
        for (int i = 0; i < n; i++) {
            unique_lock<mutex> lock(m);
            while (!fooTurn && !stopping) cv.wait(lock);
            if (stopping) return;
            output += "foo";
            fooTurn = false;
            cv.notify_one();                    // follow-up 2: the only other thread is bar
        }
    }

    void bar() {
        for (int i = 0; i < n; i++) {
            unique_lock<mutex> lock(m);
            while (fooTurn && !stopping) cv.wait(lock);
            if (stopping) return;
            output += "bar";
            fooTurn = true;
            cv.notify_one();
        }
    }

    void stop() {
        lock_guard<mutex> lock(m);
        stopping = true;
        cv.notify_all();                        // both may be asleep: wake both
    }

    int length() {
        lock_guard<mutex> lock(m);
        return output.size();
    }
};

// Follow-up 3: a counting semaphore built from a mutex + CV (std::counting_semaphore also works).
class Semaphore {
    int count;
    mutex m;
    condition_variable cv;
public:
    Semaphore(int start) { count = start; }
    void acquire() {
        unique_lock<mutex> lock(m);
        while (count == 0) cv.wait(lock);
        count--;
    }
    void release() {
        lock_guard<mutex> lock(m);
        count++;
        cv.notify_one();
    }
};

class SemaphoreFooBar {
    int n;
    Semaphore fooSem, barSem;
public:
    string output;                              // written only by whoever holds the "baton"
    SemaphoreFooBar(int n) : fooSem(1), barSem(0) { this->n = n; }
    void foo() {
        for (int i = 0; i < n; i++) {
            fooSem.acquire();                   // wait for the baton
            output += "foo";
            barSem.release();                   // pass it to bar
        }
    }
    void bar() {
        for (int i = 0; i < n; i++) {
            barSem.acquire();
            output += "bar";
            fooSem.release();
        }
    }
};

// ---------- test ----------
StoppableFooBar* sfb;
SemaphoreFooBar* semfb;
void runFoo()    { sfb->foo(); }
void runBar()    { sfb->bar(); }
void runSemFoo() { semfb->foo(); }
void runSemBar() { semfb->bar(); }

void run() {
    // Stop in the middle of a very long run.
    sfb = new StoppableFooBar(1000000000);
    thread a(runFoo), b(runBar);
    while (sfb->length() < 600) this_thread::yield();   // let it print a bit
    sfb->stop();
    a.join(); b.join();                         // returns promptly: both noticed `stopping`
    for (int i = 0; i + 6 <= (int)sfb->output.size(); i += 6) assert(sfb->output.substr(i, 6) == "foobar");
    delete sfb;

    semfb = new SemaphoreFooBar(500);
    thread c(runSemBar), d(runSemFoo);
    c.join(); d.join();
    string expected;
    for (int i = 0; i < 500; i++) expected += "foobar";
    assert(semfb->output == expected);
    delete semfb;
    cout << "Solution 2 OK: stopped mid-run cleanly; semaphore version alternates too\n";
}

}  // namespace followups

// =====================================================================================
// SOLUTION 3 — advanced. Same ideas with more idiomatic C++ (RAII helpers, lambdas,
// templates, std::optional) plus extra variants and follow-ups. Read after Solution 2.
// =====================================================================================

// NEW IN THIS FILE (explained in BASICS.md):
//  - binary_semaphore as a baton: acquire() takes it, release() hands it over — BASICS §16

namespace advanced {
class FooBar {
    int n;
    std::binary_semaphore fooTurn{1}, barTurn{0};
public:
    explicit FooBar(int n) : n(n) {}
    void foo(std::string& out) {
        for (int i = 0; i < n; ++i) { fooTurn.acquire(); out += "foo"; barTurn.release(); }
    }
    void bar(std::string& out) {
        for (int i = 0; i < n; ++i) { barTurn.acquire(); out += "bar"; fooTurn.release(); }
    }
};

void run() {
    const int n = 1000;
    FooBar fb(n); std::string out;
    std::thread a([&] { fb.foo(out); }), b([&] { fb.bar(out); });
    a.join(); b.join();
    std::string expected; for (int i = 0; i < n; ++i) expected += "foobar";
    assert(out == expected);
    std::cout << "Solution 3 OK: " << n << " alternations\n";
}
// Note: semaphore release/acquire gives the happens-before edge, so writing to `out`
// from both threads is race-free. Try the same with a mutex + condition_variable + bool flag.
}  // namespace advanced
