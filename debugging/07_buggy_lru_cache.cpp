// DEBUGGING DRILL 7 — 3 bugs. Timebox: 20 minutes.
// A thread-safe LRU cache: a list keeps keys from most to least recently used, and a map
// points from each key to its place in the list.
// Symptoms: the program crashes during the single-threaded check at the start of main; once
// that's fixed the check reports the wrong key evicted; and the multi-threaded part crashes.
// Hint: not every bug here is a concurrency bug.
// Based on: problems/level2_synchronization/20_thread_safe_lru_cache.cpp
#include <iostream>
#include <thread>
#include <mutex>
#include <list>
#include <unordered_map>
#include <vector>
using namespace std;

class LRUCache {
    int capacity;
    list<pair<int, int>> order;                                 // (key, value), front = most recent
    unordered_map<int, list<pair<int, int>>::iterator> where;   // key -> its node in `order`
    mutex m;

public:
    LRUCache(int capacity) {
        this->capacity = capacity;
    }

    // get only READS the cache, so it doesn't need the lock.
    int get(int key) {
        if (where.find(key) == where.end()) return -1;
        auto node = where[key];
        order.splice(order.begin(), order, node);      // move it to the front: just used
        return node->second;
    }

    void put(int key, int value) {
        lock_guard<mutex> lock(m);
        if (where.find(key) != where.end()) {          // key already there: update the value
            where[key]->second = value;
            return;
        }
        if ((int)order.size() == capacity) {           // full: evict the least recently used
            order.pop_back();
        }
        order.push_front(make_pair(key, value));
        where[key] = order.begin();
    }
};

void checkEviction() {                                  // single thread, so concurrency can't be the cause
    LRUCache c(2);
    c.put(1, 1);
    c.put(2, 2);
    c.put(1, 10);                                       // key 1 is now the most recently used
    c.put(3, 3);                                        // so this should evict key 2
    if (c.get(1) == 10 && c.get(2) == -1) cout << "eviction check: OK\n";
    else cout << "eviction check: WRONG KEY EVICTED\n";
}

LRUCache shared(50);

void worker(int seed) {
    for (int i = 0; i < 20000; i++) {
        int key = (seed * 7 + i) % 100;
        if (i % 3 == 0) shared.put(key, i);
        else shared.get(key);
    }
}

int main() {
    checkEviction();
    vector<thread> threads;
    for (int t = 0; t < 4; t++) threads.push_back(thread(worker, t));
    for (int t = 0; t < 4; t++) threads[t].join();
    cout << "stress test finished\n";
}
