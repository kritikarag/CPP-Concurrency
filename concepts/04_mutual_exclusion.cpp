// Q4: Mutual exclusion: at most one thread inside the critical section at a time.

// KEY LEARNING POINTS
//  - A CRITICAL SECTION is the code that touches shared data. Mutual exclusion = only one thread
//    may be in it at a time.
//  - Lock through RAII (lock_guard / unique_lock / scoped_lock). The destructor unlocks, so an early
//    return or an exception can't leave the mutex locked forever.
//  - Manual m.lock() / m.unlock() needs an unlock on EVERY way out of the function; forget one and
//    every other thread waits forever. That's why interview code uses lock_guard.
//  - The lock protects DATA, not code: every access to the shared data must take the same mutex.
#include <iostream>
#include <thread>
#include <mutex>
#include <vector>
#include <string>
#include <stdexcept>
#include <cassert>
using namespace std;

// =====================================================================================
// SOLUTION 1 — beginner-friendly. Read this first.
// The same function written two ways: manual lock/unlock, then lock_guard.
// =====================================================================================

// NEW IN THIS FILE (explained in BASICS.md):
//  - m.lock() / m.unlock() — BASICS §2
//  - lock_guard — BASICS §3

namespace advanced { void run(); }

vector<string> logBook;                 // the shared data
mutex logMutex;                         // protects logBook — every access must take it

// Version A: manual locking. Correct, but note the unlock before EVERY return.
bool addEntryManual(string entry) {
    logMutex.lock();
    if (entry.empty()) {
        logMutex.unlock();              // forget this line and the next thread hangs forever
        return false;
    }
    logBook.push_back(entry);
    logMutex.unlock();
    return true;
}

// Version B: lock_guard. Locks when created, unlocks automatically on ANY return.
bool addEntry(string entry) {
    lock_guard<mutex> lock(logMutex);
    if (entry.empty()) return false;    // unlocked here...
    logBook.push_back(entry);
    return true;                        // ...or here
}

void processA() { for (int i = 0; i < 1000; i++) addEntryManual("A"); }
void processB() { for (int i = 0; i < 1000; i++) addEntry("B"); }

int main() {
    thread t1(processA), t2(processB);
    t1.join(); t2.join();
    assert(logBook.size() == 2000);     // without the mutex, push_back from two threads can crash
    cout << "Log has " << logBook.size() << " entries (expected 2000)\n";
    advanced::run();
}

// =====================================================================================
// SOLUTION 2 — advanced. Why RAII matters when the critical section throws, and
// unique_lock when you need to unlock early.
// Read after Solution 1.
// =====================================================================================

// NEW IN THIS FILE (explained in BASICS.md):
//  - exceptions — BASICS §11
//  - unique_lock and unlock() — BASICS §4

namespace advanced {
std::mutex m;
int balance = 100;

void withdraw(int amount) {
    std::lock_guard<std::mutex> lk(m);
    if (amount > balance) throw std::runtime_error("insufficient funds");   // lk still unlocks m
    balance -= amount;
}

int readThenSlowWork() {
    std::unique_lock<std::mutex> lk(m);
    int snapshot = balance;             // read under the lock...
    lk.unlock();                        // ...then release it before slow work nobody else needs to wait for
    return snapshot * 2;
}

void run() {
    try { withdraw(500); } catch (const std::exception& e) { std::cout << "Caught: " << e.what() << "\n"; }
    withdraw(30);                       // would hang here if the throw above had left m locked
    std::cout << "Balance " << balance << ", doubled snapshot " << readThenSlowWork() << "\n";
}
}  // namespace advanced
