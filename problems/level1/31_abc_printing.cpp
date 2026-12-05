// ABCABC Printing with 3 Threads
// Thread A prints "A", thread B prints "B", thread C prints "C", each n times.
// The output must be ABCABCABC... no matter how the threads are scheduled.
// Idea: a shared `turn` (0, 1, 2) says whose go it is. Each thread waits for its number,
// prints, then moves the turn on to the next thread.

// KEY LEARNING POINTS
//  - It's FooBar (problem 2) with three threads instead of two. The only new thing is that
//    the turn wraps around: (turn + 1) % 3.
//  - notify_all, not notify_one: with three threads waiting on one CV, notify_one might wake
//    the wrong thread, which goes back to sleep, and the right one never wakes. Problem 5
//    (FizzBuzz) shows that hang in detail.
//  - The same code works for K threads and any letters: that's Solution 2.
#include <iostream>
#include <thread>
#include <mutex>
#include <condition_variable>
#include <string>
#include <vector>
#include <cassert>
#include <chrono>
#include <functional>
using namespace std;

// =====================================================================================
// SOLUTION 1 — beginner-friendly. Read this first.
// Plain class, while(...) cv.wait(lock), simple names. This is what to write in an interview.
// =====================================================================================

// NEW IN THIS FILE (explained in BASICS.md):
//  - nothing new: a mutex, one CV and an int `turn` — BASICS §2–5

namespace followups { void run(); }
namespace advanced { void run(); }

class ABCPrinter {
    int n;
    mutex m;
    condition_variable cv;
    int turn;                       // 0: A prints next, 1: B, 2: C
    string output;                  // what got "printed", so the test can check it

public:
    ABCPrinter(int n) {
        this->n = n;
        turn = 0;
    }

    // myTurn is 0 for A, 1 for B, 2 for C
    void printLetter(int myTurn, char letter) {
        for (int i = 0; i < n; i++) {
            unique_lock<mutex> lock(m);
            while (turn != myTurn) cv.wait(lock);   // wait for my turn
            output += letter;                       // "print"
            turn = (turn + 1) % 3;                  // A -> B -> C -> A ...
            cv.notify_all();                        // wake everyone; only the right one proceeds
        }
    }

    string getOutput() {
        lock_guard<mutex> lock(m);
        return output;
    }
};

// ---------- test ----------
ABCPrinter* printer;
void runA() { printer->printLetter(0, 'A'); }
void runB() { printer->printLetter(1, 'B'); }
void runC() { printer->printLetter(2, 'C'); }

int main() {
    printer = new ABCPrinter(1000);
    thread c(runC), b(runB), a(runA);        // started in the "wrong" order on purpose
    a.join(); b.join(); c.join();
    string expected;
    for (int i = 0; i < 1000; i++) expected += "ABC";
    assert(printer->getOutput() == expected);
    delete printer;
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
// FOLLOW-UP 1: "Any number of threads and any letters, e.g. 5 threads printing ABCDE."
// Why they ask: 3 is a special case; the turn just wraps around K instead of 3.
// What we propose: the letters come in as a string; thread k prints letters[k];
//   turn = (turn + 1) % K.
//
// FOLLOW-UP 2: "Stop after exactly M letters, even if M isn't a multiple of K (e.g. ABCAB)."
// Why they ask: Solution 1 gives every thread a fixed loop count. With M = 5 and K = 3, A and
//   B print twice but C only once — fixed counts don't work, and the leftover threads hang.
// What we propose: count the letters printed in shared state. Each thread waits for "my turn
//   OR finished"; whoever prints letter M wakes everyone so they all exit.
//
// FOLLOW-UP 3: "Wake only the next thread."
// What we propose: one CV per thread; after printing, notify cvs[nextTurn] only.
// ---------------------------------------------------------------------------------------
class LetterPrinter {
    string letters;
    int totalLetters;               // stop after this many
    int printedCount;
    int turn;
    mutex m;
    vector<condition_variable> cvs;

public:
    string output;

    LetterPrinter(string letters, int totalLetters) : cvs(letters.size()) {
        this->letters = letters;
        this->totalLetters = totalLetters;
        printedCount = 0;
        turn = 0;
    }

    void runThread(int k) {
        int K = letters.size();
        while (true) {
            unique_lock<mutex> lock(m);
            while (turn != k && printedCount < totalLetters) cvs[k].wait(lock);
            if (printedCount == totalLetters) return;     // follow-up 2: finished
            output += letters[k];
            printedCount++;
            turn = (turn + 1) % K;
            if (printedCount == totalLetters) {
                for (int i = 0; i < K; i++) cvs[i].notify_one();   // wake all so they exit
            } else {
                cvs[turn].notify_one();                    // follow-up 3: only the next one
            }
        }
    }
};

LetterPrinter* lp;
void runLetter(int k) { lp->runThread(k); }

void test(string letters, int total, string expected) {
    lp = new LetterPrinter(letters, total);
    vector<thread> threads;
    for (int k = (int)letters.size() - 1; k >= 0; k--) threads.push_back(thread(runLetter, k));
    for (int i = 0; i < (int)threads.size(); i++) threads[i].join();
    assert(lp->output == expected);
    delete lp;
}

void run() {
    test("ABC", 5, "ABCAB");
    test("ABCDE", 12, "ABCDEABCDEAB");
    test("XY", 1, "X");
    cout << "Solution 2 OK: any letters, any total, every thread exits\n";
}

}  // namespace followups

// =====================================================================================
// SOLUTION 3 — advanced. Same ideas with more idiomatic C++ (lambdas, a CV per thread),
// generalised to K threads and any letters. Read after Solution 2.
// =====================================================================================

// NEW IN THIS FILE (explained in BASICS.md):
//  - one condition_variable PER thread, so we can wake exactly the next thread — BASICS §5
//  - lambdas capturing a loop variable by value [&, k] — BASICS §13

namespace advanced {
class RoundRobinPrinter {
    const std::string letters;                      // e.g. "ABCD": thread k prints letters[k]
    const int rounds;
    std::mutex m;
    std::vector<std::condition_variable> cvs;       // cvs[k] is where thread k sleeps
    int turn = 0;
    std::string out;
public:
    RoundRobinPrinter(std::string letters, int rounds)
        : letters(std::move(letters)), rounds(rounds), cvs(this->letters.size()) {}

    void run(int k) {
        const int K = (int)letters.size();
        for (int i = 0; i < rounds; ++i) {
            std::unique_lock lk(m);
            cvs[k].wait(lk, [&] { return turn == k; });
            out += letters[k];
            turn = (k + 1) % K;
            cvs[turn].notify_one();                 // wake exactly the next thread: no thundering herd
        }
    }
    std::string output() { std::lock_guard lk(m); return out; }
};

void run() {
    for (std::string letters : {"AB", "ABC", "ABCDE"}) {
        RoundRobinPrinter p(letters, 500);
        std::vector<std::thread> ts;
        for (int k = (int)letters.size() - 1; k >= 0; --k) ts.emplace_back([&, k] { p.run(k); });
        for (auto& t : ts) t.join();
        std::string expected;
        for (int i = 0; i < 500; ++i) expected += letters;
        assert(p.output() == expected);
    }
    std::cout << "Solution 3 OK: K threads in strict round-robin, one CV per thread\n";
}
// Discuss: notify_one is safe here only because each thread has its OWN CV, so the one thread
// woken is always the right one. With a single shared CV you must use notify_all.
// Semaphore version: K binary semaphores, sem[0] starts at 1; thread k acquires sem[k] and
// releases sem[(k+1)%K] (baton passing, as in problem 2).
}  // namespace advanced
