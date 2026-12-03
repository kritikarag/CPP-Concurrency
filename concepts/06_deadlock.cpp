// Q6: Deadlock and its fix.
// Run with argument "deadlock" (./06_deadlock deadlock) to see two threads lock in opposite order
// and hang. The default run uses the fixes, so it finishes.

// KEY LEARNING POINTS
//  - Deadlock needs all four Coffman conditions: mutual exclusion, hold-and-wait, no preemption,
//    circular wait. Break any one and deadlock is impossible.
//  - Here: method1 holds lock1 and wants lock2; method2 holds lock2 and wants lock1 -> circular wait.
//  - The sleep only widens the timing window; without it the bug still exists, just rarer.
//    Intermittent bugs are still bugs.
//  - Fixes: (1) a global lock order everyone follows (Solution 1), (2) scoped_lock(a, b), which takes
//    several mutexes with a deadlock-avoidance algorithm (Solution 2), (3) try_lock + back-off (concept 7).
#include <iostream>
#include <thread>
#include <mutex>
#include <chrono>
#include <string>
using namespace std;

// =====================================================================================
// SOLUTION 1 — beginner-friendly. Read this first.
// The bug, then the simplest fix: everyone takes the locks in the same order.
// =====================================================================================

// NEW IN THIS FILE (explained in BASICS.md):
//  - two lock_guards in one function: both stay locked until the function ends — BASICS §3
//  - argc/argv: reading a command-line argument — BASICS "Small extras"

namespace advanced { void run(); }

mutex lock1, lock2;

// ---- The bug: opposite order ----
void method1Bad() {
    lock_guard<mutex> a(lock1);
    cout << "method1: got lock1\n";
    this_thread::sleep_for(chrono::milliseconds(100));     // give method2 time to grab lock2
    lock_guard<mutex> b(lock2);                             // waits for method2 forever
    cout << "method1: got lock2\n";
}
void method2Bad() {
    lock_guard<mutex> b(lock2);
    cout << "method2: got lock2\n";
    this_thread::sleep_for(chrono::milliseconds(100));
    lock_guard<mutex> a(lock1);                             // waits for method1 forever
    cout << "method2: got lock1\n";
}

// ---- The fix: same order everywhere (always lock1 first, then lock2) ----
// Whoever gets lock1 first will also get lock2; the other thread waits at lock1 holding nothing,
// so there's no cycle.
void method1Good() {
    lock_guard<mutex> a(lock1);
    this_thread::sleep_for(chrono::milliseconds(100));
    lock_guard<mutex> b(lock2);
    cout << "method1: got both\n";
}
void method2Good() {
    lock_guard<mutex> a(lock1);                             // lock1 first here too
    this_thread::sleep_for(chrono::milliseconds(100));
    lock_guard<mutex> b(lock2);
    cout << "method2: got both\n";
}

int main(int argc, char** argv) {
    bool showDeadlock = argc > 1 && string(argv[1]) == "deadlock";
    if (showDeadlock) {
        cout << "Running the buggy version: this will hang (Ctrl+C to stop)\n";
        thread t1(method1Bad), t2(method2Bad);
        t1.join(); t2.join();                               // never returns
    }
    thread t1(method1Good), t2(method2Good);
    t1.join(); t2.join();
    cout << "Done, no deadlock.\n";
    advanced::run();
}

// =====================================================================================
// SOLUTION 2 — advanced. scoped_lock takes both mutexes at once, in any order you write.
// Read after Solution 1.
// =====================================================================================

// NEW IN THIS FILE (explained in BASICS.md):
//  - scoped_lock — BASICS §16

namespace advanced {
// Even though the two functions list the mutexes in opposite orders, scoped_lock can't deadlock:
// it locks one, TRIES the other, and if that fails releases everything and starts again.
void method1() { std::scoped_lock both(lock1, lock2); std::cout << "scoped_lock method1: got both\n"; }
void method2() { std::scoped_lock both(lock2, lock1); std::cout << "scoped_lock method2: got both\n"; }

void run() {
    std::thread t1(method1), t2(method2);
    t1.join(); t2.join();
}
}  // namespace advanced
