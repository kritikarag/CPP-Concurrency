// DEBUGGING DRILL 4 — 3 bugs. Timebox: 15 minutes. (Warm-up: start here.)
// Two threads print 1..20 in order: one prints the odd numbers, the other the even ones.
// Symptoms: it hangs after printing "1 2"; once that's fixed it prints all 20 numbers and
// then hangs at the end; and (rarely, but it's a real bug) a number could come out of order.
// Based on: problems/level1_ordering/03_odd_even.cpp
#include <iostream>
#include <thread>
#include <mutex>
#include <condition_variable>
using namespace std;

class OddEven {
    int n;
    int current;                    // the next number to print
    mutex m;
    condition_variable cv;

public:
    OddEven(int n) {
        this->n = n;
        current = 1;
    }

    void printOdd() {
        while (true) {
            unique_lock<mutex> lock(m);
            if (current % 2 == 0) cv.wait(lock);        // wait while it's an even number's turn
            if (current > n) return;
            cout << current << " " << flush;          // print under the lock, so in order
            current++;
            cv.notify_one();
        }
    }

    void printEven() {
        while (true) {
            unique_lock<mutex> lock(m);
            while (current % 2 == 1) cv.wait(lock);     // wait while it's an odd number's turn
            if (current > n) break;
            cout << current << " " << flush;          // print under the lock, so in order
            current++;
        }
        cv.notify_one();
    }
};

OddEven printer(20);
void runOdd() { printer.printOdd(); }
void runEven() { printer.printEven(); }

int main() {
    thread a(runOdd), b(runEven);
    a.join();
    b.join();
    cout << "\ndone (expected 1 2 3 ... 20 and then this line)\n";
}
