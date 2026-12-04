// DEBUGGING DRILL 1 — 4 bugs. Timebox: 20 minutes.
// A bounded queue shared by 2 producers and 2 consumers.
// Symptoms: it sometimes loses items, sometimes crashes, and sometimes hangs at shutdown.
// Find and fix every bug. Answers: ANSWERS.md (don't peek).
// Based on: concepts/08_producer_consumer.cpp
#include <iostream>
#include <thread>
#include <mutex>
#include <condition_variable>
#include <queue>
#include <vector>
#include <atomic>
using namespace std;

class Queue {
    queue<int> items;
    int capacity;
    bool closed;
    mutex m;
    condition_variable cv;

public:
    Queue(int capacity) {
        this->capacity = capacity;
        closed = false;
    }

    void push(int item) {
        unique_lock<mutex> lock(m);
        if ((int)items.size() == capacity) cv.wait(lock);
        items.push(item);
        cv.notify_one();
    }

    bool pop(int& item) {
        unique_lock<mutex> lock(m);
        if (items.empty() && !closed) cv.wait(lock);
        if (items.empty()) return false;
        item = items.front();
        items.pop();
        cv.notify_one();
        return true;
    }

    void close() {
        closed = true;
    }
};

Queue q(4);
atomic<long> sum(0);

void producer() {
    for (int i = 1; i <= 10000; i++) q.push(i);
}

void consumer() {
    int item;
    while (q.pop(item)) sum += item;
}

int main() {
    vector<thread> producers, consumers;
    for (int i = 0; i < 2; i++) producers.push_back(thread(producer));
    for (int i = 0; i < 2; i++) consumers.push_back(thread(consumer));
    for (int i = 0; i < 2; i++) producers[i].join();
    q.close();
    for (int i = 0; i < 2; i++) consumers[i].join();
    cout << "sum = " << sum << " (expected " << 2L * 10000 * 10001 / 2 << ")\n";
}
