// DEBUGGING DRILL 9 — 3 bugs. Timebox: 25 minutes.
// 4 worker threads run 12 jobs. Some jobs depend on others: a job may only start after all
// the jobs it depends on have finished. Each job takes 20 ms.
// Symptoms: it takes about 240 ms even though 4 workers should finish in about 100 ms; once
// that's fixed, it hangs at the end; and (rarely) a job can run twice or never.
// Based on: problems/level3_system_coding/25_job_scheduler_dag.cpp
#include <iostream>
#include <thread>
#include <mutex>
#include <condition_variable>
#include <queue>
#include <vector>
#include <chrono>
using namespace std;

const int JOBS = 12;

class Scheduler {
    vector<vector<int>> children;        // children[j]: jobs that depend on job j
    vector<int> remaining;               // remaining[j]: unfinished jobs that j still waits for
    queue<int> ready;                    // jobs whose dependencies are all done
    int finished;
    mutex m;
    condition_variable cv;

public:
    vector<int> timesRun;                // how many times each job ran (should be 1 each)

    Scheduler() : children(JOBS), remaining(JOBS, 0), timesRun(JOBS, 0) {
        finished = 0;
    }

    void addDependency(int job, int dependsOn) {       // call before starting the workers
        children[dependsOn].push_back(job);
        remaining[job]++;
    }

    void start() {
        for (int j = 0; j < JOBS; j++) {
            if (remaining[j] == 0) ready.push(j);
        }
    }

    void worker() {
        while (true) {
            unique_lock<mutex> lock(m);
            while (ready.empty() && finished < JOBS) cv.wait(lock);
            if (finished == JOBS) return;
            int job = ready.front();
            ready.pop();

            this_thread::sleep_for(chrono::milliseconds(20));   // "run" the job
            timesRun[job]++;
            finished++;
            lock.unlock();

            for (int i = 0; i < (int)children[job].size(); i++) {
                int child = children[job][i];
                remaining[child]--;
                if (remaining[child] == 0) {
                    lock_guard<mutex> relock(m);
                    ready.push(child);
                    cv.notify_one();
                }
            }
        }
    }
};

Scheduler scheduler;
void runWorker() { scheduler.worker(); }

int main() {
    // Jobs 0-3 have no dependencies. Then a few layers: 4 needs 0 and 1, 5 needs 1 and 2, and so on.
    int deps[][2] = {{4, 0}, {4, 1}, {5, 1}, {5, 2}, {6, 2}, {6, 3}, {7, 3}, {7, 0},
                     {8, 4}, {8, 5}, {9, 5}, {9, 6}, {10, 6}, {10, 7}, {11, 8}, {11, 9}, {11, 10}};
    for (int i = 0; i < 17; i++) scheduler.addDependency(deps[i][0], deps[i][1]);
    scheduler.start();

    auto t0 = chrono::steady_clock::now();
    vector<thread> threads;
    for (int i = 0; i < 4; i++) threads.push_back(thread(runWorker));
    for (int i = 0; i < 4; i++) threads[i].join();
    auto ms = chrono::duration_cast<chrono::milliseconds>(chrono::steady_clock::now() - t0).count();

    for (int j = 0; j < JOBS; j++) {
        if (scheduler.timesRun[j] != 1) cout << "job " << j << " ran " << scheduler.timesRun[j] << " times\n";
    }
    cout << "finished in " << ms << " ms (expected about 100)\n";
}
