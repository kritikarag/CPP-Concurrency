// Concurrent hash map with lock striping.
// One global lock serialises everything; one lock per bucket wastes memory.
// Striping: S locks, bucket b is guarded by lock b % S. Readers use shared locks.
// Resize must take ALL stripe locks (in index order, to avoid deadlock).
#include <iostream>
#include <thread>
#include <mutex>
#include <shared_mutex>
#include <atomic>
#include <functional>
#include <vector>
#include <list>
#include <optional>
#include <cassert>
#include <string>
#include <chrono>
#include <map>
#include <set>
#include <deque>
#include <queue>
#include <random>
#include <stdexcept>
#include <algorithm>
#include <condition_variable>
using namespace std;

// =====================================================================================
// SOLUTION 1 — beginner-friendly. Read this first.
// Plain class, while(...) cv.wait(lock), simple names. This is what to write in an interview.
// =====================================================================================

// NEW IN THIS FILE (explained in BASICS.md):
//  - vector<mutex>: one lock per bucket (mutexes can't be copied, so the vector is sized once in the constructor and never resized)
//  - pair and list — BASICS §10

namespace followups { void run(); }
namespace advanced { void run(); }

// Simple version: a fixed number of buckets, and EACH BUCKET HAS ITS OWN LOCK.
// Two threads only block each other if their keys land in the same bucket.
// (Growing the table, and sharing one lock between several buckets — "striping" — are in Solution 2.)
const int NUM_BUCKETS = 64;

class ConcurrentMap {
    vector<list<pair<int, int>>> buckets;       // each bucket is a small list of (key, value)
    vector<mutex> locks;                        // locks[i] protects buckets[i]

    int bucketFor(int key) {
        return ((key % NUM_BUCKETS) + NUM_BUCKETS) % NUM_BUCKETS;   // also works for negative keys
    }

public:
    // `: buckets(...), locks(...)` is an initializer list: it builds the members before the body runs.
    // A mutex can't be copied or moved, so the vector of mutexes must be created at its final size here.
    ConcurrentMap() : buckets(NUM_BUCKETS), locks(NUM_BUCKETS) {}

    void put(int key, int value) {
        int b = bucketFor(key);
        lock_guard<mutex> lock(locks[b]);       // lock just this one bucket
        for (auto& entry : buckets[b]) {
            if (entry.first == key) {           // key exists: update
                entry.second = value;
                return;
            }
        }
        buckets[b].push_back({key, value});
    }

    // Returns true and sets `value` if the key exists.
    bool get(int key, int& value) {
        int b = bucketFor(key);
        lock_guard<mutex> lock(locks[b]);
        for (auto& entry : buckets[b]) {
            if (entry.first == key) {
                value = entry.second;
                return true;
            }
        }
        return false;
    }

    int totalSize() {
        int total = 0;
        for (int b = 0; b < NUM_BUCKETS; b++) {  // lock buckets one at a time, in order
            lock_guard<mutex> lock(locks[b]);
            total += buckets[b].size();
        }
        return total;
    }
};

// ---------- test ----------
ConcurrentMap table;
void writer(int id) {
    for (int i = 0; i < 5000; i++) {
        int key = id * 5000 + i;
        table.put(key, key * 2);
        int value;
        assert(table.get(key, value) && value == key * 2);
    }
}

int main() {
    vector<thread> threads;
    for (int i = 0; i < 8; i++) threads.push_back(thread(writer, i));
    for (int i = 0; i < 8; i++) threads[i].join();
    assert(table.totalSize() == 40000);
    cout << "Solution 1 OK: 40000 keys, all present\n";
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
// FOLLOW-UP 1: "The map gets full. Grow it."
// Why they ask: with a fixed 64 buckets, a million keys means long lists in every bucket.
//   Growing (rehashing) touches EVERY bucket, so it must not run while anyone else is inside.
// What we propose: count the keys; when there are more than 2 per bucket on average, double
//   the bucket count. resize() takes ALL the locks, always in index order (so two threads
//   resizing at once can't deadlock), then re-checks that a resize is still needed — another
//   thread may have done it while we waited — and moves every entry to its new bucket.
//
// FOLLOW-UP 2: "One lock per bucket means millions of locks. Use fewer."
// What we propose: lock STRIPING: a fixed set of 16 locks; bucket b is protected by lock
//   b % 16. The trick that keeps this correct while the table grows: the lock is chosen from
//   the KEY (key % 16), and the bucket count is always a multiple of 16, so a key's bucket
//   (key % bucketCount) always falls under the same lock (key % 16) no matter the table size.
//
// FOLLOW-UP 3: "Add remove()."
// What we propose: same as get/put — lock the key's stripe, find the entry, erase it.
//
// FOLLOW-UP 4: "Mostly reads. Can readers share?"
// What we propose (explain): give each stripe a reader–writer lock so get() calls on the same
//   stripe run together (problem 9). Only worth it if gets are slow or very frequent.
// ---------------------------------------------------------------------------------------
const int NUM_LOCKS = 16;

class GrowingMap {
    vector<list<pair<int, int>>> buckets;   // size is always a multiple of NUM_LOCKS
    vector<mutex> locks;                    // locks[s] protects every bucket b with b % NUM_LOCKS == s
    atomic<int> count;                      // number of keys (atomic: updated under different locks)

    int positive(int key) { return key < 0 ? -key : key; }
    int stripeFor(int key) { return positive(key) % NUM_LOCKS; }

    void resize() {
        for (int s = 0; s < NUM_LOCKS; s++) locks[s].lock();        // ALL locks, in order
        if (count > 2 * (int)buckets.size()) {                     // still needed? (re-check)
            vector<list<pair<int, int>>> bigger(buckets.size() * 2);
            for (int b = 0; b < (int)buckets.size(); b++) {
                for (list<pair<int, int>>::iterator it = buckets[b].begin(); it != buckets[b].end(); it++) {
                    bigger[positive(it->first) % bigger.size()].push_back(*it);
                }
            }
            buckets.swap(bigger);
        }
        for (int s = NUM_LOCKS - 1; s >= 0; s--) locks[s].unlock();
    }

public:
    GrowingMap() : buckets(NUM_LOCKS), locks(NUM_LOCKS) {
        count = 0;
    }

    void put(int key, int value) {
        bool needResize = false;
        {
            lock_guard<mutex> lock(locks[stripeFor(key)]);
            list<pair<int, int>>& bucket = buckets[positive(key) % buckets.size()];
            bool found = false;
            for (list<pair<int, int>>::iterator it = bucket.begin(); it != bucket.end(); it++) {
                if (it->first == key) {
                    it->second = value;
                    found = true;
                    break;
                }
            }
            if (!found) {
                bucket.push_back(make_pair(key, value));
                count++;
                needResize = count > 2 * (int)buckets.size();
            }
        }                                                  // release my stripe BEFORE resizing:
        if (needResize) resize();                          // resize needs every lock, including mine
    }

    bool get(int key, int& value) {
        lock_guard<mutex> lock(locks[stripeFor(key)]);
        list<pair<int, int>>& bucket = buckets[positive(key) % buckets.size()];
        for (list<pair<int, int>>::iterator it = bucket.begin(); it != bucket.end(); it++) {
            if (it->first == key) {
                value = it->second;
                return true;
            }
        }
        return false;
    }

    bool remove(int key) {                                 // follow-up 3
        lock_guard<mutex> lock(locks[stripeFor(key)]);
        list<pair<int, int>>& bucket = buckets[positive(key) % buckets.size()];
        for (list<pair<int, int>>::iterator it = bucket.begin(); it != bucket.end(); it++) {
            if (it->first == key) {
                bucket.erase(it);
                count--;
                return true;
            }
        }
        return false;
    }

    int size() { return count; }

    int bucketCount() {
        lock_guard<mutex> lock(locks[0]);                  // any one lock keeps the size stable
        return buckets.size();
    }
};

GrowingMap* gm;

void writer(int id) {
    for (int i = 0; i < 4000; i++) {
        int key = id * 4000 + i;
        gm->put(key, key * 3);
        int value;
        assert(gm->get(key, value) && value == key * 3);
        if (i % 4 == 0) assert(gm->remove(key));          // remove a quarter of them again
    }
}

void run() {
    gm = new GrowingMap();
    vector<thread> threads;
    for (int i = 0; i < 6; i++) threads.push_back(thread(writer, i));
    for (int i = 0; i < 6; i++) threads[i].join();
    assert(gm->size() == 6 * 3000);
    for (int id = 0; id < 6; id++) {
        for (int i = 0; i < 4000; i++) {
            int key = id * 4000 + i, value;
            bool present = gm->get(key, value);
            assert(present == (i % 4 != 0));
        }
    }
    cout << "Solution 2 OK: grew from 16 to " << gm->bucketCount() << " buckets with 16 striped locks, "
         << gm->size() << " keys correct\n";
    delete gm;
}

}  // namespace followups

// =====================================================================================
// SOLUTION 3 — advanced. Same ideas with more idiomatic C++ (RAII helpers, lambdas,
// templates, std::optional) plus extra variants and follow-ups. Read after Solution 2.
// =====================================================================================

// NEW IN THIS FILE (explained in BASICS.md):
//  - shared_mutex for readers vs writers — BASICS §16
//  - taking ALL locks in index order to resize safely; re-checking the size after locking

namespace advanced {
template <typename K, typename V, size_t STRIPES = 16>
class StripedMap {
    std::vector<std::list<std::pair<K, V>>> buckets;
    mutable std::vector<std::shared_mutex> locks;
    std::atomic<size_t> count{0};
    std::atomic<size_t> nBuckets;                             // read without a lock, so atomic

    size_t bucketOf(const K& k, size_t n) const { return std::hash<K>{}(k) % n; }
    void maybeResize() {
        if (count.load() < nBuckets.load() * 2) return;
        std::vector<std::unique_lock<std::shared_mutex>> all;
        for (auto& l : locks) all.emplace_back(l);            // fixed order: 0..S-1
        if (count.load() < buckets.size() * 2) return;        // someone else resized
        std::vector<std::list<std::pair<K, V>>> nb(buckets.size() * 2);
        for (auto& b : buckets) for (auto& kv : b) nb[bucketOf(kv.first, nb.size())].push_back(std::move(kv));
        buckets.swap(nb);
        nBuckets.store(buckets.size());                       // published while holding every stripe
    }
public:
    StripedMap() : buckets(STRIPES * 4), locks(STRIPES), nBuckets(STRIPES * 4) {}

    std::optional<V> get(const K& k) const {
        for (;;) {
            size_t n = nBuckets.load(); size_t b = bucketOf(k, n);
            std::shared_lock lk(locks[b % STRIPES]);
            if (n != nBuckets.load()) continue;                // resized between reading n and locking
            for (auto& kv : buckets[b]) if (kv.first == k) return kv.second;
            return std::nullopt;
        }
    }
    void put(const K& k, V v) {
        for (;;) {
            size_t n = nBuckets.load(); size_t b = bucketOf(k, n);
            std::unique_lock lk(locks[b % STRIPES]);
            if (n != nBuckets.load()) continue;
            for (auto& kv : buckets[b]) if (kv.first == k) { kv.second = std::move(v); return; }
            buckets[b].emplace_back(k, std::move(v)); ++count;
            break;
        }
        maybeResize();
    }
    size_t size() const { return count; }
};

void run() {
    StripedMap<int, int> m;
    std::vector<std::thread> ts;
    for (int t = 0; t < 8; ++t) ts.emplace_back([&, t] {
        for (int i = 0; i < 5000; ++i) {
            int k = t * 5000 + i;
            m.put(k, k * 2);
            auto v = m.get(k); assert(v && *v == k * 2);
            if (i % 7 == 0) m.get(k / 2);
        }
    });
    for (auto& t : ts) t.join();
    assert(m.size() == 40000);
    for (int k = 0; k < 40000; k += 997) assert(*m.get(k) == k * 2);
    std::cout << "Solution 3 OK: 40000 keys across resizes, all present\n";
}
// Why the re-check: between reading nBuckets and locking the stripe, another thread may resize.
// Resizing needs every stripe lock, so once we hold ours, nBuckets can't change under us.
}  // namespace advanced
