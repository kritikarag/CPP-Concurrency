// DEBUGGING DRILL 3 — 4 bugs. Timebox: 25 minutes.
// A thread pool with 4 workers runs 8 tasks that each take 100 ms.
// Symptoms: only 2 or 3 of the 8 tasks ever print, with the wrong numbers; the ones that run,
// run one at a time (100 ms apart, though there are 4 workers); and once more tasks run, the
// program can hang at the end instead of printing "all done".
// Based on: concepts/11_thread_pool.cpp
#include <iostream>
#include <thread>
#include <mutex>
#include <condition_variable>
#include <queue>
#include <vector>
#include <functional>
#include <chrono>
using namespace std;

class ThreadPool {
    vector<thread> workers;
    queue<function<void()>> tasks;
    mutex m;
    condition_variable cv;
    bool stopping;

    void workerLoop() {
        while (true) {
            unique_lock<mutex> lock(m);
            while (tasks.empty() && !stopping) cv.wait(lock);
            if (stopping) return;
            function<void()> task = tasks.front();
            tasks.pop();
            task();
        }
    }

public:
    ThreadPool(int numThreads) {
        stopping = false;
        for (int i = 0; i < numThreads; i++) workers.push_back(thread(&ThreadPool::workerLoop, this));
    }

    void submit(function<void()> task) {
        lock_guard<mutex> lock(m);
        tasks.push(task);
        cv.notify_one();
    }

    ~ThreadPool() {
        stopping = true;
        for (int i = 0; i < (int)workers.size(); i++) workers[i].join();
    }
};

mutex printMutex;

void printTask(int& id) {
    this_thread::sleep_for(chrono::milliseconds(100));
    lock_guard<mutex> lock(printMutex);
    cout << "task " << id << " done\n";
}

int main() {
    {
        ThreadPool pool(4);
        for (int i = 0; i < 8; i++) {
            pool.submit(bind(printTask, ref(i)));
        }
    }
    cout << "all done\n";
}
