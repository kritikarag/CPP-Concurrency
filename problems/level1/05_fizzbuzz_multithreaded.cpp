// FizzBuzz Multithreaded (LeetCode 1195)
// Four threads: fizz (divisible by 3 only), buzz (by 5 only), fizzbuzz (by 15), number (neither).
// Together they print 1..n in order.
// Idea: one shared counter; each thread waits until the current number "belongs" to it.

// KEY LEARNING POINTS
//  - Four threads, one counter. Each owns a predicate on the counter ("is this number mine?").
//  - All four share one loop() helper: wait until the number is mine OR we're done, print, advance.
#include <iostream>
#include <thread>
#include <mutex>
#include <condition_variable>
#include <functional>
#include <string>
#include <vector>
#include <cassert>
#include <chrono>
using namespace std;

// =====================================================================================
// SOLUTION 1 — beginner-friendly. Read this first.
// Plain class, while(...) cv.wait(lock), simple names. This is what to write in an interview.
// =====================================================================================

// NEW IN THIS FILE (explained in BASICS.md):
//  - one condition per thread inside the while; why notify_all (not notify_one) — BASICS §5

namespace followups { void run(); }
namespace advanced { void run(); }

class FizzBuzz {
    int n;
    int current;
    mutex m;
    condition_variable cv;

public:
    FizzBuzz(int n) {
        this->n = n;
        current = 1;
    }

    // printFizz() outputs "fizz".
    void fizz(function<void()> printFizz) {
        while (true) {
            unique_lock<mutex> lock(m);
            while (current <= n && !(current % 3 == 0 && current % 5 != 0)) cv.wait(lock);
            if (current > n) return;
            printFizz();
            current++;
            cv.notify_all();
        }
    }

    // printBuzz() outputs "buzz".
    void buzz(function<void()> printBuzz) {
        while (true) {
            unique_lock<mutex> lock(m);
            while (current <= n && !(current % 5 == 0 && current % 3 != 0)) cv.wait(lock);
            if (current > n) return;
            printBuzz();
            current++;
            cv.notify_all();
        }
    }

    // printFizzBuzz() outputs "fizzbuzz".
    void fizzbuzz(function<void()> printFizzBuzz) {
        while (true) {
            unique_lock<mutex> lock(m);
            while (current <= n && current % 15 != 0) cv.wait(lock);
            if (current > n) return;
            printFizzBuzz();
            current++;
            cv.notify_all();
        }
    }

    // printNumber(x) outputs "x".
    void number(function<void(int)> printNumber) {
        while (true) {
            unique_lock<mutex> lock(m);
            while (current <= n && (current % 3 == 0 || current % 5 == 0)) cv.wait(lock);
            if (current > n) return;
            printNumber(current);
            current++;
            cv.notify_all();      // notify_ALL: only one of the 3 other threads can use the next number
        }
    }
};

// ---------- test ----------
FizzBuzz* fbz;
vector<string> output;
void printFizz()       { output.push_back("fizz"); }
void printBuzz()       { output.push_back("buzz"); }
void printFizzBuzz()   { output.push_back("fizzbuzz"); }
void printNumber(int x){ output.push_back(to_string(x)); }
void runFizz()     { fbz->fizz(printFizz); }
void runBuzz()     { fbz->buzz(printBuzz); }
void runFizzBuzz() { fbz->fizzbuzz(printFizzBuzz); }
void runNumber()   { fbz->number(printNumber); }

int main() {
    fbz = new FizzBuzz(15);
    thread a(runFizz), b(runBuzz), c(runFizzBuzz), d(runNumber);
    a.join(); b.join(); c.join(); d.join();
    assert(output.size() == 15 && output[2] == "fizz" && output[4] == "buzz" && output[14] == "fizzbuzz");
    for (string s : output) cout << s << " ";
    cout << "\nSolution 1 OK\n";
    delete fbz;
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
// FOLLOW-UP 1: "Add a new rule, say 'whizz' for multiples of 7. How much code changes?"
// Why they ask: Solution 1 has one method per word, each with its own condition. A new rule
//   means a new method and editing every other method's condition.
// What we propose: one function owner(x) that says which thread handles number x, and ONE
//   method run(k) shared by all threads. A new rule is one line in owner().
//
// FOLLOW-UP 2: "Every number wakes all 4 threads. Can you wake only the right one?"
// Why they ask: with notify_all, 3 of the 4 threads wake up for nothing every time.
// What we propose: a CV per thread. After printing x, compute owner(x + 1) and notify only
//   that thread's CV. Safe with notify_one, because each CV has exactly one waiter.
//
// FOLLOW-UP 3: "How do all threads stop after n?"
// What we propose: as in Solution 1, every wait also ends when current > n; the thread that
//   prints n wakes every CV so all threads see the end and return.
// ---------------------------------------------------------------------------------------
const int NUMBER = 0, FIZZ = 1, BUZZ = 2, FIZZBUZZ = 3;

int owner(int x) {                              // which thread handles x
    if (x % 15 == 0) return FIZZBUZZ;
    if (x % 3 == 0) return FIZZ;
    if (x % 5 == 0) return BUZZ;
    return NUMBER;
}

string wordFor(int x) {                         // what that thread prints for x
    int who = owner(x);
    if (who == FIZZBUZZ) return "fizzbuzz";
    if (who == FIZZ) return "fizz";
    if (who == BUZZ) return "buzz";
    return to_string(x);
}

class FizzBuzz2 {
    int n;
    int current;
    mutex m;
    condition_variable cvs[4];                  // cvs[k]: where thread k sleeps

public:
    vector<string> output;

    FizzBuzz2(int n) {
        this->n = n;
        current = 1;
    }

    void run(int k) {                           // the same method for all 4 threads
        while (true) {
            unique_lock<mutex> lock(m);
            while (current <= n && owner(current) != k) cvs[k].wait(lock);
            if (current > n) return;
            output.push_back(wordFor(current));
            current++;
            if (current > n) {
                for (int i = 0; i < 4; i++) cvs[i].notify_one();   // the end: wake everyone
            } else {
                cvs[owner(current)].notify_one();                  // wake only the next owner
            }
        }
    }
};

FizzBuzz2* fb2;
void runThread(int k) { fb2->run(k); }

void run() {
    fb2 = new FizzBuzz2(30);
    vector<thread> threads;
    for (int k = 0; k < 4; k++) threads.push_back(thread(runThread, k));
    for (int k = 0; k < 4; k++) threads[k].join();
    assert(fb2->output.size() == 30);
    for (int x = 1; x <= 30; x++) assert(fb2->output[x - 1] == wordFor(x));
    delete fb2;
    cout << "Solution 2 OK: rule-driven FizzBuzz, each number wakes only its owner\n";
}

}  // namespace followups

// =====================================================================================
// SOLUTION 3 — advanced. Same ideas with more idiomatic C++ (RAII helpers, lambdas,
// templates, std::optional) plus extra variants and follow-ups. Read after Solution 2.
// =====================================================================================

// NEW IN THIS FILE (explained in BASICS.md):
//  - a helper loop() that takes the "is it mine?" test as a function<bool(int)> — BASICS §7, §13

namespace advanced {
class FizzBuzz {
    int n, cur = 1;
    std::mutex m; std::condition_variable cv;
    void loop(const std::function<bool(int)>& mine, const std::function<void(int)>& print) {
        for (;;) {
            std::unique_lock lk(m);
            cv.wait(lk, [&] { return cur > n || mine(cur); });
            if (cur > n) return;
            print(cur++);
            cv.notify_all();
        }
    }
public:
    std::vector<std::string> out;
    explicit FizzBuzz(int n) : n(n) {}
    void fizz()     { loop([](int i) { return i % 3 == 0 && i % 5 != 0; }, [&](int) { out.push_back("fizz"); }); }
    void buzz()     { loop([](int i) { return i % 5 == 0 && i % 3 != 0; }, [&](int) { out.push_back("buzz"); }); }
    void fizzbuzz() { loop([](int i) { return i % 15 == 0; },             [&](int) { out.push_back("fizzbuzz"); }); }
    void number()   { loop([](int i) { return i % 3 != 0 && i % 5 != 0; }, [&](int i) { out.push_back(std::to_string(i)); }); }
};

void run() {
    FizzBuzz fb(15);
    std::thread a(&FizzBuzz::fizz, &fb), b(&FizzBuzz::buzz, &fb), c(&FizzBuzz::fizzbuzz, &fb), d(&FizzBuzz::number, &fb);
    a.join(); b.join(); c.join(); d.join();
    assert(fb.out.size() == 15 && fb.out[14] == "fizzbuzz" && fb.out[2] == "fizz" && fb.out[4] == "buzz");
    for (auto& s : fb.out) std::cout << s << ' ';
    std::cout << "\nSolution 3 OK\n";
}
// Why notify_all and not notify_one? Only one of the four threads can proceed, and notify_one
// might wake the wrong one, which re-sleeps: a lost wakeup and a hang.
}  // namespace advanced
