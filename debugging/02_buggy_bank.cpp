// DEBUGGING DRILL 2 — 3 bugs. Timebox: 20 minutes.
// 8 threads move money between 10 accounts at random. The total (10,000) must never change.
// Symptoms: the program freezes, usually within a second; once that's fixed, the program
// can still freeze now and then, and the auditor sometimes prints AUDIT FAILED.
// Based on: problems/level2_synchronization/18_deadlock_detection.cpp
#include <iostream>
#include <thread>
#include <mutex>
#include <vector>
#include <random>
using namespace std;

struct Account {
    mutex m;
    long balance = 1000;
};

class Bank {
public:
    vector<Account> accounts;

    Bank(int n) : accounts(n) {}       // creates n accounts with 1000 each

    void transfer(int from, int to, long amount) {
        lock_guard<mutex> lockFrom(accounts[from].m);
        lock_guard<mutex> lockTo(accounts[to].m);
        if (accounts[from].balance < amount) return;
        accounts[from].balance -= amount;
        accounts[to].balance += amount;
    }

    long audit() {                      // total money in the bank
        long total = 0;
        for (int i = 0; i < (int)accounts.size(); i++) total += accounts[i].balance;
        return total;
    }
};

Bank bank(10);

void customer(int seed) {
    mt19937 rng(seed);
    for (int i = 0; i < 100000; i++) {
        int from = rng() % 10;
        int to = rng() % 10;
        bank.transfer(from, to, rng() % 100);
    }
}

void auditor() {
    for (int i = 0; i < 1000; i++) {
        if (bank.audit() != 10000) cout << "AUDIT FAILED\n";
    }
}

int main() {
    vector<thread> customers;
    for (int t = 0; t < 8; t++) customers.push_back(thread(customer, t));
    thread a(auditor);
    for (int t = 0; t < 8; t++) customers[t].join();
    a.join();
    cout << "final total = " << bank.audit() << " (expected 10000)\n";
}
