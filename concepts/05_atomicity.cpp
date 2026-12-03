// Q5: Atomicity: a multi-step update ("double the value, but cap it at LIMIT") must look
// indivisible: no other thread may see or change the value halfway through.

// KEY LEARNING POINTS
//  - "Read, compute, write back" is three steps. If another thread writes between your read and
//    your write, its update is lost — even if each step on its own is atomic.
//  - Way 1: hold a mutex across all three steps (Solution 1). Simple and always correct.
//  - Way 2: a compare-and-swap (CAS) loop on an atomic (Solution 2): "set it to my new value ONLY if
//    it's still what I read; otherwise re-read and try again". No lock at all.
//  - compare_exchange_weak may fail spuriously (even if the value matched) but is cheaper in loops;
//    use compare_exchange_strong when you are NOT in a retry loop.
#include <iostream>
#include <thread>
#include <mutex>
#include <atomic>
#include <vector>
#include <algorithm>
#include <cassert>
using namespace std;

// =====================================================================================
// SOLUTION 1 — beginner-friendly. Read this first.
// The whole read-compute-write happens under one mutex.
// =====================================================================================

// NEW IN THIS FILE (explained in BASICS.md):
//  - lock_guard — BASICS §3
//  - a vector of threads, joined in a loop — BASICS §1

namespace advanced { void run(); }

const long LIMIT = 1000000;
long value = 1;
mutex valueMutex;

void doubleCapped() {
    lock_guard<mutex> lock(valueMutex);   // all three steps below happen as ONE step for other threads
    long current = value;                 // 1. read
    long next = current * 2;              // 2. compute
    if (next > LIMIT) next = LIMIT;
    value = next;                         // 3. write back
}

int main() {
    vector<thread> threads;
    for (int i = 0; i < 30; i++) threads.push_back(thread(doubleCapped));
    for (int i = 0; i < (int)threads.size(); i++) threads[i].join();
    assert(value == LIMIT);               // 2^30 is way past the cap, so every run ends at LIMIT
    cout << "Final value (capped): " << value << "\n";
    advanced::run();
}

// =====================================================================================
// SOLUTION 2 — advanced. The same update with no lock: a compare-and-swap loop.
// Read after Solution 1.
// =====================================================================================

// NEW IN THIS FILE (explained in BASICS.md):
//  - compare_exchange_weak in a retry loop — BASICS §18
//  - emplace_back — BASICS "Small extras"

namespace advanced {
std::atomic<long> value{1};

void doubleCapped() {
    long cur = value.load();
    long next;
    do {
        next = std::min(cur * 2, LIMIT);                  // compute from the value we last saw
    } while (!value.compare_exchange_weak(cur, next));    // if it changed meanwhile, cur = the new value; retry
}

void run() {
    std::vector<std::thread> ts;
    for (int i = 0; i < 30; ++i) ts.emplace_back(doubleCapped);
    for (auto& t : ts) t.join();
    std::cout << "CAS version: " << value << ", lock-free on this platform: "
              << std::boolalpha << value.is_lock_free() << "\n";
}
}  // namespace advanced
