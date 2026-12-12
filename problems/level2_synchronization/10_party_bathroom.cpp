// The party bathroom problem (Democrats/Republicans, capacity 3, no mixing).
// Two solutions:
//  A. Strict FIFO ticket queue — no starvation, but can leave a slot empty.
//  B. FIFO with a bypass limit K — same-party people may skip ahead of a waiting rival at most
//     K times in a row, then the bathroom drains for the other party. Higher throughput, still fair.
#include <iostream>
#include <thread>
#include <mutex>
#include <condition_variable>
#include <atomic>
#include <chrono>
#include <vector>
#include <queue>
#include <deque>
#include <algorithm>
#include <cassert>
#include <string>
#include <functional>
#include <map>
#include <set>
#include <random>
#include <stdexcept>
using namespace std;

// =====================================================================================
// SOLUTION 1 — beginner-friendly. Read this first.
// Plain class, while(...) cv.wait(lock), simple names. This is what to write in an interview.
// =====================================================================================

// NEW IN THIS FILE (explained in BASICS.md):
//  - a ticket system (nextTicket / nowServing) for strict first-come-first-served order
//  - char 'D' / 'R' to store the party
//  - the person's time inside is passed in as a function (function<void()>) — BASICS §7

namespace followups { void run(); }
namespace advanced { void run(); }

// Strict FIFO using tickets, like a bank queue: take a number, wait until it is called.
class Bathroom {
    mutex m;
    condition_variable cv;
    int nextTicket;                 // number handed to the next person who arrives
    int nowServing;                 // ticket allowed to try entering now
    int inside;                     // people inside (0..3)
    char partyInside;               // 'D' or 'R' (only meaningful when inside > 0)

public:
    Bathroom() {
        nextTicket = 0;
        nowServing = 0;
        inside = 0;
        partyInside = ' ';
    }

    // One person's whole visit: wait for their turn, use the bathroom, leave.
    void useBathroom(char party, function<void()> use) {
        {
            unique_lock<mutex> lock(m);
            int myTicket = nextTicket;
            nextTicket++;
            // I can go in when: it's my turn, there's room, and the bathroom is empty or has my party.
            while (myTicket != nowServing || inside == 3 || (inside > 0 && partyInside != party))
                cv.wait(lock);
            inside++;
            partyInside = party;
            nowServing++;           // call the next ticket (maybe same party, can also enter)
            cv.notify_all();
        }
        use();                      // inside the bathroom, without the mutex: up to 3 at once
        {
            lock_guard<mutex> lock(m);
            inside--;
            cv.notify_all();        // a slot opened, or the room emptied for the other party
        }
    }
};

// ---------- test ----------
Bathroom bathroom;
atomic<int> democratsInside(0), republicansInside(0);
void democratUses() {                       // what a Democrat does inside (with the test's checks)
    democratsInside++;
    assert(republicansInside == 0 && democratsInside <= 3);
    this_thread::sleep_for(chrono::milliseconds(1));
    democratsInside--;
}
void republicanUses() {
    republicansInside++;
    assert(democratsInside == 0 && republicansInside <= 3);
    this_thread::sleep_for(chrono::milliseconds(2));
    republicansInside--;
}
void democrat()   { bathroom.useBathroom('D', democratUses); }
void republican() { bathroom.useBathroom('R', republicanUses); }

int main() {
    vector<thread> people;
    for (int i = 0; i < 60; i++) {
        if (i % 3 == 0) people.push_back(thread(republican));
        else people.push_back(thread(democrat));
    }
    for (int i = 0; i < 60; i++) people[i].join();
    cout << "Solution 1 OK: never mixed, never more than 3\n";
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
// FOLLOW-UP 1: "Strict first-come-first-served is fair but slow. A Democrat behind a waiting
//   Republican can't go in, even when the bathroom is full of Democrats with a free spot."
// Why they ask: tickets serialise everyone. They want fairness WITHOUT losing that throughput.
// What we propose: "turns" with a bounded bypass. The party inside keeps letting its own people
//   in, but once the other party is waiting, at most `maxBypass` more of the current party may
//   enter; after that, no more enter until the room empties and the other party gets a turn.
//   Everyone still gets in within a bounded wait, and same-party people share the room.
//
// FOLLOW-UP 2: "What if someone gets tired of waiting and leaves the queue?"
// Why they ask: with tickets this is hard — a ticket that's never used blocks everyone behind
//   it (you'd have to skip it). Without tickets it's easy.
// What we propose: tryUseFor(party, use, timeoutMs). On timeout, remove yourself from the
//   waiting count and notify, because your leaving may unblock the other party.
//
// FOLLOW-UP 3: "Capacity other than 3, more than two parties?"
// What we propose: capacity is a constructor argument; parties are just chars, counted in a map.
// ---------------------------------------------------------------------------------------
typedef chrono::steady_clock Clock;

class TurnBathroom {
    int capacity;
    int maxBypass;
    int inside;
    char partyInside;               // party of the people inside (when inside > 0)
    char turnParty;                 // party whose turn it is
    int admittedThisTurn;           // people of turnParty let in since the turn began
    map<char, int> waiting;         // people waiting, per party
    int totalWaiting;
    mutex m;
    condition_variable cv;

    bool canEnter(char party) {     // call with the lock held
        if (inside == capacity) return false;                       // full
        if (inside > 0 && partyInside != party) return false;      // the other party is inside
        bool othersWaiting = totalWaiting - waiting[party] > 0;
        // My party has had its share of this turn while others wait: hold back (follow-up 1).
        if (turnParty == party && othersWaiting && admittedThisTurn >= maxBypass) return false;
        return true;
    }
    // With 3+ parties, which waiting party gets the next turn is decided by whoever wakes first.
    // To guarantee an order between parties too, keep a queue of parties (problem 11 does this).

    void admit(char party) {        // call with the lock held, after canEnter returned true
        if (turnParty != party) {   // a new turn starts
            turnParty = party;
            admittedThisTurn = 0;
        }
        admittedThisTurn++;
        inside++;
        partyInside = party;
        waiting[party]--;
        totalWaiting--;
    }

public:
    TurnBathroom(int capacity, int maxBypass) {
        this->capacity = capacity;
        this->maxBypass = maxBypass;
        inside = 0;
        partyInside = ' ';
        turnParty = ' ';
        admittedThisTurn = 0;
        totalWaiting = 0;
    }

private:
    void leave() {                  // call with the lock held
        inside--;
        cv.notify_all();
    }

public:
    // One person's whole visit: wait for a turn, use the bathroom, leave.
    void useBathroom(char party, function<void()> use) {
        {
            unique_lock<mutex> lock(m);
            waiting[party]++;
            totalWaiting++;
            while (!canEnter(party)) cv.wait(lock);
            admit(party);
        }
        use();                      // inside, without the mutex
        {
            lock_guard<mutex> lock(m);
            leave();
        }
    }

    // Follow-up 2: the same visit, but give up if the turn doesn't come within timeoutMs.
    bool tryUseFor(char party, function<void()> use, int timeoutMs) {
        {
            unique_lock<mutex> lock(m);
            waiting[party]++;
            totalWaiting++;
            Clock::time_point deadline = Clock::now() + chrono::milliseconds(timeoutMs);
            while (!canEnter(party)) {
                if (cv.wait_until(lock, deadline) == cv_status::timeout && !canEnter(party)) {
                    waiting[party]--;                    // leave the queue...
                    totalWaiting--;
                    cv.notify_all();                     // ...which may let the other party in
                    return false;
                }
            }
            admit(party);
        }
        use();
        {
            lock_guard<mutex> lock(m);
            leave();
        }
        return true;
    }
};

TurnBathroom* bathroom2;
mutex checkMutex;
map<char, int> insideNow;           // the test's own count of who is inside

void visit(char party) {            // what a person does inside (with the test's checks)
    {
        lock_guard<mutex> lock(checkMutex);
        insideNow[party]++;
        int total = 0;
        for (map<char, int>::iterator it = insideNow.begin(); it != insideNow.end(); it++) {
            total += it->second;
            if (it->first != party) assert(it->second == 0);   // never mixed
        }
        assert(total <= 3);
    }
    this_thread::sleep_for(chrono::microseconds(300));
    lock_guard<mutex> lock(checkMutex);
    insideNow[party]--;
}

void person(char party) {
    for (int i = 0; i < 30; i++) bathroom2->useBathroom(party, bind(visit, party));
}

void longVisit() { this_thread::sleep_for(chrono::milliseconds(100)); }
void quickVisit() {}
void slowDemocrat() { bathroom2->useBathroom('D', longVisit); }

bool gaveUp = false;
void impatientPerson() { gaveUp = !bathroom2->tryUseFor('R', quickVisit, 30); }

void run() {
    bathroom2 = new TurnBathroom(3, 4);
    vector<thread> people;
    for (int i = 0; i < 6; i++) people.push_back(thread(person, 'D'));
    for (int i = 0; i < 3; i++) people.push_back(thread(person, 'R'));
    for (int i = 0; i < 2; i++) people.push_back(thread(person, 'G'));   // a third party
    for (int i = 0; i < (int)people.size(); i++) people[i].join();

    thread d(slowDemocrat);                         // a Democrat stays inside for 100 ms...
    this_thread::sleep_for(chrono::milliseconds(20));
    thread r(impatientPerson);                      // ...so a Republican gives up after 30 ms
    r.join();
    assert(gaveUp);
    d.join();
    bathroom2->useBathroom('R', quickVisit);        // and the queue isn't stuck afterwards
    delete bathroom2;
    cout << "Solution 2 OK: three parties take turns, same-party sharing, timeouts leave cleanly\n";
}

}  // namespace followups

// =====================================================================================
// SOLUTION 3 — advanced. Same ideas with more idiomatic C++ (RAII helpers, lambdas,
// templates, std::optional) plus extra variants and follow-ups. Read after Solution 2.
// =====================================================================================

// NEW IN THIS FILE (explained in BASICS.md):
//  - enum class Party { D, R }: a type with exactly two named values
//  - a deque of tickets; a bypass counter that trades fairness for throughput
//  - templates for one simulate<Bathroom>() test — BASICS §14

namespace advanced {
enum class Party { D, R };

class FifoBathroom {
    static constexpr int CAP = 3;
    std::mutex m; std::condition_variable cv;
    std::deque<uint64_t> queue; uint64_t nextTicket = 0;
    int inside = 0; Party current = Party::D;
public:
    std::atomic<int> maxInside{0};
    void enter(Party p) {
        std::unique_lock lk(m);
        uint64_t t = nextTicket++; queue.push_back(t);
        cv.wait(lk, [&] { return queue.front() == t && inside < CAP && (inside == 0 || current == p); });
        queue.pop_front(); ++inside; current = p;
        maxInside = std::max(maxInside.load(), inside);
        cv.notify_all();                   // next in line may be the same party
    }
    void exit() { std::lock_guard lk(m); --inside; cv.notify_all(); }
    Party party() { std::lock_guard lk(m); return current; }
};

class BypassBathroom {
    static constexpr int CAP = 3, K = 5;
    std::mutex m; std::condition_variable cv;
    int inside = 0; Party current = Party::D;
    int waiting[2] = {0, 0};
    int bypassed = 0;                      // same-party entries since a rival started waiting
public:
    void enter(Party p) {
        int me = (int)p, other = 1 - me;
        std::unique_lock lk(m);
        ++waiting[me];
        cv.wait(lk, [&] {
            if (inside == 0)                       // empty: go unless the turn has passed to a waiting rival
                return waiting[other] == 0 || current == p;
            return current == p && inside < CAP && (waiting[other] == 0 || bypassed < K);
        });
        --waiting[me];
        if (current != p) bypassed = 0;            // party switched: reset the counter
        current = p; ++inside;
        if (waiting[other] > 0) ++bypassed;        // this entry jumped ahead of a waiting rival
        cv.notify_all();
    }
    void exit() {
        std::lock_guard lk(m);
        if (--inside == 0 && bypassed >= K) { current = current == Party::D ? Party::R : Party::D; bypassed = 0; }
        cv.notify_all();
    }
};

template <typename B>
void simulate(const char* name) {
    B b; std::atomic<int> in[2] = {0, 0};
    std::vector<std::thread> ts;
    for (int i = 0; i < 60; ++i) {
        Party p = (i % 3 == 0) ? Party::R : Party::D;
        ts.emplace_back([&, p] {
            b.enter(p);
            int me = (int)p;
            ++in[me];
            assert(in[1 - me] == 0 && in[me] <= 3);          // no mixing, capacity respected
            std::this_thread::sleep_for(std::chrono::milliseconds(1 + me));
            --in[me];
            b.exit();
        });
    }
    for (auto& t : ts) t.join();
    std::cout << "Solution 3 OK: " << name << " — 60 visits, never mixed, never over capacity\n";
}

void run() {
    simulate<FifoBathroom>("strict FIFO");
    simulate<BypassBathroom>("bypass limit");
}
// Discussion: A is the safe default to code in an interview. Mention B as the throughput upgrade
// and explain that the bypass counter bounds how long a rival waits (no starvation).
}  // namespace advanced
