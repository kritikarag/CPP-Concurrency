// Q15: Mutex vs semaphore.
// The mutex protects a counter (one thread at a time). The semaphore models a parking lot with
// 3 spaces: up to 3 cars may be inside at once.

// KEY LEARNING POINTS
//  - Mutex: ownership. The thread that locks must be the one that unlocks. Used for mutual exclusion.
//  - Semaphore: a counter of free "permits". acquire() waits until count > 0, then takes one;
//    release() gives one back. NO ownership: any thread may release. Used to limit access to N
//    resources, or for signalling ("thread A tells thread B it can go").
//  - A semaphore with 1 permit behaves like a mutex, minus the ownership check.
#include <iostream>
#include <thread>
#include <mutex>
#include <condition_variable>
#include <semaphore>
#include <vector>
#include <atomic>
#include <chrono>
#include <cassert>
using namespace std;

// =====================================================================================
// SOLUTION 1 — beginner-friendly. Read this first.
// A mutex-protected counter, then a semaphore built by hand from a mutex + condition variable.
// =====================================================================================

// NEW IN THIS FILE (explained in BASICS.md):
//  - a semaphore built from a mutex and a condition_variable — BASICS §5, §16

namespace advanced { void run(); }

// ---- Mutex: exclusive access ----
long counter = 0;
mutex counterMutex;
void increment() {
    for (int i = 0; i < 1000000; i++) {
        lock_guard<mutex> lock(counterMutex);
        counter++;
    }
}

// ---- Semaphore: at most N at once ----
class Semaphore {
    int permits;
    mutex m;
    condition_variable cv;
public:
    Semaphore(int n) { permits = n; }
    void acquire() {
        unique_lock<mutex> lock(m);
        while (permits == 0) cv.wait(lock);   // no free space: wait
        permits--;
    }
    void release() {
        lock_guard<mutex> lock(m);
        permits++;
        cv.notify_one();                      // a waiting car can come in
    }
};

Semaphore parking(3);                         // 3 spaces
int parkedNow = 0, maxParked = 0;
mutex statsMutex;                             // protects the two stats above

void car() {
    parking.acquire();                        // wait for a free space
    {
        lock_guard<mutex> lock(statsMutex);
        parkedNow++;
        if (parkedNow > maxParked) maxParked = parkedNow;
    }
    this_thread::sleep_for(chrono::milliseconds(20));   // parked
    {
        lock_guard<mutex> lock(statsMutex);
        parkedNow--;
    }
    parking.release();                        // leave: free the space
}

int main() {
    thread a(increment), b(increment);
    a.join(); b.join();
    cout << "Mutex-protected counter: " << counter << "\n";

    vector<thread> cars;
    for (int i = 0; i < 10; i++) cars.push_back(thread(car));
    for (int i = 0; i < (int)cars.size(); i++) cars[i].join();
    assert(maxParked <= 3);
    cout << "Max cars parked at once: " << maxParked << " (limit 3)\n";
    advanced::run();
}

// =====================================================================================
// SOLUTION 2 — advanced. C++20's std::counting_semaphore, and an atomic running maximum
// instead of a stats mutex. Read after Solution 1.
// =====================================================================================

// NEW IN THIS FILE (explained in BASICS.md):
//  - counting_semaphore — BASICS §16
//  - compare_exchange_weak to track a maximum — BASICS §18
//  - lambdas — BASICS §13

namespace advanced {
void run() {
    // counting_semaphore<3> parking(3): template arg = max value, constructor arg = starting value.
    std::counting_semaphore<3> parking(3);
    std::atomic<int> parked{0}, maxParked{0};
    std::vector<std::thread> cars;
    for (int i = 0; i < 10; ++i) {
        cars.emplace_back([&] {
            parking.acquire();
            int now = ++parked;
            int prev = maxParked.load();
            while (now > prev && !maxParked.compare_exchange_weak(prev, now)) {}   // raise the max if needed
            std::this_thread::sleep_for(std::chrono::milliseconds(20));
            --parked;
            parking.release();
        });
    }
    for (auto& c : cars) c.join();
    std::cout << "[advanced] max cars parked at once: " << maxParked << " (limit 3)\n";
}
}  // namespace advanced
