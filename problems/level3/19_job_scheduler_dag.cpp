// Job scheduler with dependencies.
// Jobs form a DAG; run every job after all its dependencies finish, as parallel as possible,
// on a fixed pool of workers. This is Kahn's topological sort where the "ready queue" is
// a blocking queue consumed by worker threads.

// KEY LEARNING POINTS
//  - Kahn's algorithm: each job counts its unfinished dependencies (`pending`). Jobs with 0 are ready.
//  - Finishing a job decrements pending for its dependents; any that hit 0 become ready.
//  - Parallel version: the ready set is a shared queue, workers pop and run jobs OUTSIDE the lock.
//  - Termination: stop when no job is ready AND none is running. If jobs remain at that point,
//    they can never become ready — there's a cycle.
#include <iostream>
#include <thread>
#include <mutex>
#include <condition_variable>
#include <atomic>
#include <chrono>
#include <functional>
#include <string>
#include <vector>
#include <queue>
#include <algorithm>
#include <cassert>
#include <map>
#include <set>
#include <deque>
#include <list>
#include <random>
#include <stdexcept>
using namespace std;

// =====================================================================================
// SOLUTION 1 — beginner-friendly. Read this first.
// Plain class, while(...) cv.wait(lock), simple names. This is what to write in an interview.
// =====================================================================================

// NEW IN THIS FILE (explained in BASICS.md):
//  - vector<function<void()>> to store jobs — BASICS §7
//  - Kahn's topological sort, run by several worker threads

namespace followups { void run(); }
namespace advanced { void run(); }

// Jobs are numbered 0..n-1. dependsOn(a, b) means "a can only start after b finishes".
class JobScheduler {
    int n;
    vector<function<void()>> jobs;
    vector<vector<int>> unlocks;        // unlocks[b] = jobs waiting on b
    vector<int> remainingDeps;          // how many unfinished dependencies each job still has

    mutex m;
    condition_variable cv;
    queue<int> ready;                   // jobs whose dependencies are all done
    int finished;
    int running;

    void worker() {
        while (true) {
            int id;
            {
                unique_lock<mutex> lock(m);
                while (ready.empty() && running > 0) cv.wait(lock);  // maybe a running job will unlock more
                if (ready.empty()) {                                 // nothing ready, nothing running: stop
                    cv.notify_all();
                    return;
                }
                id = ready.front();
                ready.pop();
                running++;
            }

            jobs[id]();                                             // run the job without the lock

            {
                lock_guard<mutex> lock(m);
                running--;
                finished++;
                for (int next : unlocks[id]) {
                    remainingDeps[next]--;
                    if (remainingDeps[next] == 0) ready.push(next); // all its dependencies are done
                }
            }
            cv.notify_all();
        }
    }

public:
    int addJob(function<void()> job) {
        jobs.push_back(job);
        unlocks.push_back({});
        remainingDeps.push_back(0);
        return jobs.size() - 1;
    }

    void dependsOn(int job, int dependency) {
        unlocks[dependency].push_back(job);
        remainingDeps[job]++;
    }

    // Returns false if some jobs could never run (there's a cycle).
    bool runAll(int numWorkers) {
        n = jobs.size();
        finished = 0;
        running = 0;
        for (int i = 0; i < n; i++)
            if (remainingDeps[i] == 0) ready.push(i);       // jobs with no dependencies start right away

        vector<thread> workers;
        // thread(&JobScheduler::worker, this): run this object's worker() on a new thread (BASICS §8)
        for (int i = 0; i < numWorkers; i++) workers.push_back(thread(&JobScheduler::worker, this));
        for (int i = 0; i < numWorkers; i++) workers[i].join();
        return finished == n;
    }
};

// ---------- example ----------
// A small build pipeline (times in ms). Arrows point from a job to the jobs that need it:
//
//     build (100) --+--> test (150) --+--> package (60) --> deploy (40)
//                   |                 |
//                   +--> lint (50) ---+
//
//     docs (80) needs nothing
//
// With 4 workers: build and docs start together; test and lint start together once build is
// done; package waits for BOTH of them; deploy goes last. About 350 ms in total, against
// 480 ms if the jobs ran one after another.

const int BUILD = 0, TEST = 1, LINT = 2, PACKAGE = 3, DEPLOY = 4, DOCS = 5;
string jobName[6] = {"build", "test", "lint", "package", "deploy", "docs"};
int jobTimeMs[6]  = {100, 150, 50, 60, 40, 80};
int startedAt[6], finishedAt[6];        // each job writes only its own slot: no lock needed

chrono::steady_clock::time_point t0;
mutex printMutex;

int nowMs() {
    return chrono::duration_cast<chrono::milliseconds>(chrono::steady_clock::now() - t0).count();
}

void say(string text) {
    lock_guard<mutex> lock(printMutex);
    cout << text << "\n";
}

void runJob(int id) {                   // what every job does: print, "work", print
    startedAt[id] = nowMs();
    say("  " + to_string(startedAt[id]) + " ms: start  " + jobName[id]);
    this_thread::sleep_for(chrono::milliseconds(jobTimeMs[id]));
    finishedAt[id] = nowMs();
    say("  " + to_string(finishedAt[id]) + " ms: finish " + jobName[id]);
}

void doNothing() {}

int main() {
    JobScheduler s;
    // Add the jobs in id order, so addJob returns BUILD, TEST, ... in turn.
    // bind(runJob, BUILD) = "call runJob(BUILD) later" (BASICS §7).
    s.addJob(bind(runJob, BUILD));
    s.addJob(bind(runJob, TEST));
    s.addJob(bind(runJob, LINT));
    s.addJob(bind(runJob, PACKAGE));
    s.addJob(bind(runJob, DEPLOY));
    s.addJob(bind(runJob, DOCS));

    s.dependsOn(TEST, BUILD);           // test needs build
    s.dependsOn(LINT, BUILD);           // lint needs build
    s.dependsOn(PACKAGE, TEST);         // package needs test...
    s.dependsOn(PACKAGE, LINT);         // ...and lint
    s.dependsOn(DEPLOY, PACKAGE);       // deploy needs package

    cout << "Running the build pipeline with 4 workers:\n";
    t0 = chrono::steady_clock::now();
    bool allRan = s.runAll(4);
    assert(allRan);

    // Every job must start only after each job it depends on has finished.
    assert(startedAt[TEST] >= finishedAt[BUILD]);
    assert(startedAt[LINT] >= finishedAt[BUILD]);
    assert(startedAt[PACKAGE] >= finishedAt[TEST]);
    assert(startedAt[PACKAGE] >= finishedAt[LINT]);
    assert(startedAt[DEPLOY] >= finishedAt[PACKAGE]);
    cout << "All 6 jobs done in " << finishedAt[DEPLOY] << " ms (one after another: 480 ms)\n\n";

    // A cycle: B needs A, C needs B, and B also needs C. B and C wait for each other,
    // so neither can ever start. runAll must notice this and return false, not hang.
    JobScheduler broken;
    int a = broken.addJob(doNothing);
    int b = broken.addJob(doNothing);
    int c = broken.addJob(doNothing);
    broken.dependsOn(b, a);
    broken.dependsOn(c, b);
    broken.dependsOn(b, c);
    bool brokenRan = broken.runAll(2);
    assert(!brokenRan);
    cout << "Cycle example: runAll returned false (only job A could run)\n";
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
// FOLLOW-UP 1: "A job fails. What happens to the jobs that depend on it?"
// Why they ask: Solution 1 assumes every job succeeds. In a build, if 'test' fails you must
//   not run 'package' or 'deploy' — but unrelated jobs ('docs') can still run.
// What we propose: jobs return true/false. On failure, mark the job FAILED and mark every job
//   that depends on it (directly or indirectly) SKIPPED. Skipped jobs count as finished, so the
//   scheduler still knows when everything is over. (Alternative: stop everything on the first
//   failure — set a flag that makes workers stop taking new jobs. Ask which they want.)
//
// FOLLOW-UP 2: "Some failures are temporary. Retry."
// What we propose: each job has a retry budget. A failed run with retries left goes straight
//   back into the ready queue; only when the budget is used up does follow-up 1 apply.
//
// FOLLOW-UP 3: "Several jobs are ready. Which first?"
// Why they ask: order matters for total time. A job on the longest remaining chain (the
//   'critical path') should start first, or it delays everything after it.
// What we propose: a priority_queue of ready jobs instead of a FIFO queue. The priority here is
//   given by the caller; a scheduler could compute it as the length of the longest chain below
//   each job.
// ---------------------------------------------------------------------------------------
const int PENDING = 0, DONE = 1, FAILED = 2, SKIPPED = 3;

class JobScheduler2 {
    int n;
    vector<function<bool()>> jobs;
    vector<int> priority;
    vector<int> retriesLeft;
    vector<vector<int>> unlocks;            // unlocks[j]: jobs waiting on j
    vector<int> remainingDeps;
    priority_queue<pair<int, int>> ready;   // (priority, job): highest priority on top
    int finished;                           // DONE + FAILED + SKIPPED
    int running;
    mutex m;
    condition_variable cv;

    void skipDependents(int job) {          // call with the lock held (follow-up 1)
        for (int i = 0; i < (int)unlocks[job].size(); i++) {
            int next = unlocks[job][i];
            if (state[next] == PENDING) {
                state[next] = SKIPPED;
                finished++;
                skipDependents(next);       // and everything below it
            }
        }
    }

    void worker() {
        while (true) {
            int job;
            {
                unique_lock<mutex> lock(m);
                while (ready.empty() && running > 0) cv.wait(lock);
                if (ready.empty()) {
                    cv.notify_all();
                    return;
                }
                job = ready.top().second;   // follow-up 3: highest priority first
                ready.pop();
                running++;
                startOrder.push_back(job);
            }

            bool ok = jobs[job]();          // run it without the lock

            {
                lock_guard<mutex> lock(m);
                running--;
                if (ok) {
                    state[job] = DONE;
                    finished++;
                    for (int i = 0; i < (int)unlocks[job].size(); i++) {
                        int next = unlocks[job][i];
                        remainingDeps[next]--;
                        if (remainingDeps[next] == 0 && state[next] == PENDING) {
                            ready.push(make_pair(priority[next], next));
                        }
                    }
                } else if (retriesLeft[job] > 0) {          // follow-up 2
                    retriesLeft[job]--;
                    ready.push(make_pair(priority[job], job));
                } else {
                    state[job] = FAILED;
                    finished++;
                    skipDependents(job);
                }
            }
            cv.notify_all();
        }
    }

public:
    vector<int> state;
    vector<int> startOrder;                 // order jobs were started (for the test)

    int addJob(function<bool()> job, int jobPriority, int retries) {
        jobs.push_back(job);
        priority.push_back(jobPriority);
        retriesLeft.push_back(retries);
        unlocks.push_back(vector<int>());
        remainingDeps.push_back(0);
        state.push_back(PENDING);
        return jobs.size() - 1;
    }

    void dependsOn(int job, int dependency) {
        unlocks[dependency].push_back(job);
        remainingDeps[job]++;
    }

    void runAll(int numWorkers) {
        n = jobs.size();
        finished = 0;
        running = 0;
        for (int i = 0; i < n; i++) {
            if (remainingDeps[i] == 0) ready.push(make_pair(priority[i], i));
        }
        vector<thread> workers;
        for (int i = 0; i < numWorkers; i++) workers.push_back(thread(&JobScheduler2::worker, this));
        for (int i = 0; i < numWorkers; i++) workers[i].join();
    }
};

atomic<int> flakyCalls(0);
bool succeed() { return true; }
bool fail() { return false; }
bool flaky() { return ++flakyCalls >= 3; }      // fails twice, then works

void run() {
    JobScheduler2 s;
    int build = s.addJob(succeed, 0, 0);
    int test = s.addJob(fail, 0, 1);            // fails even after 1 retry
    int lint = s.addJob(flaky, 0, 2);           // succeeds on the 3rd try
    int package = s.addJob(succeed, 0, 0);
    int deploy = s.addJob(succeed, 0, 0);
    int docs = s.addJob(succeed, 0, 0);
    s.dependsOn(test, build);
    s.dependsOn(lint, build);
    s.dependsOn(package, test);
    s.dependsOn(package, lint);
    s.dependsOn(deploy, package);
    s.runAll(3);
    assert(s.state[build] == DONE && s.state[lint] == DONE && s.state[docs] == DONE);
    assert(s.state[test] == FAILED);
    assert(s.state[package] == SKIPPED && s.state[deploy] == SKIPPED);
    assert(flakyCalls == 3);

    // Priority: with ONE worker, ready jobs start strictly by priority.
    JobScheduler2 p;
    int low = p.addJob(succeed, 1, 0);
    int high = p.addJob(succeed, 9, 0);
    int mid = p.addJob(succeed, 5, 0);
    p.runAll(1);
    assert(p.startOrder[0] == high && p.startOrder[1] == mid && p.startOrder[2] == low);
    cout << "Solution 2 OK: failure skips dependents, retries work, highest priority starts first\n";
}

}  // namespace followups

// =====================================================================================
// SOLUTION 3 — advanced. Same ideas with more idiomatic C++ (RAII helpers, lambdas,
// templates, std::optional) plus extra variants and follow-ups. Read after Solution 2.
// =====================================================================================

// NEW IN THIS FILE (explained in BASICS.md):
//  - compare_exchange_weak to track the peak number of jobs running at once — BASICS §18

namespace advanced {
class DagScheduler {
    struct Job { std::function<void()> fn; std::vector<int> dependents; int pending = 0; };
    std::vector<Job> jobs;
public:
    int add(std::function<void()> fn) { jobs.push_back({std::move(fn)}); return (int)jobs.size() - 1; }
    void depends(int job, int on) { jobs[on].dependents.push_back(job); ++jobs[job].pending; }

    bool run(int workers) {                          // false if there is a cycle
        std::mutex m; std::condition_variable cv;
        std::queue<int> ready; int remaining = (int)jobs.size();
        for (int i = 0; i < (int)jobs.size(); ++i) if (jobs[i].pending == 0) ready.push(i);
        if (ready.empty() && remaining) return false;
        int running = 0; bool stuck = false;

        auto worker = [&] {
            for (;;) {
                int id;
                {
                    std::unique_lock lk(m);
                    cv.wait(lk, [&] { return !ready.empty() || remaining == 0 || (running == 0 && ready.empty()); });
                    if (ready.empty()) {               // either all done, or a cycle left jobs unreachable
                        if (remaining) stuck = true;
                        cv.notify_all();
                        return;
                    }
                    id = ready.front(); ready.pop(); ++running;
                }
                jobs[id].fn();
                {
                    std::lock_guard lk(m);
                    --running; --remaining;
                    for (int d : jobs[id].dependents) if (--jobs[d].pending == 0) ready.push(d);   // unlock dependents
                }
                cv.notify_all();
            }
        };
        std::vector<std::thread> ts;
        for (int i = 0; i < workers; ++i) ts.emplace_back(worker);
        for (auto& t : ts) t.join();
        return !stuck;
    }
};

void run() {
    // build -> {test, lint} -> package -> deploy ; docs independent
    DagScheduler s; std::mutex om; std::vector<std::string> log;
    std::atomic<int> concurrent{0}, peak{0};
    auto job = [&](std::string name) {
        return [&, name] {
            int c = ++concurrent; int p = peak; while (c > p && !peak.compare_exchange_weak(p, c)) {}
            std::this_thread::sleep_for(std::chrono::milliseconds(30));
            { std::lock_guard lk(om); log.push_back(name); }
            --concurrent;
        };
    };
    int build = s.add(job("build")), test = s.add(job("test")), lint = s.add(job("lint")),
        pkg = s.add(job("package")), deploy = s.add(job("deploy")), docs = s.add(job("docs"));
    s.depends(test, build); s.depends(lint, build);
    s.depends(pkg, test); s.depends(pkg, lint); s.depends(deploy, pkg);
    (void)docs;
    assert(s.run(4));
    auto pos = [&](const char* n) { return std::find(log.begin(), log.end(), n) - log.begin(); };
    assert(pos("build") < pos("test") && pos("build") < pos("lint"));
    assert(pos("test") < pos("package") && pos("lint") < pos("package") && pos("package") < pos("deploy"));
    for (auto& n : log) std::cout << n << ' ';
    std::cout << "\nPeak parallelism: " << peak << "\n";

    DagScheduler cyc; int a = cyc.add([] {}), b = cyc.add([] {}), c = cyc.add([] {});
    cyc.depends(b, a); cyc.depends(c, b); cyc.depends(b, c);         // a -> b <-> c
    assert(!cyc.run(2));
    std::cout << "Cycle detected\nSolution 3 OK\n";
}
}  // namespace advanced
