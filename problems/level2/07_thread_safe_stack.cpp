// Thread-safe stack on a linked list, O(1) push and pop.
// Key interview point: separate top() + pop() is racy even when each is locked,
// because another thread can pop between them. So pop() returns the value.
#include <iostream>
#include <thread>
#include <mutex>
#include <atomic>
#include <chrono>
#include <vector>
#include <optional>
#include <memory>
#include <cassert>
using namespace std;

// =====================================================================================
// SOLUTION 1 — beginner-friendly. Read this first.
// Plain class, while(...) cv.wait(lock), simple names. This is what to write in an interview.
// =====================================================================================

// NEW IN THIS FILE (explained in BASICS.md):
//  - a linked list built by hand: struct Node, `new` and `delete` — BASICS "Small extras"
//  - lock_guard and why there's no unlock line — BASICS §3
//  - returning bool + an output parameter `int& value` instead of a separate top()
//  - atomic<long long> counters in the test — BASICS §6

namespace advanced { void run(); }

// WHERE IS THE UNLOCK? (read this if lock_guard is new to you)
// `lock_guard<mutex> lock(m);` locks m when it is created, and unlocks m automatically when
// `lock` is destroyed — which happens the moment the function returns, by ANY return statement
// (or if an exception is thrown). So there is no unlock line to write, and lock_guard doesn't
// even have an unlock() method. pop() below has two returns; both unlock automatically.
//
// The same pop() with manual locking would need an unlock before EVERY exit:
//     m.lock();
//     if (head == nullptr) { m.unlock(); return false; }   // forget this one -> every thread hangs
//     ...
//     m.unlock();
//     return true;
// This pattern (an object whose constructor acquires and destructor releases) is called RAII.
// More in BASICS.md.

// The stack is a singly linked list. `head` points at the TOP node, so both push and pop only
// touch the front of the list: O(1), no walking.
//
//   push(3) onto  head -> [2] -> [1] -> null      gives   head -> [3] -> [2] -> [1] -> null
//   pop()   from  head -> [3] -> [2] -> [1] -> null gives  head -> [2] -> [1] -> null  (returns 3)
struct Node {
    int value;
    Node* next;
};

class SafeStack {
    Node* head;                         // top of the stack; nullptr when empty
    int count;
    mutex m;                            // guards head, count and every node's next

public:
    SafeStack() {
        head = nullptr;
        count = 0;
    }

    ~SafeStack() {                      // free whatever is left (no other thread uses it now)
        while (head != nullptr) {
            Node* next = head->next;
            delete head;
            head = next;
        }
    }

    void push(int value) {
        Node* node = new Node;          // build the node BEFORE locking: keeps the lock short
        node->value = value;
        lock_guard<mutex> lock(m);      // locked from here...
        node->next = head;              // new node points at the old top
        head = node;                    // and becomes the new top
        count++;
    }                                   // ...to here: `lock` is destroyed, m is unlocked

    // Returns false if the stack is empty. Check-and-remove happen under ONE lock,
    // so no other thread can pop in between (separate top() + pop() would race).
    bool pop(int& value) {
        Node* oldTop;
        {
            lock_guard<mutex> lock(m);
            if (head == nullptr) return false;   // empty (unlocks here)
            oldTop = head;
            head = head->next;                   // unlink the top node
            count--;
        }                                        // unlocked here
        value = oldTop->value;          // safe without the lock: no other thread can reach
        delete oldTop;                  // oldTop any more, because it's no longer in the list
        return true;
    }

    int size() {
        lock_guard<mutex> lock(m);
        return count;
    }
};
// The same stack on a vector: shorter, and fine when the interviewer doesn't insist on a
// linked list. The locking is identical; only the storage changes. vector::push_back is O(1)
// on average (it occasionally copies everything into a bigger block), while the linked list
// is O(1) every time but allocates a node per push.
class VectorStack {
    vector<int> items;
    mutex m;

public:
    void push(int value) {
        lock_guard<mutex> lock(m);
        items.push_back(value);
    }

    bool pop(int& value) {
        lock_guard<mutex> lock(m);
        if (items.empty()) return false;    // unlocks here (lock destroyed on return)
        value = items.back();               // read the top...
        items.pop_back();                   // ...and remove it, under the SAME lock
        return true;                        // ...or unlocks here
    }

    int size() {
        lock_guard<mutex> lock(m);
        return items.size();
    }
};

// ---------- test ----------
// The same test runs on both stacks: 4 threads push 1..10000 each, 4 threads pop until
// everything is gone, and the sum of popped values must match the sum pushed.
SafeStack* listStack;
VectorStack* vectorStack;
bool useList;                        // which stack the threads below should use
atomic<long long> poppedSum(0);      // atomic: many threads add to it safely without a mutex (BASICS §6)
atomic<int> poppedCount(0);
const int PER_THREAD = 10000;

void pusher() {
    for (int i = 1; i <= PER_THREAD; i++) {
        if (useList) listStack->push(i);
        else vectorStack->push(i);
    }
}
void popper() {
    int value;
    while (poppedCount < 4 * PER_THREAD) {
        bool got;
        if (useList) got = listStack->pop(value);
        else got = vectorStack->pop(value);
        if (got) {
            poppedSum += value;
            poppedCount++;
        }
    }
}

void runTest(bool list) {
    useList = list;
    poppedSum = 0;
    poppedCount = 0;
    vector<thread> threads;
    for (int i = 0; i < 4; i++) threads.push_back(thread(pusher));
    for (int i = 0; i < 4; i++) threads.push_back(thread(popper));
    for (int i = 0; i < (int)threads.size(); i++) threads[i].join();
    assert(poppedSum == 4LL * PER_THREAD * (PER_THREAD + 1) / 2);
}

int main() {
    listStack = new SafeStack();
    vectorStack = new VectorStack();
    runTest(true);
    assert(listStack->size() == 0);
    runTest(false);
    assert(vectorStack->size() == 0);
    delete listStack;
    delete vectorStack;
    cout << "Solution 1 OK: linked-list and vector stacks, every value popped exactly once\n";
    advanced::run();
}

// =====================================================================================
// SOLUTION 2 — advanced. Same ideas with more idiomatic C++ (RAII helpers, lambdas,
// templates, std::optional) plus extra variants and follow-ups. Read after Solution 1.
// =====================================================================================

// NEW IN THIS FILE (explained in BASICS.md):
//  - a linked list built from unique_ptr nodes — BASICS §15
//  - optional<T> as the return type of pop() — BASICS §14
//  - templates, `mutable mutex` — BASICS §14, extras
//  - doing allocation and deallocation OUTSIDE the lock to keep it short

namespace advanced {
template <typename T>
class ThreadSafeStack {
    struct Node { T value; std::unique_ptr<Node> next; };
    std::unique_ptr<Node> head;
    mutable std::mutex m;
    size_t count = 0;
public:
    void push(T v) {
        auto n = std::make_unique<Node>(Node{std::move(v), nullptr});  // allocate outside the lock
        std::lock_guard lk(m);
        n->next = std::move(head);
        head = std::move(n);
        ++count;
    }
    std::optional<T> pop() {                                           // check-and-remove is one atomic step
        std::unique_ptr<Node> old;
        {
            std::lock_guard lk(m);
            if (!head) return std::nullopt;
            old = std::move(head);
            head = std::move(old->next);
            --count;
        }
        return std::move(old->value);                                  // node freed outside the lock
    }
    size_t size() const { std::lock_guard lk(m); return count; }
};

void run() {
    ThreadSafeStack<int> s;
    const int P = 4, PER = 20000;
    std::atomic<long> popped{0}, sum{0};
    std::vector<std::thread> ts;
    for (int p = 0; p < P; ++p) ts.emplace_back([&, p] { for (int i = 0; i < PER; ++i) s.push(p * PER + i); });
    for (int c = 0; c < P; ++c) ts.emplace_back([&] {
        while (popped < P * PER) if (auto v = s.pop()) { sum += *v; ++popped; }
    });
    for (auto& t : ts) t.join();
    long n = (long)P * PER;
    assert(sum == n * (n - 1) / 2 && s.size() == 0);
    std::cout << "Solution 2 OK: every pushed value popped exactly once\n";
}
// Follow-ups: a lock-free Treiber stack with compare_exchange (and why the ABA problem
// needs tagged pointers or hazard pointers), and a blocking wait_and_pop().
}  // namespace advanced
