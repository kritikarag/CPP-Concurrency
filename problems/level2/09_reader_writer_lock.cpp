// Reader-Writer problem: many readers may read the shared data together; a writer needs it alone.
//  Solution 1: reader-preferring and writer-preferring classes whose read() and write() each
//              do everything in one function: wait for their turn, do the work, leave.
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
//  - a reader count + a writing flag; `waitingWriters` to stop writer starvation
//  - each operation in ONE function: wait for your turn (unique_lock, because cv.wait needs it),
//    do the work without the mutex, then leave (lock_guard: no waiting there) — BASICS §3, §4

namespace followups { void run(); }
namespace advanced { void run(); }

// 1a. Reader-preferring: simplest. Readers never wait for WAITING writers, so writers can starve.
class ReaderPreferring {
    mutex m;
    condition_variable cv;
    int readers;                    // how many readers are inside right now
    bool writing;                   // is a writer inside right now?
    int data;                       // the shared resource

public:
    ReaderPreferring() {
        readers = 0;
        writing = false;
        data = 0;
    }

    int read() {
        {
            unique_lock<mutex> lock(m);
            while (writing) cv.wait(lock);              // readers only wait for an ACTIVE writer
            readers++;
        }
        int value = data;                               // read without the mutex: readers overlap
        {
            lock_guard<mutex> lock(m);
            readers--;
            if (readers == 0) cv.notify_all();          // last reader out lets a writer in
        }
        return value;
    }

    void write(int amount) {
        {
            unique_lock<mutex> lock(m);
            while (writing || readers > 0) cv.wait(lock);   // writer needs the room empty
            writing = true;
        }
        data += amount;                                 // `writing` keeps everyone else out
        {
            lock_guard<mutex> lock(m);
            writing = false;
            cv.notify_all();
        }
    }
};

// 1b. Writer-preferring: as soon as a writer is WAITING, new readers wait too. No writer starvation.
class WriterPreferring {
    mutex m;
    condition_variable cv;
    int readers;
    int waitingWriters;             // writers queued up -> new readers must hold back  <- writer-preferring only
    bool writing;
    int data;

public:
    WriterPreferring() {
        readers = 0;
        waitingWriters = 0;                                                         // <- writer-preferring only
        writing = false;
        data = 0;
    }

    int read() {
        {
            unique_lock<mutex> lock(m);
            while (writing || waitingWriters > 0) cv.wait(lock);                    // <- writer-preferring only
            readers++;
        }
        int value = data;
        {
            lock_guard<mutex> lock(m);
            readers--;
            if (readers == 0) cv.notify_all();
        }
        return value;
    }

    void write(int amount) {
        {
            unique_lock<mutex> lock(m);
            waitingWriters++;                                                       // <- writer-preferring only
            while (writing || readers > 0) cv.wait(lock);
            waitingWriters--;                                                       // <- writer-preferring only
            writing = true;
        }
        data += amount;
        {
            lock_guard<mutex> lock(m);
            writing = false;
            cv.notify_all();
        }
    }
};

// ---------- test ----------
ReaderPreferring rw1;
WriterPreferring rw2;

void reader1() {
    int last = 0;
    for (int i = 0; i < 3000; i++) {
        int value = rw1.read();
        assert(value >= last);                          // writers only add, so a read never goes back
        last = value;
    }
}
void writer1() { for (int i = 0; i < 3000; i++) rw1.write(1); }

void reader2() {
    int last = 0;
    for (int i = 0; i < 3000; i++) {
        int value = rw2.read();
        assert(value >= last);
        last = value;
    }
}
void writer2() { for (int i = 0; i < 3000; i++) rw2.write(1); }

int main() {
    vector<thread> threads;
    for (int i = 0; i < 4; i++) threads.push_back(thread(reader1));
    for (int i = 0; i < 2; i++) threads.push_back(thread(writer1));
    for (int i = 0; i < (int)threads.size(); i++) threads[i].join();
    threads.clear();
    for (int i = 0; i < 4; i++) threads.push_back(thread(reader2));
    for (int i = 0; i < 2; i++) threads.push_back(thread(writer2));
    for (int i = 0; i < (int)threads.size(); i++) threads[i].join();
    assert(rw1.read() == 6000 && rw2.read() == 6000);
    cout << "Solution 1 OK: reader-preferring and writer-preferring\n";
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
// FOLLOW-UP 2: "Add a write with a timeout."
// Why they ask: real code needs to give up rather than hang (e.g. a request with a deadline).
// What we propose: tryWriteFor(amount, ms): wait_until a deadline. With tickets there's a catch:
//   if a thread gives up, its ticket must not block everyone behind it. So a writer that times
//   out either passes its turn on (if its ticket is being served) or marks its ticket as
//   "abandoned", and whoever calls the next ticket skips abandoned ones.
//
// FOLLOW-UP 3: "Can a reader upgrade to a writer?"
// Why they ask: it's a deadlock trap. Two readers both wanting to upgrade each wait for the
//   other to stop reading — forever.
// What we propose: don't offer upgrade(). Finish the read, then call write(), and re-check
//   whatever you read (it may have changed in between). If upgrade is required, allow only ONE
//   "upgradeable" reader at a time, so two can never wait on each other.
// ---------------------------------------------------------------------------------------
typedef chrono::steady_clock Clock;

class FairReaderWriter {
    mutex m;
    condition_variable cv;
    int nextTicket;                 // handed to each arriving thread
    int nowServing;                 // the ticket allowed to try entering now
    int readers;
    bool writing;
    set<int> abandoned;             // tickets of writers that gave up (follow-up 2)
    int data;                       // the shared resource
    int readTimeMs;                 // test aid: pretend each read takes this long

    void callNextTicket() {         // call with the lock held
        nowServing++;
        while (abandoned.count(nowServing)) {       // skip tickets nobody will use
            abandoned.erase(nowServing);
            nowServing++;
        }
        cv.notify_all();
    }

public:
    FairReaderWriter() {
        nextTicket = 0;
        nowServing = 0;
        readers = 0;
        writing = false;
        data = 0;
        readTimeMs = 0;
    }

    int read() {
        int pretendMs;
        {
            unique_lock<mutex> lock(m);
            int myTicket = nextTicket;
            nextTicket++;
            while (myTicket != nowServing || writing) cv.wait(lock);
            readers++;
            callNextTicket();       // the next in line may be a reader too: let it in now
            pretendMs = readTimeMs;
        }
        int value = data;
        if (pretendMs > 0) this_thread::sleep_for(chrono::milliseconds(pretendMs));
        {
            lock_guard<mutex> lock(m);
            readers--;
            if (readers == 0) cv.notify_all();
        }
        return value;
    }

    void write(int amount) {
        {
            unique_lock<mutex> lock(m);
            int myTicket = nextTicket;
            nextTicket++;
            while (myTicket != nowServing || writing || readers > 0) cv.wait(lock);
            writing = true;
            callNextTicket();       // the next in line waits until I'm done (writing is true)
        }
        data += amount;
        {
            lock_guard<mutex> lock(m);
            writing = false;
            cv.notify_all();
        }
    }

    // Follow-up 2: returns false (and writes nothing) if it couldn't get in within timeoutMs.
    bool tryWriteFor(int amount, int timeoutMs) {
        {
            unique_lock<mutex> lock(m);
            int myTicket = nextTicket;
            nextTicket++;
            Clock::time_point deadline = Clock::now() + chrono::milliseconds(timeoutMs);
            while (myTicket != nowServing || writing || readers > 0) {
                if (cv.wait_until(lock, deadline) == cv_status::timeout
                    && (myTicket != nowServing || writing || readers > 0)) {
                    if (myTicket == nowServing) callNextTicket();   // my turn came: pass it on
                    else abandoned.insert(myTicket);                // not yet: skip it later
                    return false;
                }
            }
            writing = true;
            callNextTicket();
        }
        data += amount;
        {
            lock_guard<mutex> lock(m);
            writing = false;
            cv.notify_all();
        }
        return true;
    }

    void setReadTime(int ms) {      // test aid
        lock_guard<mutex> lock(m);
        readTimeMs = ms;
    }
};

// ---------- test ----------
FairReaderWriter fair;

void fairReader() {
    int last = 0;
    for (int i = 0; i < 2000; i++) {
        int value = fair.read();
        assert(value >= last);
        last = value;
    }
}
void fairWriter() { for (int i = 0; i < 1000; i++) fair.write(1); }
void slowReader() { fair.read(); }

void run() {
    vector<thread> threads;
    for (int i = 0; i < 4; i++) threads.push_back(thread(fairReader));
    for (int i = 0; i < 3; i++) threads.push_back(thread(fairWriter));
    for (int i = 0; i < (int)threads.size(); i++) threads[i].join();
    assert(fair.read() == 3000);

    // A slow reader is inside; a writer that gives up must not block whoever comes next.
    fair.setReadTime(100);
    thread r(slowReader);
    this_thread::sleep_for(chrono::milliseconds(20));
    bool wrote = fair.tryWriteFor(1, 30);
    assert(!wrote);
    r.join();
    fair.setReadTime(0);
    assert(fair.read() == 3000);    // would hang if the given-up ticket weren't skipped
    fair.write(1);
    assert(fair.read() == 3001);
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
