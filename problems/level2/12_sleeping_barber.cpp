// Sleeping Barber
// One barber, a waiting room with N chairs. If no customers, the barber sleeps.
// A customer arriving to a full waiting room leaves. Otherwise they wait, and the barber cuts hair one at a time.
// This is producer-consumer where the producer gives up instead of blocking when full.
#include <iostream>
#include <thread>
#include <mutex>
#include <condition_variable>
#include <atomic>
#include <chrono>
#include <vector>
#include <queue>
#include <cassert>
#include <string>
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
//  - unique_lock released in the middle (lock.unlock() ... lock.lock()) so the slow haircut runs without holding the lock — BASICS §4
//  - two condition variables: one for the barber, one for customers — BASICS §5

namespace followups { void run(); }
namespace advanced { void run(); }

class BarberShop {
    mutex m;
    condition_variable barberCv;    // barber sleeps here when no customers
    condition_variable customerCv;  // customers wait here for their haircut to finish
    int chairs;
    int waitingCustomers;
    int haircutsGiven;              // ticket-style: customer k is done once haircutsGiven > k
    int nextCustomerNumber;
    bool closed;

public:
    int served = 0, turnedAway = 0;

    BarberShop(int chairs) {
        this->chairs = chairs;
        waitingCustomers = 0;
        haircutsGiven = 0;
        nextCustomerNumber = 0;
        closed = false;
    }

    void customer() {
        unique_lock<mutex> lock(m);
        if (waitingCustomers == chairs) {           // no seat: leave without waiting
            turnedAway++;
            return;
        }
        int myNumber = nextCustomerNumber;
        nextCustomerNumber++;
        waitingCustomers++;
        barberCv.notify_one();                      // wake the barber if he's asleep
        while (haircutsGiven <= myNumber) customerCv.wait(lock);
    }

    void barber() {
        while (true) {
            unique_lock<mutex> lock(m);
            while (waitingCustomers == 0 && !closed) barberCv.wait(lock);   // sleep
            if (waitingCustomers == 0 && closed) return;
            waitingCustomers--;                     // take the next customer to the chair
            lock.unlock();                          // give the lock back during the slow part...
            this_thread::sleep_for(chrono::microseconds(300));               // cut hair (no lock held)
            lock.lock();                            // ...and take it again to update shared state (BASICS §4)
            haircutsGiven++;
            served++;
            customerCv.notify_all();
        }
    }

    void close() {
        lock_guard<mutex> lock(m);
        closed = true;
        barberCv.notify_all();
    }
};

// ---------- test ----------
BarberShop shop(3);
void runBarber()   { shop.barber(); }
void runCustomer() { shop.customer(); }

int main() {
    thread barberThread(runBarber);
    vector<thread> customers;
    for (int i = 0; i < 50; i++) {
        customers.push_back(thread(runCustomer));
        this_thread::sleep_for(chrono::microseconds(100));
    }
    for (int i = 0; i < 50; i++) customers[i].join();
    shop.close();
    barberThread.join();
    assert(shop.served + shop.turnedAway == 50);
    cout << "Solution 1 OK: served " << shop.served << ", turned away " << shop.turnedAway << "\n";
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
// FOLLOW-UP 1: "Now there are several barbers."
// Why they ask: Solution 1's customer waits until `haircutsGiven > myNumber`. That only works
//   when haircuts finish in arrival order — with 3 barbers, customer 5 can finish before
//   customer 4, and customer 4 would wrongly think it's done.
// What we propose: track each customer by id. The waiting room is a queue of ids; a barber
//   takes the front id; the customer waits for ITS OWN state to become "done".
//
// FOLLOW-UP 2: "A customer in the waiting room gets impatient and leaves."
// Why they ask: tests that you can remove someone cleanly from shared state.
// What we propose: the customer waits with a deadline. If it passes while they're still in
//   the waiting room (no barber has taken them yet), they remove their id from the queue and
//   leave. If a barber already took them, they stay — the haircut has started.
//
// FOLLOW-UP 3: "Closing time."
// What we propose: as in Solution 1 — new customers are turned away, barbers finish everyone
//   already waiting, then exit.
// ---------------------------------------------------------------------------------------
typedef chrono::steady_clock Clock;
const int WAITING = 0, IN_CHAIR = 1, DONE = 2, LEFT = 3;

class BarberShop2 {
    int chairs;                     // waiting-room seats
    deque<int> waitingRoom;         // ids of customers waiting, in arrival order
    vector<int> state;              // state[id]: WAITING, IN_CHAIR, DONE or LEFT
    bool closed;
    mutex m;
    condition_variable barberCv;    // barbers sleep here
    condition_variable customerCv;  // customers wait here for their own state to change

public:
    int served = 0, turnedAway = 0, gaveUp = 0;     // changed only under the lock

    BarberShop2(int chairs, int maxCustomers) : state(maxCustomers, WAITING) {
        this->chairs = chairs;
        closed = false;
    }

    void customer(int id, int patienceMs) {
        unique_lock<mutex> lock(m);
        if (closed || (int)waitingRoom.size() == chairs) {
            turnedAway++;
            return;
        }
        waitingRoom.push_back(id);
        barberCv.notify_one();
        Clock::time_point deadline = Clock::now() + chrono::milliseconds(patienceMs);
        while (state[id] != DONE) {
            if (state[id] == WAITING && customerCv.wait_until(lock, deadline) == cv_status::timeout
                && state[id] == WAITING) {
                // Still in the waiting room: take myself out of the queue and leave.
                for (int i = 0; i < (int)waitingRoom.size(); i++) {
                    if (waitingRoom[i] == id) {
                        waitingRoom.erase(waitingRoom.begin() + i);
                        break;
                    }
                }
                state[id] = LEFT;
                gaveUp++;
                return;
            }
            if (state[id] == IN_CHAIR) customerCv.wait(lock);   // haircut started: just wait
        }
    }

    void barber() {
        while (true) {
            int id;
            {
                unique_lock<mutex> lock(m);
                while (waitingRoom.empty() && !closed) barberCv.wait(lock);
                if (waitingRoom.empty()) return;            // closed and nobody waiting
                id = waitingRoom.front();
                waitingRoom.pop_front();
                state[id] = IN_CHAIR;
                customerCv.notify_all();                    // that customer stops counting down
            }
            this_thread::sleep_for(chrono::microseconds(400));   // the haircut, no lock held
            {
                lock_guard<mutex> lock(m);
                state[id] = DONE;
                served++;
            }
            customerCv.notify_all();                        // all customers share this CV
        }
    }

    void close() {
        lock_guard<mutex> lock(m);
        closed = true;
        barberCv.notify_all();
    }
};

BarberShop2* shop2;
void runBarber() { shop2->barber(); }
void runCustomer(int id) {
    int patience = 50;
    if (id % 4 == 0) patience = 1;                  // every 4th customer is very impatient
    shop2->customer(id, patience);
}

void run() {
    const int CUSTOMERS = 60;
    shop2 = new BarberShop2(4, CUSTOMERS);
    vector<thread> barbers, customers;
    for (int b = 0; b < 3; b++) barbers.push_back(thread(runBarber));
    for (int i = 0; i < CUSTOMERS; i++) {
        customers.push_back(thread(runCustomer, i));
        this_thread::sleep_for(chrono::microseconds(80));
    }
    for (int i = 0; i < CUSTOMERS; i++) customers[i].join();
    shop2->close();
    for (int b = 0; b < 3; b++) barbers[b].join();
    assert(shop2->served + shop2->turnedAway + shop2->gaveUp == CUSTOMERS);
    cout << "Solution 2 OK: 3 barbers served " << shop2->served << ", turned away " << shop2->turnedAway
         << ", " << shop2->gaveUp << " left impatient\n";
    delete shop2;
}

}  // namespace followups

// =====================================================================================
// SOLUTION 3 — advanced. Same ideas with more idiomatic C++ (RAII helpers, lambdas,
// templates, std::optional) plus extra variants and follow-ups. Read after Solution 2.
// =====================================================================================

// NEW IN THIS FILE (explained in BASICS.md):
//  - queue of customer ids — BASICS §10

namespace advanced {
class BarberShop {
    std::mutex m;
    std::condition_variable customerArrived, haircutDone;
    std::queue<int> waiting;
    const size_t chairs;
    int lastServed = -1;
    bool closed = false;
public:
    std::atomic<int> served{0}, turnedAway{0};
    explicit BarberShop(size_t c) : chairs(c) {}

    bool getHaircut(int id) {                       // customer thread
        std::unique_lock lk(m);
        if (waiting.size() == chairs) { ++turnedAway; return false; }   // balk, don't block
        waiting.push(id);
        customerArrived.notify_one();               // wake the barber if asleep
        haircutDone.wait(lk, [&] { return lastServed >= id; });
        return true;
    }
    void barber() {
        for (;;) {
            std::unique_lock lk(m);
            customerArrived.wait(lk, [&] { return !waiting.empty() || closed; });   // sleep
            if (waiting.empty()) return;
            int id = waiting.front(); waiting.pop();
            lk.unlock();
            std::this_thread::sleep_for(std::chrono::microseconds(300));          // cutting
            lk.lock();
            lastServed = id; ++served;
            haircutDone.notify_all();
        }
    }
    void close() { std::lock_guard lk(m); closed = true; customerArrived.notify_all(); }
};

void run() {
    BarberShop shop(3);
    std::thread barber(&BarberShop::barber, &shop);
    std::vector<std::thread> customers;
    for (int i = 0; i < 50; ++i) {
        customers.emplace_back(&BarberShop::getHaircut, &shop, i);
        std::this_thread::sleep_for(std::chrono::microseconds(100));
    }
    for (auto& c : customers) c.join();
    shop.close(); barber.join();
    assert(shop.served + shop.turnedAway == 50);
    std::cout << "Solution 3 OK: served " << shop.served << ", turned away " << shop.turnedAway << "\n";
}
// Ids are increasing and served FIFO, so "lastServed >= id" tells a customer their cut is done.
// Follow-up: multiple barbers (Little Book of Semaphores 5.3, "Hilzer's barbershop").
}  // namespace advanced
