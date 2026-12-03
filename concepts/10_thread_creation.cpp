// Q10: Creating threads — from a function, with arguments, by reference, and from a member function.

// KEY LEARNING POINTS
//  - thread t(function, arg1, arg2, ...) starts function(arg1, arg2, ...) on a new thread.
//  - Arguments are COPIED into the thread. To let the thread change your variable, wrap it in ref(...),
//    and make sure the variable outlives the thread.
//  - Every thread must be joined (or detached) before the thread object is destroyed, else the
//    program calls terminate() and dies.
//  - detach() is rarely right in interviews: you lose the ability to wait for it or get its result.
#include <iostream>
#include <thread>
#include <mutex>
#include <functional>
#include <string>
#include <cassert>
using namespace std;

// =====================================================================================
// SOLUTION 1 — beginner-friendly. Read this first.
// Plain functions and a plain class, one way of starting a thread per block.
// =====================================================================================

// NEW IN THIS FILE (explained in BASICS.md):
//  - thread with arguments, ref(...) — BASICS §1
//  - this_thread::get_id(): which thread am I? — BASICS §20
//  - a thread running a member function: thread(&Class::method, &object, args) — BASICS §8

namespace advanced { void run(); }

mutex printMutex;

// 1. A plain function with an argument.
void task(int n) {
    lock_guard<mutex> lock(printMutex);
    cout << "Function thread " << n << ", id " << this_thread::get_id() << "\n";
}

// 2. A function that writes its answer into a variable passed by reference.
void computeAnswer(int& out) {
    out = 42;
}

// 3. A member function of a class.
class Greeter {
public:
    string greeting;
    void greet(string name) {
        lock_guard<mutex> lock(printMutex);
        cout << "Member thread: " << greeting << ", " << name << "\n";
    }
};

int main() {
    thread t1(task, 1);                         // runs task(1)
    thread t2(task, 2);                         // runs task(2)

    int result = 0;
    thread t3(computeAnswer, ref(result));      // ref: pass `result` itself, not a copy
    // thread t3(computeAnswer, result);        // without ref this doesn't even compile:
                                                // the thread would get a copy, and int& can't bind to it

    Greeter g;
    g.greeting = "Hello";
    thread t4(&Greeter::greet, &g, "Kritika");  // runs g.greet("Kritika")

    t1.join(); t2.join(); t3.join(); t4.join(); // wait for all four
    assert(result == 42);
    cout << "Result from t3: " << result << "\n";
    advanced::run();
}

// =====================================================================================
// SOLUTION 2 — advanced. Lambdas, and C++20 jthread, which joins itself.
// Read after Solution 1.
// =====================================================================================

// NEW IN THIS FILE (explained in BASICS.md):
//  - lambdas — BASICS §13
//  - jthread and stop_token — BASICS §17

namespace advanced {
void run() {
    std::thread t([] { std::lock_guard<std::mutex> lk(printMutex); std::cout << "Lambda thread\n"; });
    int out = 0;
    std::thread u([&out] { out = 7; });          // a lambda capturing by reference: no std::ref needed
    t.join(); u.join();

    {
        // jthread joins automatically in its destructor, and can be asked to stop.
        std::jthread worker([](std::stop_token st) {
            while (!st.stop_requested()) std::this_thread::sleep_for(std::chrono::milliseconds(1));
        });
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
    }                                              // here: request_stop() + join(), automatically
    std::cout << "Lambda result " << out << ", jthread stopped and joined by itself\n";
}
}  // namespace advanced
