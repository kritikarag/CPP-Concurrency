// Implement `cp` on top of a custom file interface (a common variant: "optimise cp for a
// floppy-to-SSD transfer").
//
// You're given an interface like:
//     int read(char* buf, int n);          // returns bytes read (MAY BE FEWER than n), 0 at EOF, -1 on error
//     int write(const char* buf, int n);   // returns bytes written (MAY BE FEWER than n), -1 on error
// Copy the source file to the destination, correctly and fast.
//
// KEY LEARNING POINTS
//  - Short reads and short writes are normal. The #1 bug is assuming write() wrote everything:
//    always loop until all bytes are written (writeAll below).
//  - 0 from read() means end of file; -1 means error. Handle both.
//  - A plain loop alternates "wait for the source, then wait for the destination". If both are slow
//    (a floppy and a disk), a reader thread and a writer thread joined by a BOUNDED queue overlap
//    the two waits: total time drops from (read time + write time) to roughly the slower of the two.
//  - Bounded, so a fast reader can't fill memory with a 4 GB file while the writer lags (backpressure).
//  - Errors must stop BOTH threads: if the writer fails, the reader may be blocked on a full queue,
//    and if the reader fails, the writer may be blocked on an empty one. A shared "failed" flag that
//    wakes everyone is the fix. Forgetting this is the classic shutdown hang.
#include <iostream>
#include <thread>
#include <mutex>
#include <condition_variable>
#include <atomic>
#include <chrono>
#include <string>
#include <vector>
#include <queue>
#include <deque>
#include <random>
#include <cstring>
#include <algorithm>
#include <cassert>
#include <functional>
#include <map>
#include <set>
#include <list>
#include <stdexcept>
using namespace std;

// =====================================================================================
// SOLUTION 1 — beginner-friendly. Read this first.
// Plain class, while(...) cv.wait(lock), simple names. This is what to write in an interview.
// =====================================================================================

// NEW IN THIS FILE (explained in BASICS.md):
//  - an abstract class (`virtual ... = 0`): the interface you're given; the test supplies a fake one
//  - memcpy(dest, src, n): copy n raw bytes (from <cstring>)
//  - a bounded queue whose push/pop return false once the copy has failed, so threads can stop — BASICS §5
//  - thread(readerLoop, &src, &queue, bufSize): passing pointers to a thread function — BASICS §8

namespace followups { void run(); }
namespace advanced { void run(); }

// The interface from the interview.
class File {
public:
    virtual ~File() {}
    virtual int read(char* buf, int n) = 0;
    virtual int write(const char* buf, int n) = 0;
};

// A fake file for testing: in memory, slow, returns short reads/writes, and can be told to fail.
// Each SlowFile is used by only one thread at a time, so it needs no lock of its own.
class SlowFile : public File {
    string data;
    size_t readPos = 0;
    int maxPerCall, latencyMs, failAfter;      // failAfter = number of successful calls before -1 (-1 = never)
    int calls = 0;
public:
    SlowFile(string initial, int maxPerCall, int latencyMs, int failAfter = -1)
        : data(initial), maxPerCall(maxPerCall), latencyMs(latencyMs), failAfter(failAfter) {}

    int read(char* buf, int n) override {
        this_thread::sleep_for(chrono::milliseconds(latencyMs));
        if (failAfter >= 0 && calls >= failAfter) return -1;
        calls++;
        if (readPos >= data.size()) return 0;
        int k = min({n, maxPerCall, (int)(data.size() - readPos)});
        memcpy(buf, data.data() + readPos, k);
        readPos += k;
        return k;
    }
    int write(const char* buf, int n) override {
        this_thread::sleep_for(chrono::milliseconds(latencyMs));
        if (failAfter >= 0 && calls >= failAfter) return -1;
        calls++;
        int k = min(n, maxPerCall);                // deliberately short writes
        data.append(buf, k);
        return k;
    }
    string contents() { return data; }
};

// Keep calling write() until all n bytes are written. Returns false on error.
bool writeAll(File& f, const char* buf, int n) {
    int done = 0;
    while (done < n) {
        int written = f.write(buf + done, n - done);
        if (written <= 0) return false;
        done += written;
    }
    return true;
}

// Step 1: the simple version. One thread: read a chunk, write it, repeat.
bool copySimple(File& src, File& dst, int bufSize) {
    vector<char> buf(bufSize);
    while (true) {
        int n = src.read(buf.data(), bufSize);
        if (n < 0) return false;                   // read error
        if (n == 0) return true;                   // end of file: done
        if (!writeAll(dst, buf.data(), n)) return false;
    }
}

// Step 2: a bounded queue of chunks between a reader thread and a writer thread.
class ChunkQueue {
    queue<string> chunks;
    int capacity;
    bool finished = false;                         // reader hit end of file
    bool failed = false;                           // someone hit an error: everybody stop
    mutex m;
    condition_variable notFull, notEmpty;

public:
    ChunkQueue(int capacity) { this->capacity = capacity; }

    bool push(string chunk) {                      // false = the copy has failed, stop reading
        unique_lock<mutex> lock(m);
        while ((int)chunks.size() == capacity && !failed) notFull.wait(lock);
        if (failed) return false;
        chunks.push(chunk);
        notEmpty.notify_one();
        return true;
    }

    bool pop(string& chunk) {                      // false = nothing more to write (done, or failed)
        unique_lock<mutex> lock(m);
        while (chunks.empty() && !finished && !failed) notEmpty.wait(lock);
        if (failed || chunks.empty()) return false;
        chunk = chunks.front();
        chunks.pop();
        notFull.notify_one();
        return true;
    }

    void finish() {
        lock_guard<mutex> lock(m);
        finished = true;
        notEmpty.notify_all();
    }

    void fail() {                                  // wake BOTH sides so neither sleeps forever
        lock_guard<mutex> lock(m);
        failed = true;
        notFull.notify_all();
        notEmpty.notify_all();
    }

    bool hasFailed() {
        lock_guard<mutex> lock(m);
        return failed;
    }
};

void readerLoop(File* src, ChunkQueue* q, int bufSize) {
    vector<char> buf(bufSize);
    while (true) {
        int n = src->read(buf.data(), bufSize);
        if (n < 0) { q->fail(); return; }
        if (n == 0) { q->finish(); return; }
        if (!q->push(string(buf.data(), n))) return;      // writer failed: stop
    }
}

bool copyPipelined(File& src, File& dst, int bufSize, int queueCapacity) {
    ChunkQueue q(queueCapacity);
    thread reader(readerLoop, &src, &q, bufSize);
    string chunk;
    while (q.pop(chunk)) {                                 // this thread is the writer
        if (!writeAll(dst, chunk.data(), chunk.size())) { q.fail(); break; }
    }
    reader.join();                                         // always join, success or failure
    return !q.hasFailed();
}

// ---------- test ----------
string makeData(int size) {
    mt19937 rng(7);
    string s(size, ' ');
    for (int i = 0; i < size; i++) s[i] = (char)(rng() & 0xff);
    return s;
}

long long millisSince(chrono::steady_clock::time_point start) {
    return chrono::duration_cast<chrono::milliseconds>(chrono::steady_clock::now() - start).count();
}

int main() {
    string data = makeData(200 * 1024);

    SlowFile src1(data, 4096, 2), dst1("", 3000, 2);
    auto t0 = chrono::steady_clock::now();
    assert(copySimple(src1, dst1, 8192));
    long long simpleMs = millisSince(t0);
    assert(dst1.contents() == data);

    SlowFile src2(data, 4096, 2), dst2("", 3000, 2);
    t0 = chrono::steady_clock::now();
    assert(copyPipelined(src2, dst2, 8192, 4));
    long long pipeMs = millisSince(t0);
    assert(dst2.contents() == data);
    cout << "Simple copy: " << simpleMs << " ms, pipelined: " << pipeMs << " ms\n";
    assert(pipeMs < simpleMs);

    // Errors on either side must make copyPipelined return false WITHOUT hanging.
    SlowFile src3(data, 4096, 1), badDst("", 3000, 1, 10);
    assert(!copyPipelined(src3, badDst, 8192, 2));
    SlowFile badSrc(data, 4096, 1, 5), dst4("", 3000, 1);
    assert(!copyPipelined(badSrc, dst4, 8192, 2));
    cout << "Read and write errors stop both threads\nSolution 1 OK\n";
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
// FOLLOW-UP 1: "read() or write() fails now and then (a flaky network disk). Retry."
// Why they ask: Solution 1 gives up on the first -1. Real I/O has temporary errors.
// What we propose: retry the failed call a few times with a short, growing pause. Because the
//   File interface has no seek, a failed read loses nothing (the position didn't move), and a
//   failed write is simply re-tried with the same bytes.
//
// FOLLOW-UP 2: "How do you know the copy is correct?"
// What we propose: a checksum. The reader computes it over every chunk it read; the writer over
//   every chunk it wrote. If they differ at the end, the copy is corrupt. (FNV-1a here: cheap,
//   good enough to catch mistakes; use SHA-256 against deliberate tampering.)
//
// FOLLOW-UP 3: "The user presses Ctrl-C. Stop the copy cleanly."
// What we propose: a cancel flag both threads check between chunks. On cancel, the queue is
//   failed (Solution 1's fail() wakes both sides) and copy returns 'cancelled'.
//
// FOLLOW-UP 4: "Can several threads write at once to go faster?"
// What we propose (explain): not with this interface — read() and write() use a hidden current
//   position, so two writers would interleave bytes. You'd need positional I/O
//   (pread/pwrite with an offset); then N threads can copy different chunks at once. That's
//   problem 20.
// ---------------------------------------------------------------------------------------
class FlakyFile : public File {    // fails every `failEvery`-th call, temporarily
    SlowFile inner;
    int calls;
    int failEvery;
public:
    FlakyFile(string initial, int failEvery) : inner(initial, 4096, 0) {
        calls = 0;
        this->failEvery = failEvery;
    }
    int read(char* buf, int n) override {
        calls++;
        if (calls % failEvery == 0) return -1;
        return inner.read(buf, n);
    }
    int write(const char* buf, int n) override {
        calls++;
        if (calls % failEvery == 0) return -1;
        return inner.write(buf, n);
    }
    string contents() { return inner.contents(); }
};

const int OK = 0, FAILED_IO = 1, CORRUPT = 2, CANCELLED = 3;

unsigned int checksum(unsigned int hash, const string& chunk) {   // FNV-1a, continued chunk by chunk
    for (int i = 0; i < (int)chunk.size(); i++) {
        hash ^= (unsigned char)chunk[i];
        hash *= 16777619u;
    }
    return hash;
}

int readWithRetry(File& f, char* buf, int n, int retries) {       // follow-up 1
    for (int attempt = 0; ; attempt++) {
        int got = f.read(buf, n);
        if (got >= 0 || attempt == retries) return got;
        this_thread::sleep_for(chrono::microseconds(100 << attempt));
    }
}

bool writeAllWithRetry(File& f, const char* buf, int n, int retries) {
    int done = 0;
    int failuresInARow = 0;
    while (done < n) {
        int written = f.write(buf + done, n - done);
        if (written > 0) {
            done += written;
            failuresInARow = 0;
        } else {
            if (failuresInARow == retries) return false;
            this_thread::sleep_for(chrono::microseconds(100 << failuresInARow));
            failuresInARow++;
        }
    }
    return true;
}

struct CopyJob {                    // what the reader thread needs
    File* src;
    ChunkQueue* queue;
    int bufSize;
    int retries;
    atomic<bool>* cancel;
    unsigned int readHash;
};

void reader2(CopyJob* job) {
    vector<char> buf(job->bufSize);
    while (true) {
        if (*job->cancel) {                                       // follow-up 3
            job->queue->fail();
            return;
        }
        int n = readWithRetry(*job->src, buf.data(), job->bufSize, job->retries);
        if (n < 0) { job->queue->fail(); return; }
        if (n == 0) { job->queue->finish(); return; }
        string chunk(buf.data(), n);
        job->readHash = checksum(job->readHash, chunk);
        if (!job->queue->push(chunk)) return;
    }
}

int copyRobust(File& src, File& dst, int bufSize, int retries, atomic<bool>& cancel) {
    ChunkQueue q(4);
    CopyJob job;
    job.src = &src;
    job.queue = &q;
    job.bufSize = bufSize;
    job.retries = retries;
    job.cancel = &cancel;
    job.readHash = 2166136261u;
    thread reader(reader2, &job);

    unsigned int writeHash = 2166136261u;
    bool writeFailed = false;
    string chunk;
    while (q.pop(chunk)) {
        if (cancel) { q.fail(); break; }
        if (!writeAllWithRetry(dst, chunk.data(), chunk.size(), retries)) {
            writeFailed = true;
            q.fail();
            break;
        }
        writeHash = checksum(writeHash, chunk);
    }
    reader.join();                                                // job.readHash is final now
    if (cancel) return CANCELLED;
    if (writeFailed || q.hasFailed()) return FAILED_IO;
    if (job.readHash != writeHash) return CORRUPT;                // follow-up 2
    return OK;
}

SlowFile* slowSrc;
SlowFile* slowDst;
atomic<bool> userCancel(false);
int cancelledResult = OK;
void copyInBackground() { cancelledResult = copyRobust(*slowSrc, *slowDst, 1024, 3, userCancel); }

void run() {
    string data = makeData(100 * 1024);
    atomic<bool> cancel(false);

    FlakyFile src(data, 5), dst("", 7);                           // both sides fail regularly
    assert(copyRobust(src, dst, 8192, 3, cancel) == OK);          // retries hide the failures
    assert(dst.contents() == data);

    FlakyFile src2(data, 5), dst2("", 7);
    assert(copyRobust(src2, dst2, 8192, 0, cancel) == FAILED_IO); // no retries: the first error ends it

    slowSrc = new SlowFile(data, 1024, 1);
    slowDst = new SlowFile("", 1024, 1);
    thread copier(copyInBackground);
    this_thread::sleep_for(chrono::milliseconds(20));
    userCancel = true;                                            // the user presses Ctrl-C
    copier.join();
    assert(cancelledResult == CANCELLED);
    delete slowSrc;
    delete slowDst;
    cout << "Solution 2 OK: retries survive flaky I/O, checksums match, cancel stops both threads\n";
}

}  // namespace followups

// =====================================================================================
// SOLUTION 3 — advanced. Same ideas with more idiomatic C++ (RAII helpers, lambdas,
// templates, std::optional) plus extra variants and follow-ups. Read after Solution 2.
// =====================================================================================

// NEW IN THIS FILE (explained in BASICS.md):
//  - a fixed pool of reusable buffers instead of allocating a new string per chunk ("double/triple
//    buffering"): two lists of buffer numbers, free and full, passed between the two threads
//  - the buffer CONTENTS are touched without the lock: handing the buffer number over through the
//    mutex is what makes it safe (the mutex creates the happens-before edge) — GLOSSARY
//  - one condition variable for both threads with notify_all: fine with only two threads

namespace advanced {

bool copyWithBufferPool(File& src, File& dst, int numBuffers, int bufSize) {
    std::vector<std::vector<char>> buffers(numBuffers, std::vector<char>(bufSize));
    std::vector<int> length(numBuffers, 0);
    std::deque<int> freeBufs, fullBufs;
    for (int i = 0; i < numBuffers; ++i) freeBufs.push_back(i);
    std::mutex m;
    std::condition_variable cv;
    bool eof = false, failed = false;

    std::thread reader([&] {
        for (;;) {
            int i;
            {
                std::unique_lock lk(m);
                cv.wait(lk, [&] { return !freeBufs.empty() || failed; });
                if (failed) return;
                i = freeBufs.front(); freeBufs.pop_front();
            }
            int n = src.read(buffers[i].data(), bufSize);      // I own buffer i now: no lock needed
            {
                std::lock_guard lk(m);
                if (n < 0) failed = true;
                else if (n == 0) { eof = true; freeBufs.push_back(i); }
                else { length[i] = n; fullBufs.push_back(i); }
            }
            cv.notify_all();
            if (n <= 0) return;
        }
    });

    for (;;) {                                                 // writer
        int i;
        {
            std::unique_lock lk(m);
            cv.wait(lk, [&] { return !fullBufs.empty() || eof || failed; });
            if (failed || fullBufs.empty()) break;             // error, or end of file and drained
            i = fullBufs.front(); fullBufs.pop_front();
        }
        bool ok = writeAll(dst, buffers[i].data(), length[i]);
        {
            std::lock_guard lk(m);
            if (ok) freeBufs.push_back(i); else failed = true;
        }
        cv.notify_all();
        if (!ok) break;
    }
    reader.join();
    std::lock_guard lk(m);
    return !failed;
}

void run() {
    std::string data = makeData(200 * 1024);
    SlowFile src(data, 4096, 2), dst("", 3000, 2);
    auto t0 = std::chrono::steady_clock::now();
    assert(copyWithBufferPool(src, dst, 3, 8192));
    std::cout << "Buffer-pool copy: " << millisSince(t0) << " ms\n";
    assert(dst.contents() == data);

    SlowFile s2(data, 4096, 1), badDst("", 3000, 1, 10);
    assert(!copyWithBufferPool(s2, badDst, 3, 8192));
    SlowFile badSrc(data, 4096, 1, 5), d3("", 3000, 1);
    assert(!copyWithBufferPool(badSrc, d3, 3, 8192));
    SlowFile empty("", 4096, 1), d4("", 3000, 1);
    assert(copyWithBufferPool(empty, d4, 3, 8192) && d4.contents().empty());
    std::cout << "Solution 3 OK\n";
}
}  // namespace advanced

// Interview follow-ups to raise yourself:
//  - Buffer size: bigger chunks mean fewer calls (less per-call overhead) but more memory per buffer.
//    Match the device's block size or a multiple of it (e.g. 64 KB-1 MB).
//  - Floppy-to-SSD specifically: the floppy is the bottleneck, so the goal is to keep it reading
//    continuously; 2-3 buffers are enough because the SSD drains them far faster than they fill.
//  - Several writer threads only help if the destination supports positional writes (pwrite at an
//    offset), as in problem 20. With a plain sequential write(), one writer is the only correct choice.
//  - Durability: call fsync at the end and write to dst.tmp then rename(), so a crash never leaves a
//    half-copied file under the real name.
//  - Partial failure: delete the partial destination, or keep a manifest to resume (problem 20).
