// Thread-safe token-bucket rate limiter.
// Capacity B tokens, refilled at R tokens/sec. tryAcquire() is non-blocking; acquire() blocks.
// Refill is computed lazily from elapsed time — no background thread needed.
// Follow-up: per-user limiting = unordered_map<user, Bucket> sharded by user hash.
#include <iostream>
#include <thread>
#include <mutex>
#include <atomic>
#include <chrono>
#include <vector>
#include <algorithm>
#include <cassert>
#include <string>
#include <functional>
#include <map>
#include <set>
#include <deque>
#include <queue>
#include <list>
#include <random>
#include <stdexcept>
#include <condition_variable>
using namespace std;

// =====================================================================================
// SOLUTION 1 — beginner-friendly. Read this first.
// Plain class, while(...) cv.wait(lock), simple names. This is what to write in an interview.
// =====================================================================================

// NEW IN THIS FILE (explained in BASICS.md):
//  - nowMs(): milliseconds since the program started, so the rest is plain numbers — BASICS §9
//  - computing refills lazily from elapsed time (no background thread)

namespace followups { void run(); }
namespace advanced { void run(); }

// Milliseconds since the program started. The chrono details live only here.
chrono::steady_clock::time_point programStart = chrono::steady_clock::now();
long long nowMs() {
    return chrono::duration_cast<chrono::milliseconds>(chrono::steady_clock::now() - programStart).count();
}

// Token bucket: the bucket holds up to `capacity` tokens and gains `ratePerSecond` tokens every
// second. Each request spends one token. No tokens left -> request rejected.
class RateLimiter {
    mutex m;
    double capacity;
    double ratePerSecond;
    double tokens;
    long long lastRefillMs;             // when we last added tokens

    // Add the tokens earned since the last refill. Called with the lock held.
    void refill() {
        long long now = nowMs();
        double seconds = (now - lastRefillMs) / 1000.0;
        tokens = tokens + seconds * ratePerSecond;
        if (tokens > capacity) tokens = capacity;   // the bucket can't overflow
        lastRefillMs = now;
    }

public:
    RateLimiter(double capacity, double ratePerSecond) {
        this->capacity = capacity;
        this->ratePerSecond = ratePerSecond;
        tokens = capacity;                          // start full: allows an initial burst
        lastRefillMs = nowMs();
    }

    // Non-blocking: true if allowed.
    bool tryAcquire() {
        lock_guard<mutex> lock(m);
        refill();
        if (tokens < 1) return false;
        tokens -= 1;
        return true;
    }

    // Blocking: keep trying, sleeping a little in between. Never sleep while holding the lock.
    void acquire() {
        while (!tryAcquire()) {
            this_thread::sleep_for(chrono::milliseconds(1));
        }
    }
};

// ---------- test ----------
RateLimiter limiter(10, 100);           // burst of 10, then 100 per second
atomic<int> allowed(0);             // atomic: all 8 client threads count into it (BASICS §6)
long long testStartMs;

void client() {
    while (nowMs() - testStartMs < 500) {           // keep trying for half a second
        if (limiter.tryAcquire()) allowed++;
    }
}

int main() {
    testStartMs = nowMs();
    vector<thread> clients;
    for (int i = 0; i < 8; i++) clients.push_back(thread(client));
    for (int i = 0; i < 8; i++) clients[i].join();
    cout << "Allowed in 0.5 s: " << allowed << " (expected about 10 + 50 = 60)\n";
    assert(allowed >= 50 && allowed <= 70);

    long long start = nowMs();
    for (int i = 0; i < 20; i++) limiter.acquire();
    long long ms = nowMs() - start;
    cout << "20 blocking acquires took " << ms << " ms\nSolution 1 OK\n";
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
// FOLLOW-UP 1: "Limit each user separately, not the whole service."
// Why they ask: real rate limits are per user / API key / IP. One bucket for everyone lets a
//   single noisy user use up everybody's budget.
// What we propose: a map from user to their own bucket (tokens + last refill time). One mutex
//   for the map is the simple answer; for heavy traffic, shard the map (several maps, each with
//   its own lock, user -> shard by hash) so different users rarely contend.
//
// FOLLOW-UP 2: "Millions of users come and go. Doesn't the map grow forever?"
// What we propose: remember when each bucket was last used and remove buckets idle for longer
//   than it takes to refill completely — a removed bucket comes back full, which is exactly
//   what it would have been anyway. Here removeIdle() is called by the caller; in a server a
//   background thread would call it every few seconds (and must stop cleanly on shutdown).
//
// FOLLOW-UP 3: "Instead of rejecting, let the caller wait up to T ms for a token."
// What we propose: tryAcquireFor(user, ms). Compute how long until the next token arrives,
//   sleep that long WITHOUT holding the lock, and try again until the deadline passes.
//
// FOLLOW-UP 4: "Many servers share one limit."
// What we propose (explain): keep the bucket in a shared store such as Redis and update it with
//   one atomic script per request; or give each server a share of the rate (rate / servers),
//   which is approximate but needs no coordination.
// ---------------------------------------------------------------------------------------
struct Bucket {
    double tokens;
    long long lastRefillMs;
    long long lastUsedMs;
};

class PerUserLimiter {
    mutex m;
    double capacity;
    double ratePerSecond;
    map<string, Bucket> buckets;

    Bucket& bucketFor(string user, long long now) {     // call with the lock held
        if (buckets.count(user) == 0) {
            Bucket fresh;
            fresh.tokens = capacity;                     // new users start full
            fresh.lastRefillMs = now;
            fresh.lastUsedMs = now;
            buckets[user] = fresh;
        }
        Bucket& b = buckets[user];
        b.tokens = b.tokens + (now - b.lastRefillMs) / 1000.0 * ratePerSecond;
        if (b.tokens > capacity) b.tokens = capacity;
        b.lastRefillMs = now;
        b.lastUsedMs = now;
        return b;
    }

public:
    PerUserLimiter(double capacity, double ratePerSecond) {
        this->capacity = capacity;
        this->ratePerSecond = ratePerSecond;
    }

    bool tryAcquire(string user) {
        lock_guard<mutex> lock(m);
        Bucket& b = bucketFor(user, nowMs());
        if (b.tokens < 1) return false;
        b.tokens -= 1;
        return true;
    }

    // Follow-up 3: wait up to timeoutMs for a token.
    bool tryAcquireFor(string user, int timeoutMs) {
        long long deadline = nowMs() + timeoutMs;
        while (true) {
            long long waitMs;
            {
                lock_guard<mutex> lock(m);
                Bucket& b = bucketFor(user, nowMs());
                if (b.tokens >= 1) {
                    b.tokens -= 1;
                    return true;
                }
                waitMs = (long long)((1 - b.tokens) / ratePerSecond * 1000) + 1;   // until 1 token
            }
            if (nowMs() + waitMs > deadline) return false;        // it won't come in time
            this_thread::sleep_for(chrono::milliseconds(waitMs)); // sleep WITHOUT the lock
        }
    }

    // Follow-up 2: forget users idle for at least idleMs. Returns how many were removed.
    int removeIdle(long long idleMs) {
        lock_guard<mutex> lock(m);
        long long now = nowMs();
        int removed = 0;
        for (map<string, Bucket>::iterator it = buckets.begin(); it != buckets.end();) {
            if (now - it->second.lastUsedMs >= idleMs) {
                it = buckets.erase(it);           // erase returns the next position
                removed++;
            } else {
                it++;
            }
        }
        return removed;
    }

    int trackedUsers() {
        lock_guard<mutex> lock(m);
        return buckets.size();
    }
};

PerUserLimiter* limiter;
atomic<int> allowedAlice(0), allowedBob(0);

void alice() { for (int i = 0; i < 1000; i++) if (limiter->tryAcquire("alice")) allowedAlice++; }
void bob()   { for (int i = 0; i < 1000; i++) if (limiter->tryAcquire("bob")) allowedBob++; }

void run() {
    limiter = new PerUserLimiter(5, 10);         // burst 5, then 10 per second, per user
    long long t0 = nowMs();
    thread a1(alice), a2(alice), b1(bob);
    a1.join(); a2.join(); b1.join();
    long long refills = (nowMs() - t0) / 100 + 1;          // tokens that could have refilled meanwhile
    // Each user gets their own burst of 5 (plus any refills): alice's 2000 attempts can't use
    // bob's budget, and bob still gets his full burst.
    assert(allowedAlice >= 5 && allowedAlice <= 5 + refills);
    assert(allowedBob >= 5 && allowedBob <= 5 + refills);

    long long start = nowMs();
    assert(limiter->tryAcquireFor("alice", 500));          // waits ~100 ms for the next token
    long long waited = nowMs() - start;
    assert(waited >= 50);

    this_thread::sleep_for(chrono::milliseconds(60));
    limiter->tryAcquire("carol");
    int removed = limiter->removeIdle(50);                 // alice and bob idle 60 ms; carol just used
    assert(removed == 2 && limiter->trackedUsers() == 1);
    delete limiter;
    cout << "Solution 2 OK: per-user buckets, waited " << waited << " ms for a token, idle users removed\n";
}

}  // namespace followups

// =====================================================================================
// SOLUTION 3 — advanced. Same ideas with more idiomatic C++ (RAII helpers, lambdas,
// templates, std::optional) plus extra variants and follow-ups. Read after Solution 2.
// =====================================================================================

// NEW IN THIS FILE (explained in BASICS.md):
//  - computing how long to sleep instead of polling every millisecond

namespace advanced {
class TokenBucket {
    using Clock = std::chrono::steady_clock;          // steady: immune to wall-clock jumps
    std::mutex m;
    const double capacity, ratePerSec;
    double tokens;
    Clock::time_point last;
    void refill() {
        auto now = Clock::now();
        tokens = std::min(capacity, tokens + std::chrono::duration<double>(now - last).count() * ratePerSec);
        last = now;
    }
public:
    TokenBucket(double cap, double rate) : capacity(cap), ratePerSec(rate), tokens(cap), last(Clock::now()) {}
    bool tryAcquire(double n = 1) {
        std::lock_guard lk(m);
        refill();
        if (tokens < n) return false;
        tokens -= n; return true;
    }
    void acquire(double n = 1) {
        for (;;) {
            std::chrono::duration<double> wait;
            {
                std::lock_guard lk(m);
                refill();
                if (tokens >= n) { tokens -= n; return; }
                wait = std::chrono::duration<double>((n - tokens) / ratePerSec);
            }
            std::this_thread::sleep_for(wait);         // sleep WITHOUT holding the lock
        }
    }
};

void run() {
    TokenBucket b(10, 100);                            // burst 10, then 100/sec
    std::atomic<int> allowed{0};
    auto start = std::chrono::steady_clock::now();
    std::vector<std::thread> ts;
    for (int t = 0; t < 8; ++t) ts.emplace_back([&] {
        while (std::chrono::steady_clock::now() - start < std::chrono::milliseconds(500))
            if (b.tryAcquire()) ++allowed;
    });
    for (auto& t : ts) t.join();
    std::cout << "Allowed in 0.5s: " << allowed << " (expected about 10 + 50 = 60)\n";
    assert(allowed >= 50 && allowed <= 70);

    auto t0 = std::chrono::steady_clock::now();
    for (int i = 0; i < 30; ++i) b.acquire();          // must wait roughly (30-bucket)/100 s
    auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - t0).count();
    std::cout << "30 blocking acquires took " << ms << " ms\nSolution 3 OK\n";
}
// Compare with: sliding-window log (exact, memory-heavy), fixed window (bursty at edges),
// and a lock-free version storing (tokens, timestamp) packed into one atomic<uint64_t> with CAS.
}  // namespace advanced
