// DEBUGGING DRILL 11 — 3 bugs. Timebox: 25 minutes.
// A restaurant: customers place orders, 3 chefs cook them, 2 drivers deliver them.
//   customers --(toCook queue)--> chefs --(toDeliver queue)--> drivers
// When the restaurant closes, every order already placed must still be delivered.
// Symptoms: almost no orders get delivered; and, more rarely, the program crashes or two
// orders get the same id.
// Based on: problems/level3_system_coding/31_restaurant_delivery.cpp
#include <iostream>
#include <thread>
#include <mutex>
#include <condition_variable>
#include <queue>
#include <vector>
#include <chrono>
using namespace std;

class OrderQueue {
    queue<int> orders;
    bool closed;
    mutex m;
    condition_variable cv;

public:
    OrderQueue() { closed = false; }

    void push(int id) {
        lock_guard<mutex> lock(m);
        orders.push(id);
        cv.notify_one();
    }

    bool pop(int& id) {                 // false = closed and empty: time to go home
        unique_lock<mutex> lock(m);
        if (orders.empty() && !closed) cv.wait(lock);
        if (closed && orders.empty()) return false;
        id = orders.front();
        orders.pop();
        return true;
    }

    void close() {
        lock_guard<mutex> lock(m);
        closed = true;
        cv.notify_all();
    }
};

class Restaurant {
    mutex statusMutex;
    vector<int> delivered;              // delivered[id] = 1 once order id is delivered
    OrderQueue toCook, toDeliver;
    vector<thread> chefs, drivers;

    void chefLoop() {
        int id;
        while (toCook.pop(id)) {
            this_thread::sleep_for(chrono::microseconds(200));    // cooking
            toDeliver.push(id);
        }
    }

    void driverLoop() {
        int id;
        while (toDeliver.pop(id)) {
            this_thread::sleep_for(chrono::microseconds(100));    // driving
            lock_guard<mutex> lock(statusMutex);
            delivered[id] = 1;
        }
    }

public:
    Restaurant() {
        for (int i = 0; i < 3; i++) chefs.push_back(thread(&Restaurant::chefLoop, this));
        for (int i = 0; i < 2; i++) drivers.push_back(thread(&Restaurant::driverLoop, this));
    }

    void placeOrder() {
        int id;
        {
            lock_guard<mutex> lock(statusMutex);
            id = delivered.size();
        }
        delivered.push_back(0);
        toCook.push(id);
    }

    void close() {
        toCook.close();
        toDeliver.close();
        for (int i = 0; i < (int)chefs.size(); i++) chefs[i].join();
        for (int i = 0; i < (int)drivers.size(); i++) drivers[i].join();
    }

    int countDelivered() {
        lock_guard<mutex> lock(statusMutex);
        int n = 0;
        for (int i = 0; i < (int)delivered.size(); i++) n += delivered[i];
        return n;
    }
};

Restaurant restaurant;
void customer() { for (int i = 0; i < 100; i++) restaurant.placeOrder(); }

int main() {
    vector<thread> customers;
    for (int i = 0; i < 4; i++) customers.push_back(thread(customer));
    for (int i = 0; i < 4; i++) customers[i].join();
    restaurant.close();
    cout << "delivered " << restaurant.countDelivered() << " of 400 orders\n";
}
