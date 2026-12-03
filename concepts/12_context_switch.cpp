// Q12: Context switches. Sleeping gives up the CPU, so the output of two threads interleaves;
// with more busy threads than cores, the OS slices time between them on its own.

// KEY LEARNING POINTS
//  - A context switch saves one thread's state (registers, stack pointer) and restores another's.
//  - Voluntary switches: the thread blocks (sleep, I/O, waiting for a lock). Involuntary: its time
//    slice ends and the OS pauses it (preemption).
//  - The direct cost is microseconds; the hidden cost is cold caches afterwards. That's why thousands
//    of busy threads are slower than a small pool.
//  - The output order here is NOT guaranteed — it depends on the scheduler. Never rely on timing for
//    correctness; use synchronisation.
#include <iostream>
#include <thread>
#include <mutex>
#include <chrono>
#include <string>
#include <vector>
#include <atomic>
using namespace std;

// =====================================================================================
// SOLUTION 1 — beginner-friendly. Read this first.
// Two threads that print a step, then sleep (a voluntary context switch).
// =====================================================================================

// NEW IN THIS FILE (explained in BASICS.md):
//  - this_thread::sleep_for — BASICS §9

namespace advanced { void run(); }

mutex printMutex;

void printLine(string text) {
    lock_guard<mutex> lock(printMutex);
    cout << text << "\n";
}

void task(string name, int delayMs) {
    for (int i = 0; i < 3; i++) {
        printLine(name + " step " + to_string(i));
        this_thread::sleep_for(chrono::milliseconds(delayMs));   // I give up the CPU: the OS runs someone else
    }
    printLine(name + " completed");
}

int main() {
    thread t1(task, "Task 1", 50);
    thread t2(task, "Task 2", 100);
    t1.join(); t2.join();
    advanced::run();
}

// =====================================================================================
// SOLUTION 2 — advanced. Involuntary switches: more busy threads than cores, none of them
// sleeping, and the OS still lets all of them make progress. Read after Solution 1.
// =====================================================================================

// NEW IN THIS FILE (explained in BASICS.md):
//  - hardware_concurrency() — BASICS §1
//  - atomic counters per thread — BASICS §6
//  - lambdas — BASICS §13

namespace advanced {
void run() {
    unsigned cores = std::max(1u, std::thread::hardware_concurrency());
    unsigned n = cores * 2;                                 // twice as many busy threads as cores
    std::vector<std::atomic<long>> progress(n);
    std::atomic<bool> stop{false};
    std::vector<std::thread> ts;
    for (unsigned i = 0; i < n; ++i)
        ts.emplace_back([&, i] { while (!stop) progress[i].fetch_add(1, std::memory_order_relaxed); });
    std::this_thread::sleep_for(std::chrono::milliseconds(100));
    stop = true;
    for (auto& t : ts) t.join();
    unsigned ranAtAll = 0;
    for (auto& p : progress) ranAtAll += p > 0;
    std::cout << "[advanced] " << ranAtAll << " of " << n << " busy threads made progress on "
              << cores << " cores: the OS time-sliced them\n";
}
}  // namespace advanced
