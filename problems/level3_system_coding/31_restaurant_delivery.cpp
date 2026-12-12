// Restaurant Delivery System Simulation
// Customers place orders. Chefs cook them. Delivery drivers take cooked orders to customers.
// Everyone is a thread, and they all work at the same time:
//
//   customers --(order queue)--> chefs --(ready queue)--> drivers
//
// Requirements:
//  - every order is cooked exactly once and delivered exactly once;
//  - each order's status only moves forward: PLACED -> COOKING -> READY -> OUT -> DELIVERED;
//  - when the restaurant closes, every order already placed still gets delivered, and then
//    all the threads finish (no thread left waiting forever).

// KEY LEARNING POINTS
//  - It's two producer–consumer queues back to back (a PIPELINE). Problem 8's blocking queue,
//    with close(), is the building block.
//  - The interesting part is SHUTDOWN ORDER: close the order queue, wait for the chefs to
//    finish everything left in it, and only THEN close the ready queue. Close the ready queue
//    first and a chef could cook an order that no driver will ever pick up.
//  - Order status lives in one table behind its own mutex; status changes check the order
//    is moving forward one step (catches double-cooking or double-delivery bugs).
#include <iostream>
#include <thread>
#include <mutex>
#include <condition_variable>
#include <queue>
#include <vector>
#include <atomic>
#include <chrono>
#include <optional>
#include <cassert>
#include <string>
#include <functional>
#include <map>
#include <set>
#include <deque>
#include <list>
#include <random>
#include <stdexcept>
#include <algorithm>
using namespace std;

// =====================================================================================
// SOLUTION 1 — beginner-friendly. Read this first.
// Plain classes, while(...) cv.wait(lock), simple names. This is what to write in an interview.
// =====================================================================================

// NEW IN THIS FILE (explained in BASICS.md):
//  - a pipeline: the output queue of one stage is the input queue of the next
//  - enum for the order status — BASICS "Small extras"

namespace followups { void run(); }
namespace advanced { void run(); }

// Unbounded blocking queue with close() (problem 8, simplified).
class OrderQueue {
    mutex m;
    condition_variable cv;
    queue<int> orders;
    bool closed;

public:
    OrderQueue() { closed = false; }

    void push(int orderId) {
        lock_guard<mutex> lock(m);
        orders.push(orderId);
        cv.notify_one();
    }

    // Waits for an order. Returns false when the queue is closed AND empty: time to go home.
    bool pop(int& orderId) {
        unique_lock<mutex> lock(m);
        while (orders.empty() && !closed) cv.wait(lock);
        if (orders.empty()) return false;
        orderId = orders.front();
        orders.pop();
        return true;
    }

    void close() {
        lock_guard<mutex> lock(m);
        closed = true;
        cv.notify_all();            // wake everyone so they see "closed"
    }
};

enum Status { PLACED, COOKING, READY, OUT_FOR_DELIVERY, DELIVERED };

class Restaurant {
    mutex statusMutex;
    vector<Status> status;          // status[orderId]
    OrderQueue toCook;
    OrderQueue toDeliver;
    vector<thread> chefs, drivers;

    void setStatus(int orderId, Status next) {
        lock_guard<mutex> lock(statusMutex);
        assert(status[orderId] + 1 == next);        // must move forward exactly one step
        status[orderId] = next;
    }

    void chefLoop() {
        int id;
        while (toCook.pop(id)) {
            setStatus(id, COOKING);
            this_thread::sleep_for(chrono::microseconds(100));    // cooking (no lock held!)
            setStatus(id, READY);
            toDeliver.push(id);
        }
    }

    void driverLoop() {
        int id;
        while (toDeliver.pop(id)) {
            setStatus(id, OUT_FOR_DELIVERY);
            this_thread::sleep_for(chrono::microseconds(150));    // driving
            setStatus(id, DELIVERED);
        }
    }

public:
    Restaurant(int numChefs, int numDrivers) {
        for (int i = 0; i < numChefs; i++) chefs.push_back(thread(&Restaurant::chefLoop, this));
        for (int i = 0; i < numDrivers; i++) drivers.push_back(thread(&Restaurant::driverLoop, this));
    }

    int placeOrder() {
        int id;
        {
            lock_guard<mutex> lock(statusMutex);
            id = status.size();                     // order ids are 0, 1, 2, ...
            status.push_back(PLACED);
        }
        toCook.push(id);
        return id;
    }

    // Close for the day: finish every order already placed, then stop all threads.
    void close() {
        toCook.close();                                             // 1. no more orders
        for (int i = 0; i < (int)chefs.size(); i++) chefs[i].join(); // 2. chefs finish the backlog
        toDeliver.close();                                          // 3. only now: nothing more to deliver
        for (int i = 0; i < (int)drivers.size(); i++) drivers[i].join();
    }

    int countDelivered() {
        lock_guard<mutex> lock(statusMutex);
        int n = 0;
        for (int i = 0; i < (int)status.size(); i++) if (status[i] == DELIVERED) n++;
        return n;
    }
};

// ---------- test ----------
Restaurant* restaurant;
void runCustomer() { for (int i = 0; i < 100; i++) restaurant->placeOrder(); }

int main() {
    restaurant = new Restaurant(3, 2);
    vector<thread> customers;
    for (int i = 0; i < 4; i++) customers.push_back(thread(runCustomer));
    for (int i = 0; i < (int)customers.size(); i++) customers[i].join();
    restaurant->close();
    assert(restaurant->countDelivered() == 400);
    delete restaurant;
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
// FOLLOW-UP 1: "Orders pile up faster than chefs can cook. Then what?"
// Why they ask: Solution 1's queues are unbounded, so memory grows without limit at rush hour.
// What we propose: a capacity on each queue. placeOrder() blocks while the kitchen queue is full
//   — BACK-PRESSURE: customers are slowed down to the kitchen's speed instead of the backlog
//   growing forever. (A web service would reject with "try later" instead of blocking.)
//
// FOLLOW-UP 2: "VIP orders should be cooked first."
// What we propose: the kitchen queue becomes a priority queue ordered by (VIP first, then
//   arrival order). Keeping arrival order among equals avoids starving older normal orders
//   behind each other; to stop a VIP flood from starving ALL normal orders you'd add ageing.
//
// FOLLOW-UP 3: "A customer cancels."
// What we propose: allowed only while the order is still waiting (PLACED). cancel() changes the
//   status under the status lock; a chef that later pops the order sees CANCELLED and skips it.
//   Once cooking has started, cancel() returns false.
//
// FOLLOW-UP 4: "Shutdown order?" — kept from Solution 1: close the kitchen queue, join the
//   chefs, and only then close the delivery queue and join the drivers.
// ---------------------------------------------------------------------------------------
const int PLACED = 0, COOKING = 1, READY = 2, DELIVERED = 3, CANCELLED = 4;

struct KitchenTicket {
    bool vip;
    long arrival;
    int orderId;
};

bool operator<(const KitchenTicket& a, const KitchenTicket& b) {   // "lower priority than"
    if (a.vip != b.vip) return !a.vip;      // normal < VIP
    return a.arrival > b.arrival;           // later < earlier
}

class Kitchen {                             // bounded priority queue (follow-ups 1 and 2)
    priority_queue<KitchenTicket> tickets;
    int capacity;
    long nextArrival = 0;
    bool closed = false;
    mutex m;
    condition_variable notFull, notEmpty;
public:
    Kitchen(int capacity) { this->capacity = capacity; }

    void push(int orderId, bool vip) {
        unique_lock<mutex> lock(m);
        while ((int)tickets.size() == capacity) notFull.wait(lock);   // back-pressure
        KitchenTicket t;
        t.vip = vip;
        t.arrival = nextArrival;
        nextArrival++;
        t.orderId = orderId;
        tickets.push(t);
        notEmpty.notify_one();
    }

    bool pop(int& orderId) {
        unique_lock<mutex> lock(m);
        while (tickets.empty() && !closed) notEmpty.wait(lock);
        if (tickets.empty()) return false;
        orderId = tickets.top().orderId;
        tickets.pop();
        notFull.notify_one();
        return true;
    }

    void close() {
        lock_guard<mutex> lock(m);
        closed = true;
        notEmpty.notify_all();
    }
};

class Restaurant2 {
    mutex statusMutex;
    vector<int> status;
    Kitchen kitchen;
    OrderQueue toDeliver;                   // Solution 1's queue (unbounded is fine here: chefs are the limit)
    vector<thread> chefs, drivers;

    bool moveStatus(int id, int from, int to) {
        lock_guard<mutex> lock(statusMutex);
        if (status[id] != from) return false;
        status[id] = to;
        return true;
    }

    void chefLoop() {
        int id;
        while (kitchen.pop(id)) {
            if (!moveStatus(id, PLACED, COOKING)) continue;     // cancelled meanwhile: skip it
            this_thread::sleep_for(chrono::microseconds(150));
            moveStatus(id, COOKING, READY);
            toDeliver.push(id);
        }
    }

    void driverLoop() {
        int id;
        while (toDeliver.pop(id)) {
            this_thread::sleep_for(chrono::microseconds(80));
            moveStatus(id, READY, DELIVERED);
        }
    }

public:
    Restaurant2(int numChefs, int numDrivers, int kitchenCapacity) : kitchen(kitchenCapacity) {
        for (int i = 0; i < numChefs; i++) chefs.push_back(thread(&Restaurant2::chefLoop, this));
        for (int i = 0; i < numDrivers; i++) drivers.push_back(thread(&Restaurant2::driverLoop, this));
    }

    int placeOrder(bool vip) {
        int id;
        {
            lock_guard<mutex> lock(statusMutex);
            id = status.size();
            status.push_back(PLACED);
        }
        kitchen.push(id, vip);              // may block: back-pressure (follow-up 1)
        return id;
    }

    bool cancel(int id) { return moveStatus(id, PLACED, CANCELLED); }   // follow-up 3

    void close() {
        kitchen.close();
        for (int i = 0; i < (int)chefs.size(); i++) chefs[i].join();
        toDeliver.close();
        for (int i = 0; i < (int)drivers.size(); i++) drivers[i].join();
    }

    int countWithStatus(int s) {
        lock_guard<mutex> lock(statusMutex);
        int n = 0;
        for (int i = 0; i < (int)status.size(); i++) if (status[i] == s) n++;
        return n;
    }
};

Restaurant2* r2;
atomic<int> cancelled(0);

void customer(int c) {
    for (int i = 0; i < 100; i++) {
        int id = r2->placeOrder(i % 10 == 0);
        if ((i + c) % 9 == 0 && r2->cancel(id)) cancelled++;
    }
}

void run() {
    r2 = new Restaurant2(3, 2, 8);          // the kitchen queue holds at most 8 orders
    vector<thread> customers;
    for (int c = 0; c < 4; c++) customers.push_back(thread(customer, c));
    for (int c = 0; c < 4; c++) customers[c].join();
    r2->close();
    assert(r2->countWithStatus(DELIVERED) + r2->countWithStatus(CANCELLED) == 400);
    assert(r2->countWithStatus(CANCELLED) == cancelled);
    delete r2;

    // VIP first (follow-up 2), checked on the kitchen queue by itself.
    Kitchen k(10);
    k.push(0, false);
    k.push(1, false);
    k.push(2, true);                        // the VIP arrives third...
    k.push(3, false);
    int id;
    k.pop(id);
    assert(id == 2);                        // ...and is cooked first
    k.pop(id);
    assert(id == 0);                        // then the others in arrival order
    k.pop(id);
    assert(id == 1);
    cout << "Solution 2 OK: back-pressure, cancellations skipped, every order delivered or cancelled\n";
}

}  // namespace followups

// =====================================================================================
// SOLUTION 3 — advanced. Follow-ups interviewers add:
//  - VIP orders jump the kitchen queue (priority queue, FIFO among equals);
//  - customers can cancel an order, but only before a chef starts it;
//  - drivers batch: after picking one order, wait a short time for a second so one trip
//    delivers two (a timed wait: wait_for).
// Read after Solution 2.
// =====================================================================================

// NEW IN THIS FILE (explained in BASICS.md):
//  - priority_queue with a comparator — BASICS §10
//  - cv.wait_for with a timeout — BASICS §9
//  - std::optional for "an order, or nothing" — BASICS §14

namespace advanced {
enum class St { Placed, Cooking, Ready, Out, Delivered, Cancelled };

struct Ticket { int id; bool vip; long seq; };
struct KitchenOrder {        // top() = VIP first, then oldest
    bool operator()(const Ticket& a, const Ticket& b) const {
        if (a.vip != b.vip) return !a.vip;
        return a.seq > b.seq;
    }
};

class Kitchen {
    std::mutex m; std::condition_variable cv;
    std::priority_queue<Ticket, std::vector<Ticket>, KitchenOrder> q;
    long seq = 0; bool closed = false;
public:
    void push(int id, bool vip) { { std::lock_guard lk(m); q.push({id, vip, seq++}); } cv.notify_one(); }
    std::optional<Ticket> pop() {
        std::unique_lock lk(m);
        cv.wait(lk, [&] { return !q.empty() || closed; });
        if (q.empty()) return std::nullopt;
        Ticket t = q.top(); q.pop(); return t;
    }
    void close() { { std::lock_guard lk(m); closed = true; } cv.notify_all(); }
};

class Shelf {                // ready orders waiting for a driver
    std::mutex m; std::condition_variable cv;
    std::queue<int> q; bool closed = false;
public:
    void push(int id) { { std::lock_guard lk(m); q.push(id); } cv.notify_one(); }
    std::optional<int> pop() {
        std::unique_lock lk(m);
        cv.wait(lk, [&] { return !q.empty() || closed; });
        if (q.empty()) return std::nullopt;
        int id = q.front(); q.pop(); return id;
    }
    std::optional<int> popFor(std::chrono::milliseconds d) {       // wait at most d
        std::unique_lock lk(m);
        if (!cv.wait_for(lk, d, [&] { return !q.empty() || closed; }) || q.empty()) return std::nullopt;
        int id = q.front(); q.pop(); return id;
    }
    void close() { { std::lock_guard lk(m); closed = true; } cv.notify_all(); }
};

class Restaurant {
    std::mutex sm; std::vector<St> st;
    Kitchen kitchen; Shelf shelf;
    std::vector<std::thread> chefs, drivers;

    // Change status only if it is currently `from`. Returns whether it changed.
    bool move(int id, St from, St to) {
        std::lock_guard lk(sm);
        if (st[id] != from) return false;
        st[id] = to; return true;
    }
public:
    std::atomic<int> trips{0};

    Restaurant(int nChefs, int nDrivers) {
        for (int i = 0; i < nChefs; ++i) chefs.emplace_back([this] {
            while (auto t = kitchen.pop()) {
                if (!move(t->id, St::Placed, St::Cooking)) continue;   // cancelled: skip it
                std::this_thread::sleep_for(std::chrono::microseconds(100));
                move(t->id, St::Cooking, St::Ready);
                shelf.push(t->id);
            }
        });
        for (int i = 0; i < nDrivers; ++i) drivers.emplace_back([this] {
            while (auto first = shelf.pop()) {
                std::vector<int> bag{*first};
                if (auto second = shelf.popFor(std::chrono::milliseconds(1))) bag.push_back(*second);
                for (int id : bag) { bool ok = move(id, St::Ready, St::Out); assert(ok); }
                std::this_thread::sleep_for(std::chrono::microseconds(150));
                for (int id : bag) { bool ok = move(id, St::Out, St::Delivered); assert(ok); }
                ++trips;
            }
        });
    }
    int place(bool vip) {
        int id;
        { std::lock_guard lk(sm); id = (int)st.size(); st.push_back(St::Placed); }
        kitchen.push(id, vip);
        return id;
    }
    bool cancel(int id) { return move(id, St::Placed, St::Cancelled); }   // fails once cooking starts
    void close() {
        kitchen.close(); for (auto& c : chefs) c.join();
        shelf.close();   for (auto& d : drivers) d.join();
    }
    std::pair<int, int> deliveredAndCancelled() {
        std::lock_guard lk(sm);
        int d = 0, c = 0;
        for (St s : st) { d += s == St::Delivered; c += s == St::Cancelled; assert(s == St::Delivered || s == St::Cancelled); }
        return {d, c};
    }
};

void run() {
    Restaurant r(3, 2);
    std::atomic<int> cancelled{0};
    std::vector<std::thread> customers;
    for (int c = 0; c < 4; ++c) customers.emplace_back([&, c] {
        for (int i = 0; i < 100; ++i) {
            int id = r.place(/*vip=*/i % 10 == 0);
            if ((i + c) % 7 == 0 && r.cancel(id)) ++cancelled;          // changed my mind
        }
    });
    for (auto& t : customers) t.join();
    r.close();
    auto [delivered, cancelledCount] = r.deliveredAndCancelled();
    assert(delivered + cancelledCount == 400 && cancelledCount == cancelled);
    std::cout << "Solution 3 OK: " << delivered << " delivered in " << r.trips << " trips, "
              << cancelledCount << " cancelled before cooking\n";
}
// Discuss: bounded queues give back-pressure (customers wait when the kitchen is swamped instead
// of the backlog growing without limit). Batching trades a little latency for fewer trips — the
// same trade-off as batching disk writes or network packets. To scale out, each stage becomes a
// service and each queue a message queue (Kafka/SQS); the shutdown-order logic stays the same.
}  // namespace advanced
