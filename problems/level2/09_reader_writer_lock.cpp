// Reader-Writer problem: many readers may read the shared data together; a writer needs it alone.
//  Solution 1: a ReaderWriter class whose read() and write() each do everything in one
//              function: wait for their turn, do the work, leave. Writer-preferring.
//  Solution 2: the follow-ups: fair to readers AND writers, timeouts, the upgrade deadlock.
//  Solution 3: the classic lock()/unlock() class, reader- and writer-preferring, and
//              std::shared_mutex, which is what you'd use in real code.
#include <iostream>
#include <thread>
#include <mutex>
#include <condition_variable>
#include <shared_mutex>
#include <atomic>
#include <vector>
#include <cassert>
#include <string>
#include <chrono>
#include <functional>
#include <map>
#include <set>
#include <deque>
#include <random>
#include <stdexcept>
#include <algorithm>
using namespace std;

// =====================================================================================
// SOLUTION 1 — beginner-friendly. Read this first.
// Plain class, while(...) cv.wait(lock), simple names. This is what to write in an interview.
// =====================================================================================

// NEW IN THIS FILE (explained in BASICS.md):
//  - unique_lock's unlock() and lock(): let go of the mutex in the middle of a function and
//    take it back later — BASICS §4
//  - `waitingWriters` to stop writers starving

namespace followups { void run(); }
namespace advanced { void run(); }

// Many readers may read `data` at the same time; a writer must be alone.
// Writer-preferring: once a writer is waiting, new readers wait too, so writers can't starve.
class ReaderWriter {
    mutex m;
    condition_variable cv;
    int activeReaders;              // readers reading right now
    int waitingWriters;             // writers waiting for their turn
    bool writerActive;              // is a writer writing right now?
    int data;                       // the shared resource

public:
    ReaderWriter() {
        activeReaders = 0;
        waitingWriters = 0;
        writerActive = false;
        data = 0;
    }

    int read() {
        unique_lock<mutex> lock(m);
        while (writerActive || waitingWriters > 0) cv.wait(lock);   // let writers go first
        activeReaders++;
        lock.unlock();                      // release the mutex so other readers can read too

        int value = data;                   // the actual read

        lock.lock();
        activeReaders--;
        if (activeReaders == 0) cv.notify_all();                    // last reader out: a writer may go
        return value;
    }

    void write(int newValue) {
        unique_lock<mutex> lock(m);
        waitingWriters++;
        while (writerActive || activeReaders > 0) cv.wait(lock);    // wait until nobody is inside
        waitingWriters--;
        writerActive = true;
        lock.unlock();                      // writerActive keeps everyone else out

        data = newValue;                    // the actual write

        lock.lock();
        writerActive = false;
        cv.notify_all();                    // wake waiting readers and writers
    }
};
// Reader-preferring instead: in read(), wait only `while (writerActive)` and drop
// waitingWriters. Simpler, but a steady stream of readers then keeps writers out forever.

// ---------- test ----------
ReaderWriter rw;

void writer() {
    for (int i = 1; i <= 3000; i++) rw.write(i);
}

void reader() {
    int last = 0;
    for (int i = 0; i < 3000; i++) {
        int value = rw.read();
        assert(value >= last);              // the writer only counts up, so a read never goes back
        last = value;
    }
}

int main() {
    vector<thread> threads;
    threads.push_back(thread(writer));
    for (int i = 0; i < 5; i++) threads.push_back(thread(reader));
    for (int i = 0; i < (int)threads.size(); i++) threads[i].join();
    assert(rw.read() == 3000);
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
// FOLLOW-UP 1: "Writer preference fixes writer starvation. Now can READERS starve?"
// Why they ask: yes — with writer preference, a steady stream of writers keeps every reader
//   waiting. Each fix for one side starves the other.
// What we propose: serve arrivals in order (fair), but let readers that are next in line go in
//   TOGETHER. Everyone takes a ticket on arrival. A thread may enter only when its ticket is
//   being served; a reader then calls the next ticket straight away (so a run of readers enters
//   at once), while a writer waits for the room to be empty. Nobody waits behind threads that
//   arrived later, so nobody starves. (This is the party-bathroom ticket idea, problem 11.)
//
// FOLLOW-UP 2: "Add tryLock with a timeout."
// Why they ask: real code needs to give up rather than hang (e.g. a request with a deadline).
// What we propose: tryWriteLockFor(ms): wait_until a deadline. With tickets there's a catch —
//   if a thread gives up, its ticket must not block everyone behind it. So a writer that times
//   out marks its ticket as "abandoned", and whoever calls the next ticket skips abandoned ones.
//
// FOLLOW-UP 3: "Can a reader upgrade to a writer?"
// Why they ask: it's a deadlock trap. Two readers both wanting to upgrade each wait for the
//   other to stop reading — forever.
// What we propose: don't offer upgrade(). Release the read lock, take the write lock, and
//   re-check whatever you read (it may have changed in between). If upgrade is required,
//   allow only ONE "upgradeable" reader at a time, so two can never wait on each other.
// ---------------------------------------------------------------------------------------
typedef chrono::steady_clock Clock;

class FairReadWriteLock {
    mutex m;
    condition_variable cv;
    int nextTicket;                 // handed to each arriving thread
    int nowServing;                 // the ticket allowed to try entering now
    int readers;
    bool writing;
    set<int> abandoned;             // tickets of writers that gave up (follow-up 2)

    void callNextTicket() {         // call with the lock held
        nowServing++;
        while (abandoned.count(nowServing)) {       // skip tickets nobody will use
            abandoned.erase(nowServing);
            nowServing++;
        }
        cv.notify_all();
    }

public:
    FairReadWriteLock() {
        nextTicket = 0;
        nowServing = 0;
        readers = 0;
        writing = false;
    }

    void readLock() {
        unique_lock<mutex> lock(m);
        int myTicket = nextTicket;
        nextTicket++;
        while (myTicket != nowServing || writing) cv.wait(lock);
        readers++;
        callNextTicket();           // the next in line may be a reader too: let it in now
    }

    void readUnlock() {
        lock_guard<mutex> lock(m);
        readers--;
        if (readers == 0) cv.notify_all();
    }

    void writeLock() {
        unique_lock<mutex> lock(m);
        int myTicket = nextTicket;
        nextTicket++;
        while (myTicket != nowServing || writing || readers > 0) cv.wait(lock);
        writing = true;
        callNextTicket();           // the next in line waits until I'm done (writing is true)
    }

    // Follow-up 2: returns false if the lock wasn't free within timeoutMs.
    bool tryWriteLockFor(int timeoutMs) {
        unique_lock<mutex> lock(m);
        int myTicket = nextTicket;
        nextTicket++;
        Clock::time_point deadline = Clock::now() + chrono::milliseconds(timeoutMs);
        while (myTicket != nowServing || writing || readers > 0) {
            if (cv.wait_until(lock, deadline) == cv_status::timeout) {
                if (myTicket == nowServing && !writing && readers == 0) break;   // free after all
                if (myTicket == nowServing) callNextTicket();   // my turn came: pass it on
                else abandoned.insert(myTicket);                // not yet: mark it to be skipped
                return false;
            }
        }
        writing = true;
        callNextTicket();
        return true;
    }

    void writeUnlock() {
        lock_guard<mutex> lock(m);
        writing = false;
        cv.notify_all();
    }
};

FairReadWriteLock* rwlock;
atomic<int> activeReaders(0), activeWriters(0);
int sharedCounter = 0;

void readerThread() {
    for (int i = 0; i < 2000; i++) {
        rwlock->readLock();
        activeReaders++;
        assert(activeWriters == 0);
        activeReaders--;
        rwlock->readUnlock();
    }
}

void writerThread() {
    for (int i = 0; i < 1000; i++) {
        rwlock->writeLock();
        activeWriters++;
        assert(activeWriters == 1 && activeReaders == 0);
        sharedCounter++;
        activeWriters--;
        rwlock->writeUnlock();
    }
}

bool impatientResult = true;
void impatientWriter() { impatientResult = rwlock->tryWriteLockFor(30); }

void run() {
    rwlock = new FairReadWriteLock();
    vector<thread> threads;
    for (int i = 0; i < 4; i++) threads.push_back(thread(readerThread));
    for (int i = 0; i < 3; i++) threads.push_back(thread(writerThread));
    for (int i = 0; i < (int)threads.size(); i++) threads[i].join();
    assert(sharedCounter == 3000);

    // A reader holds the lock; a writer that gives up must not block the next reader.
    rwlock->readLock();
    thread w(impatientWriter);
    w.join();
    assert(impatientResult == false);
    rwlock->readUnlock();
    rwlock->readLock();             // would hang if the abandoned ticket weren't skipped
    rwlock->readUnlock();
    delete rwlock;
    cout << "Solution 2 OK: fair to readers and writers, timed writer gives up cleanly\n";
}

}  // namespace followups

// =====================================================================================
// SOLUTION 3 — advanced. Same ideas with more idiomatic C++ (RAII helpers, lambdas,
// templates, std::optional) plus extra variants and follow-ups. Read after Solution 2.
// =====================================================================================

// NEW IN THIS FILE (explained in BASICS.md):
//  - shared_mutex, shared_lock — BASICS §16
//  - templates: one stress<RW>() test that works for all three lock types — BASICS §14

namespace advanced {
class ReaderPreferringRW {
    std::mutex m; std::condition_variable cv;
    int readers = 0; bool writer = false;
public:
    void lock_shared()   { std::unique_lock lk(m); cv.wait(lk, [&] { return !writer; }); ++readers; }
    void unlock_shared() { std::lock_guard lk(m); if (--readers == 0) cv.notify_all(); }
    void lock()          { std::unique_lock lk(m); cv.wait(lk, [&] { return !writer && readers == 0; }); writer = true; }
    void unlock()        { std::lock_guard lk(m); writer = false; cv.notify_all(); }
};

class WriterPreferringRW {
    std::mutex m; std::condition_variable readersCv, writersCv;
    int readers = 0, waitingWriters = 0; bool writer = false;
public:
    void lock_shared() {
        std::unique_lock lk(m);
        readersCv.wait(lk, [&] { return !writer && waitingWriters == 0; });   // yield to waiting writers
        ++readers;
    }
    void unlock_shared() {
        std::lock_guard lk(m);
        if (--readers == 0) writersCv.notify_one();
    }
    void lock() {
        std::unique_lock lk(m);
        ++waitingWriters;
        writersCv.wait(lk, [&] { return !writer && readers == 0; });
        --waitingWriters; writer = true;
    }
    void unlock() {
        std::lock_guard lk(m);
        writer = false;
        if (waitingWriters > 0) writersCv.notify_one(); else readersCv.notify_all();
    }
};

// Test harness: checks the invariant "no writer overlaps anyone" on every access.
template <typename RW>
void stress(const char* name) {
    RW rw; std::atomic<int> activeReaders{0}, activeWriters{0}; long data = 0;
    std::vector<std::thread> ts;
    for (int r = 0; r < 6; ++r) ts.emplace_back([&] {
        for (int i = 0; i < 5000; ++i) {
            std::shared_lock lk(rw);           // works with any type providing lock_shared/unlock_shared
            ++activeReaders; assert(activeWriters == 0); volatile long x = data; (void)x; --activeReaders;
        }
    });
    for (int w = 0; w < 2; ++w) ts.emplace_back([&] {
        for (int i = 0; i < 5000; ++i) {
            std::unique_lock lk(rw);
            assert(++activeWriters == 1 && activeReaders == 0); ++data; --activeWriters;
        }
    });
    for (auto& t : ts) t.join();
    assert(data == 10000);
    std::cout << "Solution 3 OK: " << name << "\n";
}

void run() {
    stress<ReaderPreferringRW>("reader-preferring");
    stress<WriterPreferringRW>("writer-preferring");
    stress<std::shared_mutex>("std::shared_mutex");
}
// Follow-ups: a FAIR lock (ticket/turnstile — Little Book of Semaphores 4.2.6), lock upgrade
// (shared -> exclusive) and why naive upgrade deadlocks when two readers try it at once.
}  // namespace advanced
