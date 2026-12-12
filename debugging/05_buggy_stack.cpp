// DEBUGGING DRILL 5 — 4 bugs. Timebox: 20 minutes.
// A linked-list stack shared by 4 pushing threads and 4 popping threads.
// Symptoms: the program crashes (double free, corrupted memory); as you fix things, pushed
// values go missing so the poppers never finish, popped values can be garbage, and size()
// can print nonsense.
// Based on: problems/level2_synchronization/07_thread_safe_stack.cpp
#include <iostream>
#include <thread>
#include <mutex>
#include <vector>
#include <atomic>
using namespace std;

struct Node {
    int value;
    Node* next;
};

class SafeStack {
    Node* head;
    int count;
    mutex m;

public:
    SafeStack() {
        head = nullptr;
        count = 0;
    }

    void push(int value) {
        Node* node = new Node;
        node->value = value;
        node->next = head;
        lock_guard<mutex> lock(m);
        head = node;
        count++;
    }

    bool isEmpty() {
        lock_guard<mutex> lock(m);
        return head == nullptr;
    }

    int pop() {                         // caller must check isEmpty() first
        lock_guard<mutex> lock(m);
        Node* oldTop = head;
        head = head->next;
        count--;
        delete oldTop;
        return oldTop->value;
    }

    int size() {
        return count;
    }
};

SafeStack s;
const int PER_THREAD = 10000;
atomic<long long> poppedSum(0);
atomic<int> poppedCount(0);

void pusher() {
    for (int i = 1; i <= PER_THREAD; i++) s.push(i);
}

void popper() {
    while (poppedCount < 4 * PER_THREAD) {
        if (!s.isEmpty()) {
            poppedSum += s.pop();
            poppedCount++;
        }
    }
}

void watcher() {                        // prints the size now and then
    for (int i = 0; i < 5; i++) {
        cout << "size now: " << s.size() << "\n";
        this_thread::sleep_for(chrono::milliseconds(5));
    }
}

int main() {
    vector<thread> threads;
    for (int i = 0; i < 4; i++) threads.push_back(thread(pusher));
    for (int i = 0; i < 4; i++) threads.push_back(thread(popper));
    threads.push_back(thread(watcher));
    for (int i = 0; i < (int)threads.size(); i++) threads[i].join();
    cout << "popped sum = " << poppedSum << " (expected " << 4LL * PER_THREAD * (PER_THREAD + 1) / 2 << ")\n";
}
