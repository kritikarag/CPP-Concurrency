// Q1: Concurrency vs parallelism — two independent tasks on their own threads.

// KEY LEARNING POINTS
//  - A thread starts running the moment it is created. join() waits for it to finish.
//  - Concurrency = tasks overlap in time; parallelism = they literally run at once on different cores.
//    On a 1-core machine these two tasks are concurrent but not parallel.
//  - The order of the "Starting"/"Completed" lines changes from run to run: the OS decides who runs
//    when. Never write code that depends on that order.
//  - cout is not safe to use from two threads at once (lines can mix), hence the print mutex.
#include <iostream>
#include <thread>
#include <future>
#include <mutex>
#include <string>
using namespace std;

// =====================================================================================
// SOLUTION 1 — beginner-friendly. Read this first.
// Plain functions, simple names. This is the version to understand before anything else.
// =====================================================================================

// NEW IN THIS FILE (explained in BASICS.md):
//  - thread t(function, argument) and t.join() — BASICS §1
//  - a mutex + lock_guard just to keep printed lines whole — BASICS §2, §3
//  - volatile (only to stop the compiler deleting the busy loop) — BASICS "Small extras"

namespace advanced { void run(); }

mutex printMutex;

void printLine(string text) {
    lock_guard<mutex> lock(printMutex);     // one thread prints at a time
    cout << text << "\n";
}

void task(string name) {
    printLine("Starting " + name);
    volatile long sum = 0;                  // volatile: the compiler must really do the loop
    for (long i = 0; i < 50000000; i++) sum += i;   // pretend this is real work
    printLine("Completed " + name);
}

int main() {
    thread t1(task, "Task 1");              // starts running task("Task 1") right now
    thread t2(task, "Task 2");              // and this one too, at the same time
    t1.join();                              // wait for Task 1 to finish
    t2.join();                              // wait for Task 2 to finish
    // Forgetting join() is a crash: a thread object destroyed while still "joinable" calls terminate().
    cout << "Hardware threads available: " << thread::hardware_concurrency() << "\n";
    advanced::run();
}

// =====================================================================================
// SOLUTION 2 — advanced. The same tasks via std::async, which returns a future.
// Read after Solution 1.
// =====================================================================================

// NEW IN THIS FILE (explained in BASICS.md):
//  - std::async and future: run a function on another thread and get its result — BASICS §17

namespace advanced {
void run() {
    // std::async(std::launch::async, ...) also runs on another thread but hands back a future,
    // so you get the return value (or exception) through future.get(). Without launch::async the
    // library MAY run the task lazily on the calling thread (deferred).
    auto f1 = std::async(std::launch::async, task, "Task 1 (async)");
    auto f2 = std::async(std::launch::async, task, "Task 2 (async)");
    f1.get(); f2.get();                     // futures wait for completion
}
}  // namespace advanced
