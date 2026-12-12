// DEBUGGING DRILL 10 — 4 bugs. Timebox: 25 minutes.
// A scheduler with one background thread that runs each task when its time comes.
// main schedules tasks at +300 ms, +50 ms and +100 ms; they should run in the order
// 50, 100, 300, each close to its time. Then it schedules one more task 10 s away and calls
// stop(), which should return at once (the far-away task is dropped).
// Symptoms: no task ever runs and the program never exits. As you fix things you'll find
// tasks running in the wrong order and late, stop() taking 10 seconds, and a long task
// blocking schedule() in every other thread.
// Based on: problems/level3_system_coding/24_delayed_task_scheduler.cpp
#include <iostream>
#include <thread>
#include <mutex>
#include <condition_variable>
#include <queue>
#include <vector>
#include <functional>
#include <chrono>
using namespace std;

typedef chrono::steady_clock Clock;

struct Task {
    Clock::time_point runAt;
    function<void()> job;
};

// priority_queue puts the "largest" element on top, as decided by this function.
bool operator<(const Task& a, const Task& b) {
    return a.runAt < b.runAt;
}

class DelayedScheduler {
    priority_queue<Task> tasks;
    bool stopping;
    mutex m;
    condition_variable cv;
    thread background;

    void loop() {
        unique_lock<mutex> lock(m);
        while (!stopping) {
            if (tasks.empty()) {
                cv.wait(lock);
                continue;
            }
            Clock::time_point due = tasks.top().runAt;
            if (Clock::now() < due) {
                cv.wait_until(lock, due);       // sleep until the earliest task is due
                continue;                        // woke up: look again (time, new tasks, stop)
            }
            Task task = tasks.top();
            tasks.pop();
            task.job();
        }
    }

public:
    DelayedScheduler() {
        stopping = false;
        background = thread(&DelayedScheduler::loop, this);
    }

    void schedule(int delayMs, function<void()> job) {
        lock_guard<mutex> lock(m);
        Task t;
        t.runAt = Clock::now() + chrono::milliseconds(delayMs);
        t.job = job;
        tasks.push(t);
    }

    void stop() {
        {
            lock_guard<mutex> lock(m);
            stopping = true;
        }
        background.join();
    }
};

Clock::time_point start;
mutex printMutex;

void report(int plannedMs) {
    int actual = chrono::duration_cast<chrono::milliseconds>(Clock::now() - start).count();
    lock_guard<mutex> lock(printMutex);
    cout << "task planned at " << plannedMs << " ms ran at " << actual << " ms\n";
}

int main() {
    start = Clock::now();
    DelayedScheduler s;
    s.schedule(300, bind(report, 300));
    s.schedule(50, bind(report, 50));
    s.schedule(100, bind(report, 100));
    this_thread::sleep_for(chrono::milliseconds(400));

    s.schedule(10000, bind(report, 10000));
    Clock::time_point before = Clock::now();
    s.stop();
    int stopMs = chrono::duration_cast<chrono::milliseconds>(Clock::now() - before).count();
    cout << "stop() took " << stopMs << " ms (expected about 0)\n";
}
