// DEBUGGING DRILL 8 — 3 bugs. Timebox: 25 minutes.
// 4 threads crawl a small fake website of 30 pages, starting from page 0. Each page must be
// crawled exactly once.
// Symptoms: some pages are crawled twice, and some runs stop early with pages never crawled.
// Based on: problems/level3_system_coding/26_multithreaded_web_crawler.cpp
#include <iostream>
#include <thread>
#include <mutex>
#include <condition_variable>
#include <queue>
#include <unordered_set>
#include <vector>
#include <chrono>
using namespace std;

const int PAGES = 30;

vector<int> fetchLinks(int page) {                 // pretend to download the page: slow
    this_thread::sleep_for(chrono::milliseconds(2));
    vector<int> links;
    links.push_back((2 * page) % PAGES);
    links.push_back((2 * page + 1) % PAGES);
    links.push_back((page + 7) % PAGES);
    links.push_back(0);                            // every page links back to the home page
    return links;
}

class Crawler {
    queue<int> frontier;                           // pages waiting to be crawled
    unordered_set<int> visited;                    // pages already queued or crawled
    int inFlight;                                  // pages queued or being crawled right now
    bool done;
    mutex m;
    condition_variable cv;

public:
    vector<int> crawled;

    Crawler(int start) {
        frontier.push(start);
        inFlight = 1;
        done = false;
    }

    void worker() {
        while (true) {
            int page;
            {
                unique_lock<mutex> lock(m);
                while (frontier.empty() && !done) cv.wait(lock);
                if (done) return;
                page = frontier.front();
                frontier.pop();
            }

            vector<int> links = fetchLinks(page);  // slow part, no lock held

            {
                lock_guard<mutex> lock(m);
                crawled.push_back(page);
                inFlight--;
                if (inFlight == 0) {               // nothing queued, nothing running: finished
                    done = true;
                    cv.notify_all();
                }
            }

            for (int i = 0; i < (int)links.size(); i++) {
                int link = links[i];
                bool seen;
                {
                    lock_guard<mutex> lock(m);
                    seen = visited.count(link) > 0;
                }
                if (!seen) {
                    lock_guard<mutex> lock(m);
                    visited.insert(link);
                    frontier.push(link);
                    inFlight++;
                    cv.notify_one();
                }
            }
        }
    }
};

Crawler crawler(0);
void runWorker() { crawler.worker(); }

int main() {
    vector<thread> threads;
    for (int i = 0; i < 4; i++) threads.push_back(thread(runWorker));
    for (int i = 0; i < 4; i++) threads[i].join();

    unordered_set<int> unique(crawler.crawled.begin(), crawler.crawled.end());
    cout << "crawled " << crawler.crawled.size() << " times, " << unique.size()
         << " different pages (expected " << PAGES << " and " << PAGES << ")\n";
}
