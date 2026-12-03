// Q2: Race condition on a shared counter, then two fixes (mutex, atomic).
// Build with -fsanitize=thread to see TSan report the race.

// KEY LEARNING POINTS
//  - counter++ is three steps: load counter, add 1, store counter. Two threads can both load 5 and
//    both store 6: one increment is lost. That is a race condition.
//  - In C++ an unsynchronised write + another access to the same variable is a DATA RACE, which is
//    undefined behaviour — not just a wrong number. The compiler may assume it never happens.
//  - Fix 1: a mutex makes the read-modify-write a critical section (one thread at a time).
//  - Fix 2: atomic does it in hardware, without a lock. Best for a single variable.
//  - Atomics don't cover rules about several variables (e.g. "a + b == 100"); use a mutex for those.
#include <iostream>
#include <thread>
#include <mutex>
#include <atomic>
using namespace std;

// =====================================================================================
// SOLUTION 1 — beginner-friendly. Read this first.
// Plain functions, one per version, simple names.
// =====================================================================================

// NEW IN THIS FILE (explained in BASICS.md):
//  - lock_guard — BASICS §3
//  - atomic<int> and ++ on it — BASICS §6
//  - volatile (only so the lost updates show up) — BASICS "Small extras"

namespace advanced { void run(); }

const int N = 1000000;

// ---- 1. Broken: no protection ----
// volatile: forces a real load and store on every ++. Without it the optimiser turns the whole
// loop into one "unsafeCounter += N", and the race becomes hard to see (it's still there).
volatile int unsafeCounter = 0;
void addUnsafe() {
    for (int i = 0; i < N; i++) unsafeCounter = unsafeCounter + 1;   // load, add, store: threads can interleave
}

// ---- 2. Fixed with a mutex ----
int lockedCounter = 0;
mutex counterMutex;
void addWithMutex() {
    for (int i = 0; i < N; i++) {
        lock_guard<mutex> lock(counterMutex);           // only one thread past this line at a time
        lockedCounter++;
    }                                                   // unlocked at the end of each loop pass
}

// ---- 3. Fixed with an atomic ----
atomic<int> atomicCounter(0);
void addWithAtomic() {
    for (int i = 0; i < N; i++) atomicCounter++;        // one indivisible step: nothing can get in between
}

int main() {
    thread a(addUnsafe), b(addUnsafe);
    a.join(); b.join();
    cout << "Unsafe:  expected " << 2 * N << ", got " << unsafeCounter << "  (usually less!)\n";

    thread c(addWithMutex), d(addWithMutex);
    c.join(); d.join();
    cout << "Mutex:   " << lockedCounter << "\n";

    thread e(addWithAtomic), f(addWithAtomic);
    e.join(); f.join();
    cout << "Atomic:  " << atomicCounter << "\n";
    advanced::run();
}

// =====================================================================================
// SOLUTION 2 — advanced. Same three versions with lambdas and an explicit memory order.
// Read after Solution 1.
// =====================================================================================

// NEW IN THIS FILE (explained in BASICS.md):
//  - lambdas `[&] { ... }` — BASICS §13
//  - fetch_add and memory_order_relaxed — BASICS §6, §18

namespace advanced {
void run() {
    volatile int unsafe = 0;
    auto bad = [&] { for (int i = 0; i < N; ++i) unsafe = unsafe + 1; };
    std::thread a(bad), b(bad); a.join(); b.join();

    int locked = 0; std::mutex m;
    auto withMutex = [&] { for (int i = 0; i < N; ++i) { std::lock_guard<std::mutex> lk(m); ++locked; } };
    std::thread c(withMutex), d(withMutex); c.join(); d.join();

    // memory_order_relaxed is enough for a pure counter: we need atomicity, not ordering with other data.
    std::atomic<int> count{0};
    auto withAtomic = [&] { for (int i = 0; i < N; ++i) count.fetch_add(1, std::memory_order_relaxed); };
    std::thread e(withAtomic), f(withAtomic); e.join(); f.join();
    std::cout << "Advanced: unsafe " << unsafe << ", mutex " << locked << ", relaxed atomic " << count << "\n";
}
}  // namespace advanced
