// Multithreaded Web Crawler (LeetCode 1242)
// From a start URL, crawl every reachable URL on the same hostname, using several threads.
// Each URL fetched once. getUrls() is slow (simulated), so parallelism matters.
// Core difficulty: knowing when you're DONE — the queue being empty isn't enough, because
// a busy worker may be about to add more. Track in-flight work: done = queue empty && active == 0.
#include <iostream>
#include <thread>
#include <mutex>
#include <condition_variable>
#include <chrono>
#include <string>
#include <vector>
#include <queue>
#include <unordered_map>
#include <unordered_set>
#include <algorithm>
#include <cassert>
#include <functional>
#include <map>
#include <set>
#include <deque>
#include <list>
#include <random>
#include <stdexcept>
#include <atomic>
using namespace std;

// =====================================================================================
// SOLUTION 1 — beginner-friendly. Read this first.
// Plain class, while(...) cv.wait(lock), simple names. This is what to write in an interview.
// =====================================================================================

// NEW IN THIS FILE (explained in BASICS.md):
//  - unordered_set to remember visited URLs; .count(x) is 1 if present — BASICS §10
//  - the termination rule: stop only when nothing is queued AND no worker is busy

namespace followups { void run(); }
namespace advanced { void run(); }

// The fake internet: page -> links on that page. getUrls is slow, like a real HTTP fetch.
unordered_map<string, vector<string>> fakeWeb;
vector<string> getUrls(string url) {
    this_thread::sleep_for(chrono::milliseconds(15));
    if (fakeWeb.count(url)) return fakeWeb[url];
    return {};
}

string hostnameOf(string url) {                 // "http://a.com/x" -> "a.com"
    int start = url.find("//") + 2;
    int end = url.find('/', start);
    return url.substr(start, end - start);
}

class Crawler {
    mutex m;
    condition_variable cv;
    queue<string> toVisit;                      // URLs found but not fetched yet
    unordered_set<string> seen;                 // every URL ever queued (so nothing is fetched twice)
    int busyWorkers;                            // workers currently fetching a page
    string hostname;

    void worker() {
        while (true) {
            string url;
            {
                unique_lock<mutex> lock(m);
                // Wait while there's nothing to do BUT someone is still fetching (they may add URLs).
                while (toVisit.empty() && busyWorkers > 0) cv.wait(lock);
                if (toVisit.empty()) {          // nothing queued and nobody busy: crawl is finished
                    cv.notify_all();
                    return;
                }
                url = toVisit.front();
                toVisit.pop();
                busyWorkers++;
            }

            vector<string> links = getUrls(url);    // slow part, done WITHOUT the lock

            {
                lock_guard<mutex> lock(m);
                for (string link : links) {
                    // seen.count(link) == 0 means "never seen this URL before" (BASICS §10)
                    if (hostnameOf(link) == hostname && seen.count(link) == 0) {
                        seen.insert(link);
                        toVisit.push(link);
                    }
                }
                busyWorkers--;
            }
            cv.notify_all();
        }
    }

public:
    vector<string> crawl(string startUrl, int numWorkers) {
        hostname = hostnameOf(startUrl);
        seen.insert(startUrl);
        toVisit.push(startUrl);
        busyWorkers = 0;

        vector<thread> workers;
        // thread(&Crawler::worker, this): run this object's worker() on a new thread (BASICS §8)
        for (int i = 0; i < numWorkers; i++) workers.push_back(thread(&Crawler::worker, this));
        for (int i = 0; i < numWorkers; i++) workers[i].join();

        vector<string> result(seen.begin(), seen.end());
        return result;
    }
};

// ---------- test ----------
int main() {
    for (int i = 0; i < 40; i++) {
        string page = "http://news.site/" + to_string(i) + "/";
        fakeWeb[page] = { "http://news.site/" + to_string((i * 3 + 1) % 40) + "/",
                          "http://news.site/" + to_string((i * 7 + 2) % 40) + "/",
                          "http://other.site/" + to_string(i) + "/" };     // different host: skip
    }
    Crawler crawler;
    auto start = chrono::steady_clock::now();
    vector<string> pages = crawler.crawl("http://news.site/0/", 8);
    auto ms = chrono::duration_cast<chrono::milliseconds>(chrono::steady_clock::now() - start).count();
    for (string p : pages) assert(hostnameOf(p) == "news.site");
    cout << "Crawled " << pages.size() << " pages in " << ms << " ms\nSolution 1 OK\n";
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
// FOLLOW-UP 1: "Only crawl N links deep from the start page."
// Why they ask: real crawls are bounded; it also checks that you carry data with each job.
// What we propose: each queued URL carries its depth. Links found on a page at depth d get
//   depth d + 1, and are not queued if that's over the limit.
//
// FOLLOW-UP 2: "Fetches sometimes fail. Retry, but not forever."
// What we propose: a failed URL goes back into the queue with attempts + 1, up to maxRetries;
//   after that it's recorded as failed. Retrying through the queue (not in a loop inside the
//   worker) lets other pages make progress meanwhile.
//
// FOLLOW-UP 3: "Stop after N pages."
// What we propose: count pages fetched; once it reaches maxPages, stop queueing new links.
//   Workers then drain the queue and the usual end check (queue empty, nobody busy) ends it.
//
// FOLLOW-UP 4: "Don't hammer one site: at most K fetches to it at the same time."
// What we propose: count fetches in flight; a worker waits for a free slot before fetching.
//   (With many hosts, keep that count per host in a map.) Here it's one host.
//
// FOLLOW-UP 5: "How do you know the crawl is finished?" — kept from Solution 1: nothing queued
//   AND no worker busy, because a busy worker may still add new links.
// ---------------------------------------------------------------------------------------
struct Job {
    string url;
    int depth;
    int attempts;
};

map<string, vector<string>> web;               // this test's own fake web
map<string, int> failuresLeft;                 // url -> how many more times its fetch fails
mutex webMutex;                                // failuresLeft changes during the crawl

bool fetch(string url, vector<string>& links) {
    this_thread::sleep_for(chrono::milliseconds(5));
    lock_guard<mutex> lock(webMutex);
    if (failuresLeft[url] > 0) {
        failuresLeft[url]--;
        return false;                          // a temporary failure
    }
    links = web[url];
    return true;
}

class Crawler2 {
    mutex m;
    condition_variable cv;
    queue<Job> toVisit;
    set<string> seen;
    int busyWorkers;
    int fetchesInFlight;
    int maxDepth, maxRetries, maxPages, maxInFlight;

    void worker() {
        while (true) {
            Job job;
            {
                unique_lock<mutex> lock(m);
                while (toVisit.empty() && busyWorkers > 0) cv.wait(lock);
                if (toVisit.empty()) {
                    cv.notify_all();
                    return;
                }
                job = toVisit.front();
                toVisit.pop();
                busyWorkers++;
                while (fetchesInFlight == maxInFlight) cv.wait(lock);    // follow-up 4
                fetchesInFlight++;
            }

            vector<string> links;
            bool ok = fetch(job.url, links);                             // slow, no lock

            {
                lock_guard<mutex> lock(m);
                fetchesInFlight--;
                if (!ok) {
                    if (job.attempts < maxRetries) {                     // follow-up 2
                        job.attempts++;
                        toVisit.push(job);
                    } else {
                        failed.push_back(job.url);
                    }
                } else {
                    crawled.push_back(job.url);
                    for (int i = 0; i < (int)links.size(); i++) {
                        bool tooDeep = job.depth + 1 > maxDepth;         // follow-up 1
                        bool enough = (int)seen.size() >= maxPages;      // follow-up 3
                        if (!tooDeep && !enough && seen.count(links[i]) == 0) {
                            seen.insert(links[i]);
                            Job next;
                            next.url = links[i];
                            next.depth = job.depth + 1;
                            next.attempts = 0;
                            toVisit.push(next);
                        }
                    }
                }
                busyWorkers--;
            }
            cv.notify_all();
        }
    }

public:
    vector<string> crawled, failed;

    Crawler2(int maxDepth, int maxRetries, int maxPages, int maxInFlight) {
        this->maxDepth = maxDepth;
        this->maxRetries = maxRetries;
        this->maxPages = maxPages;
        this->maxInFlight = maxInFlight;
        busyWorkers = 0;
        fetchesInFlight = 0;
    }

    void crawl(string start, int numWorkers) {
        Job first;
        first.url = start;
        first.depth = 0;
        first.attempts = 0;
        seen.insert(start);
        toVisit.push(first);
        vector<thread> workers;
        for (int i = 0; i < numWorkers; i++) workers.push_back(thread(&Crawler2::worker, this));
        for (int i = 0; i < numWorkers; i++) workers[i].join();
    }
};

void run() {
    // A chain of pages: p0 -> p1 -> p2 -> ... -> p9, plus every page links back to p0.
    for (int i = 0; i < 10; i++) {
        string page = "p" + to_string(i);
        web[page].push_back("p0");
        if (i + 1 < 10) web[page].push_back("p" + to_string(i + 1));
    }
    failuresLeft["p2"] = 1;                    // fails once, then works
    failuresLeft["p3"] = 100;                  // always fails

    Crawler2 deep(20, 2, 100, 3);
    deep.crawl("p0", 4);
    assert(deep.crawled.size() == 3);          // p0, p1, p2 (p3 failed, so p4.. are never found)
    assert(deep.failed.size() == 1 && deep.failed[0] == "p3");

    failuresLeft["p2"] = 0;
    failuresLeft["p3"] = 0;
    Crawler2 shallow(4, 2, 100, 3);            // depth limit: p0..p4
    shallow.crawl("p0", 4);
    assert(shallow.crawled.size() == 5);

    Crawler2 capped(20, 2, 7, 3);              // page limit: 7 pages
    capped.crawl("p0", 4);
    assert(capped.crawled.size() == 7);
    cout << "Solution 2 OK: retries, depth limit, page limit, at most 3 fetches at once\n";
}

}  // namespace followups

// =====================================================================================
// SOLUTION 3 — advanced. Same ideas with more idiomatic C++ (RAII helpers, lambdas,
// templates, std::optional) plus extra variants and follow-ups. Read after Solution 2.
// =====================================================================================

// NEW IN THIS FILE (explained in BASICS.md):
//  - lambdas — BASICS §13

namespace advanced {
struct HtmlParser {                                 // fake web
    std::unordered_map<std::string, std::vector<std::string>> links;
    std::vector<std::string> getUrls(const std::string& u) {
        std::this_thread::sleep_for(std::chrono::milliseconds(15));
        auto it = links.find(u);
        return it == links.end() ? std::vector<std::string>{} : it->second;
    }
};

std::string host(const std::string& url) {          // "http://a.com/x" -> "a.com"
    auto start = url.find("//") + 2;
    return url.substr(start, url.find('/', start) - start);
}

std::vector<std::string> crawl(const std::string& start, HtmlParser& parser, int workers = 8) {
    const std::string h = host(start);
    std::mutex m; std::condition_variable cv;
    std::queue<std::string> frontier; std::unordered_set<std::string> seen{start};
    int active = 0;
    frontier.push(start);

    auto worker = [&] {
        for (;;) {
            std::string url;
            {
                std::unique_lock lk(m);
                cv.wait(lk, [&] { return !frontier.empty() || active == 0; });
                if (frontier.empty()) return;            // nothing queued and nobody working: done
                url = frontier.front(); frontier.pop(); ++active;
            }
            auto next = parser.getUrls(url);             // slow I/O outside the lock
            {
                std::lock_guard lk(m);
                for (auto& n : next)
                    if (host(n) == h && seen.insert(n).second) frontier.push(n);
                --active;
            }
            cv.notify_all();
        }
    };
    std::vector<std::thread> ts;
    for (int i = 0; i < workers; ++i) ts.emplace_back(worker);
    for (auto& t : ts) t.join();
    return {seen.begin(), seen.end()};
}

void run() {
    HtmlParser p;
    for (int i = 0; i < 40; ++i) {
        std::string u = "http://news.site/" + std::to_string(i) + "/";
        p.links[u] = {"http://news.site/" + std::to_string((i * 3 + 1) % 40) + "/",
                      "http://news.site/" + std::to_string((i * 7 + 2) % 40) + "/",
                      "http://other.site/" + std::to_string(i) + "/"};
    }
    auto t0 = std::chrono::steady_clock::now();
    auto res = crawl("http://news.site/0/", p);
    auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - t0).count();
    for (auto& u : res) assert(host(u) == "news.site");
    std::cout << "Crawled " << res.size() << " pages in " << ms << " ms (sequential would be ~" << res.size() * 15 << " ms)\nSolution 3 OK\n";
}
}  // namespace advanced
