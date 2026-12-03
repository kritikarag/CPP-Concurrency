// Q7: Livelock. Both threads hold one lock, try the other, and politely back off when it's busy.
// They stay active but can keep retrying in lockstep, so neither gets anywhere.
// Bounded to MAX_TRIES so the demo always ends. Run with "fix" (./07_livelock fix) to see the cure.

// KEY LEARNING POINTS
//  - Livelock: threads are awake and busy, but keep undoing each other's progress. Unlike deadlock,
//    CPU usage is high and nothing looks "stuck" in a debugger.
//  - Classic cause: symmetric retry. Both grab one lock, both see the other busy, both release,
//    both retry after the SAME delay -> collide again, forever.
//  - Fix: break the symmetry — different or random waits, exponential back-off, or give one side
//    priority.
#include <iostream>
#include <thread>
#include <mutex>
#include <chrono>
#include <random>
#include <string>
using namespace std;

// =====================================================================================
// SOLUTION 1 — beginner-friendly. Read this first.
// try_lock with manual unlock; the fix is simply "the two workers wait different amounts".
// =====================================================================================

// NEW IN THIS FILE (explained in BASICS.md):
//  - try_lock(): lock if free, otherwise return false immediately (never waits) — BASICS §16
//  - passing a mutex to a thread with ref(...) — BASICS §1

namespace advanced { void run(bool fix); }

mutex lockA, lockB;
mutex printMutex;
const int MAX_TRIES = 20;

void say(string text) {
    lock_guard<mutex> lock(printMutex);
    cout << text << "\n";
}

// first/second: the lock this worker takes first, and the one it then tries.
// waitMs: how long to back off after failing.
void worker(string name, mutex& first, mutex& second, int waitMs) {
    for (int attempt = 1; attempt <= MAX_TRIES; attempt++) {
        first.lock();
        this_thread::sleep_for(chrono::milliseconds(10));   // widen the window, as in concept 6
        if (second.try_lock()) {                             // got both!
            say(name + ": got both locks on attempt " + to_string(attempt));
            second.unlock();
            first.unlock();
            return;
        }
        first.unlock();                                      // be polite: give back what I hold...
        this_thread::sleep_for(chrono::milliseconds(waitMs)); // ...wait, and try again
    }
    say(name + ": gave up after " + to_string(MAX_TRIES) + " tries (livelock)");
}

int main(int argc, char** argv) {
    bool fix = argc > 1 && string(argv[1]) == "fix";
    // Same wait for both (10 ms) -> they tend to stay in step. Fixed: 10 ms vs 25 ms -> they drift apart.
    int waitForWorker2 = 10;
    if (fix) waitForWorker2 = 25;
    thread t1(worker, "Worker 1", ref(lockA), ref(lockB), 10);
    thread t2(worker, "Worker 2", ref(lockB), ref(lockA), waitForWorker2);
    t1.join(); t2.join();
    advanced::run(fix);
}

// =====================================================================================
// SOLUTION 2 — advanced. RAII locks (unique_lock, adopt_lock) and RANDOM back-off, the usual
// real-world fix. Read after Solution 1.
// =====================================================================================

// NEW IN THIS FILE (explained in BASICS.md):
//  - unique_lock — BASICS §4
//  - adopt_lock: "I already own this mutex, just unlock it later" — BASICS §16
//  - mt19937 random numbers — BASICS "Small extras"

namespace advanced {
void worker(const char* name, std::mutex& first, std::mutex& second, bool randomBackoff) {
    std::mt19937 rng(std::hash<std::string>{}(name));
    for (int attempt = 1; attempt <= MAX_TRIES; ++attempt) {
        std::unique_lock<std::mutex> a(first);
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
        if (second.try_lock()) {
            std::lock_guard<std::mutex> b(second, std::adopt_lock);
            say(std::string("[advanced] ") + name + ": got both locks on attempt " + std::to_string(attempt));
            return;
        }
        a.unlock();
        int wait = randomBackoff ? std::uniform_int_distribution<int>(1, 30)(rng) : 10;
        std::this_thread::sleep_for(std::chrono::milliseconds(wait));
    }
    say(std::string("[advanced] ") + name + ": gave up (livelock)");
}

void run(bool fix) {
    std::thread t1(worker, "Worker 1", std::ref(lockA), std::ref(lockB), fix);
    std::thread t2(worker, "Worker 2", std::ref(lockB), std::ref(lockA), fix);
    t1.join(); t2.join();
}
}  // namespace advanced
