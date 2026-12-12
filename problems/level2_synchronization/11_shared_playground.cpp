// Shared playground access.
// Several teams share one playground. Only ONE team may be on it at a time, at most 10 players at
// once, and no team may starve (wait forever while other teams keep playing).
//
// This is the party-bathroom problem (problem 10) generalised from 2 parties and capacity 3 to any
// number of teams and capacity 10, and the starvation requirement is now explicit.
//
// KEY LEARNING POINTS
//  - Three rules to check before letting a player in: is it their team's turn, is there room, and
//    would letting them in starve a team that's waiting?
//  - Starvation happens when the team already playing keeps admitting new players, so the playground
//    never empties and the waiting team never gets a turn.
//  - Fix 1 (Solution 1): strict first-come-first-served with tickets, like a bank queue. Nobody can
//    overtake, so nobody starves. Cost: a slot can stay empty while the next person in line belongs
//    to another team.
//  - Fix 2 (Solution 2): "turns". Teammates may keep joining, but once another team is waiting, the
//    current team may admit at most K more players; then the playground drains and the team that has
//    waited longest goes next. Better use of the 10 slots, and every wait is still bounded.
#include <iostream>
#include <thread>
#include <mutex>
#include <condition_variable>
#include <atomic>
#include <chrono>
#include <vector>
#include <deque>
#include <map>
#include <algorithm>
#include <cassert>
#include <string>
#include <functional>
#include <set>
#include <random>
#include <stdexcept>
using namespace std;

// =====================================================================================
// SOLUTION 1 — beginner-friendly. Read this first.
// Plain class, while(...) cv.wait(lock), simple names. This is what to write in an interview.
// =====================================================================================

// NEW IN THIS FILE (explained in BASICS.md):
//  - the ticket system from problem 10 (nextTicket / nowServing), unchanged — BASICS §5
//  - the time spent playing is passed in as a function (function<void()>), and bind(f, x)
//    makes "call f(x) later" — BASICS §7
//  - a "starvation test": one team floods the playground while another team waits; if the code
//    could starve, the test would hang instead of finishing

namespace followups { void run(); }
namespace advanced { void run(); }

class Playground {
    mutex m;
    condition_variable cv;
    const int CAPACITY = 10;
    int nextTicket = 0;            // given to each arriving player
    int nowServing = 0;            // the ticket allowed to try entering now
    int inside = 0;
    int teamInside = -1;           // only meaningful when inside > 0

public:
    // One player's whole visit: wait for their turn, play, leave.
    void play(int team, function<void()> game) {
        {
            unique_lock<mutex> lock(m);
            int myTicket = nextTicket++;
            // Enter when: it's my turn in line, there's room, and the playground is empty or has my team.
            while (myTicket != nowServing || inside == CAPACITY || (inside > 0 && teamInside != team))
                cv.wait(lock);
            inside++;
            teamInside = team;
            nowServing++;          // the next player in line may also be my teammate
            cv.notify_all();
        }
        game();                    // playing, without the mutex: up to 10 teammates at once
        {
            lock_guard<mutex> lock(m);
            inside--;
            cv.notify_all();
        }
    }
};

// ---------- test ----------
// Checks run while players are inside: never two teams, never more than 10 players.
atomic<int> playersOnTeam[3];

void game(int team) {                       // what a player does on the field (with the test's checks)
    int now = ++playersOnTeam[team];
    assert(now <= 10);
    for (int other = 0; other < 3; other++) if (other != team) assert(playersOnTeam[other] == 0);
    this_thread::sleep_for(chrono::microseconds(200));
    playersOnTeam[team]--;
}

Playground* field;
atomic<bool> team1Finished(false);

void floodingPlayer() {                    // team 0 keeps coming back until team 1 is done
    while (!team1Finished) field->play(0, bind(game, 0));
}
void visitingPlayer(int team) {
    for (int i = 0; i < 20; i++) field->play(team, bind(game, team));
}

int main() {
    field = new Playground();
    vector<thread> flood, visitors;
    for (int i = 0; i < 12; i++) flood.push_back(thread(floodingPlayer));     // more than fit at once
    for (int i = 0; i < 3; i++) visitors.push_back(thread(visitingPlayer, 1));
    for (int i = 0; i < 3; i++) visitors.push_back(thread(visitingPlayer, 2));
    for (int i = 0; i < 6; i++) visitors[i].join();    // would hang here if teams 1 or 2 could starve
    team1Finished = true;
    for (int i = 0; i < 12; i++) flood[i].join();
    delete field;
    cout << "Solution 1 OK: teams 1 and 2 got their turns while team 0 flooded the playground\n";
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
// FOLLOW-UP 1: "Tickets are fair but slow: a player can't join teammates inside if an opponent
//   is ahead in line. Keep it fair but let teammates share the playground."
// Why they ask: Solution 1 is strictly first-come-first-served, so the playground often runs
//   with one or two players while 10 could play.
// What we propose: TURNS. The team inside keeps admitting its players (up to 10), but once
//   another team is waiting, at most `maxBypass` more players of the current team may enter.
//   Then the playground drains and the next team's turn begins.
//
// FOLLOW-UP 2: "With 3 or more teams, can one waiting team still be starved by the others?"
// Why they ask: if the next turn simply goes to whoever wakes first, teams 1 and 2 could keep
//   swapping turns while team 3 never wins the race.
// What we propose: a queue of waiting teams in the order they started waiting. When a turn
//   ends, the team at the FRONT of that queue gets the next turn. Every team waits at most
//   one turn per team ahead of it.
//
// FOLLOW-UP 3: "Let a player give up after waiting too long."
// What we propose: tryPlayFor(team, game, ms). Without tickets this is simple: on timeout, decrease
//   your team's waiting count (and drop the team from the queue if nobody of it waits), then
//   notify, since that may let the next team in.
// ---------------------------------------------------------------------------------------
typedef chrono::steady_clock Clock;

class TurnPlayground {
    int capacity;
    int maxBypass;
    int inside;
    int turnTeam;                   // team whose turn it is (-1 = nobody yet)
    int admittedThisTurn;
    vector<int> waiting;            // waiting[t]: players of team t waiting
    deque<int> teamQueue;           // teams waiting for a turn, oldest first (follow-up 2)
    mutex m;
    condition_variable cv;

    bool anotherTeamWaiting(int team) {
        for (int t = 0; t < (int)waiting.size(); t++) {
            if (t != team && waiting[t] > 0) return true;
        }
        return false;
    }

    bool canEnter(int team) {       // call with the lock held
        if (inside == capacity) return false;
        if (team == turnTeam) {
            // My team's turn: keep going unless we've had our share while others wait.
            return !(anotherTeamWaiting(team) && admittedThisTurn >= maxBypass);
        }
        // Not my team's turn: I can only start a new turn when the playground is empty,
        // the current turn is over (used up, or nobody of that team is waiting),
        // and my team is first in the queue.
        if (inside > 0) return false;
        bool turnOver = turnTeam == -1 || waiting[turnTeam] == 0 || admittedThisTurn >= maxBypass;
        return turnOver && !teamQueue.empty() && teamQueue.front() == team;
    }

    void removeFromQueue(int team) {
        for (int i = 0; i < (int)teamQueue.size(); i++) {
            if (teamQueue[i] == team) {
                teamQueue.erase(teamQueue.begin() + i);
                return;
            }
        }
    }

    void startWaiting(int team) {
        waiting[team]++;
        bool queued = false;
        for (int i = 0; i < (int)teamQueue.size(); i++) if (teamQueue[i] == team) queued = true;
        if (!queued && team != turnTeam) teamQueue.push_back(team);
    }

    void admit(int team) {
        if (team != turnTeam) {                 // a new turn begins
            removeFromQueue(team);
            if (turnTeam != -1 && waiting[turnTeam] > 0) teamQueue.push_back(turnTeam);   // old team re-queues
            turnTeam = team;
            admittedThisTurn = 0;
        }
        admittedThisTurn++;
        waiting[team]--;
        inside++;
    }

public:
    TurnPlayground(int capacity, int maxBypass, int teams) : waiting(teams, 0) {
        this->capacity = capacity;
        this->maxBypass = maxBypass;
        inside = 0;
        turnTeam = -1;
        admittedThisTurn = 0;
    }

    // One player's whole visit: wait for the team's turn, play, leave.
    void play(int team, function<void()> game) {
        {
            unique_lock<mutex> lock(m);
            startWaiting(team);
            while (!canEnter(team)) cv.wait(lock);
            admit(team);
        }
        game();                                 // playing, without the mutex
        {
            lock_guard<mutex> lock(m);
            inside--;
            cv.notify_all();
        }
    }

    // Follow-up 3: the same visit, but give up if the turn doesn't come within timeoutMs.
    bool tryPlayFor(int team, function<void()> game, int timeoutMs) {
        {
            unique_lock<mutex> lock(m);
            startWaiting(team);
            Clock::time_point deadline = Clock::now() + chrono::milliseconds(timeoutMs);
            while (!canEnter(team)) {
                if (cv.wait_until(lock, deadline) == cv_status::timeout && !canEnter(team)) {
                    waiting[team]--;
                    if (waiting[team] == 0) removeFromQueue(team);
                    cv.notify_all();
                    return false;
                }
            }
            admit(team);
        }
        game();
        {
            lock_guard<mutex> lock(m);
            inside--;
            cv.notify_all();
        }
        return true;
    }
};

TurnPlayground* pg;
mutex checkMutex;
vector<int> onField(4, 0);

void onTheField(int team) {         // what a player does while playing (with the test's checks)
    {
        lock_guard<mutex> lock(checkMutex);
        onField[team]++;
        int total = 0;
        for (int t = 0; t < 4; t++) {
            total += onField[t];
            if (t != team) assert(onField[t] == 0);   // never two teams at once
        }
        assert(total <= 10);
    }
    this_thread::sleep_for(chrono::microseconds(200));
    lock_guard<mutex> lock(checkMutex);
    onField[team]--;
}

atomic<bool> visitorsDone(false);
void flooder() {                                // team 0 keeps playing until the others are done
    while (!visitorsDone) pg->play(0, bind(onTheField, 0));
}
void visitor(int team) {
    for (int i = 0; i < 15; i++) pg->play(team, bind(onTheField, team));
}

void longGame() { this_thread::sleep_for(chrono::milliseconds(100)); }
void quickGame() {}
void team1StaysLong() { pg->play(1, longGame); }

void run() {
    pg = new TurnPlayground(10, 6, 4);
    vector<thread> flood, visitors;
    for (int i = 0; i < 12; i++) flood.push_back(thread(flooder));
    for (int team = 1; team <= 3; team++) {
        for (int i = 0; i < 3; i++) visitors.push_back(thread(visitor, team));
    }
    for (int i = 0; i < (int)visitors.size(); i++) visitors[i].join();   // hangs if a team starves
    visitorsDone = true;
    for (int i = 0; i < (int)flood.size(); i++) flood[i].join();

    thread t1(team1StaysLong);                  // team 1 is inside for 100 ms...
    this_thread::sleep_for(chrono::milliseconds(20));
    bool gotIn = pg->tryPlayFor(2, quickGame, 30);   // ...so team 2 gives up after 30 ms
    assert(!gotIn);
    t1.join();
    pg->play(2, quickGame);                     // and team 2 can still get a turn afterwards
    delete pg;
    cout << "Solution 2 OK: 4 teams, turns in queue order, teammates share, timeouts leave cleanly\n";
}

}  // namespace followups

// =====================================================================================
// SOLUTION 3 — advanced. Same ideas with more idiomatic C++ (RAII helpers, lambdas,
// templates, std::optional) plus extra variants and follow-ups. Read after Solution 2.
// =====================================================================================

// NEW IN THIS FILE (explained in BASICS.md):
//  - "turns" instead of strict FIFO: teammates may overtake each other, but only K times once
//    another team is waiting
//  - a queue of TEAMS (not players) ordered by who has waited longest; a team that just played
//    goes to the back
//  - a small metric (how full the playground was when each player entered), to compare policies

namespace advanced {

class TurnPlayground {
    std::mutex m;
    std::condition_variable cv;
    const int capacity, maxBypass;
    int inside = 0, current = -1, admittedThisTurn = 0;
    std::map<int, int> waiting;               // team -> players waiting
    std::deque<int> teamOrder;                // teams with waiting players, longest-waiting first

    bool otherTeamWaiting() const {
        for (auto& [team, n] : waiting) if (team != current && n > 0) return true;
        return false;
    }
    bool canEnter(int team) const {
        if (inside == 0) return !teamOrder.empty() && teamOrder.front() == team;   // empty: whose turn?
        return team == current && inside < capacity &&
               (!otherTeamWaiting() || admittedThisTurn < maxBypass);           // bounded overtaking
    }
    void moveToBack(int team) {
        teamOrder.erase(std::remove(teamOrder.begin(), teamOrder.end(), team), teamOrder.end());
        if (waiting[team] > 0) teamOrder.push_back(team);
    }

public:
    std::atomic<long> admitted{0}, fullnessSum{0};   // test metrics: average players inside at entry

    TurnPlayground(int capacity, int maxBypass) : capacity(capacity), maxBypass(maxBypass) {}

    void enter(int team) {
        std::unique_lock lk(m);
        if (waiting[team]++ == 0) teamOrder.push_back(team);
        cv.wait(lk, [&] { return canEnter(team); });
        --waiting[team];
        if (inside == 0 && team != current) admittedThisTurn = 0;   // a new turn starts
        current = team;
        ++inside;
        ++admittedThisTurn;
        moveToBack(team);                    // after playing, this team queues behind the others
        ++admitted; fullnessSum += inside;
        cv.notify_all();
    }
    void leave() {
        { std::lock_guard lk(m); --inside; }
        cv.notify_all();
    }
};

void run() {
    TurnPlayground p(10, 20);
    std::atomic<bool> done{false};
    for (auto& c : playersOnTeam) c = 0;
    std::vector<std::thread> flood, visitors;
    for (int i = 0; i < 12; ++i) flood.emplace_back([&] { while (!done) { p.enter(0); game(0); p.leave(); } });
    for (int t = 1; t <= 2; ++t)
        for (int i = 0; i < 3; ++i)
            visitors.emplace_back([&, t] { for (int k = 0; k < 20; ++k) { p.enter(t); game(t); p.leave(); } });
    for (auto& v : visitors) v.join();
    done = true;
    for (auto& f : flood) f.join();
    std::printf("Solution 3 OK: no starvation; average %.1f players already inside when someone entered\n",
                (double)p.fullnessSum / p.admitted);
}
}  // namespace advanced

// Interview follow-ups to raise yourself:
//  - Choosing K: K = 0 means strict alternation between teams once anyone is waiting (fair, but the
//    field is often half empty); a large K uses the field well but makes waiting teams wait longer.
//    The worst-case wait is about (number of teams) x (K + 10) play sessions.
//  - Priority teams, or a time limit per turn instead of a count: same structure, different canEnter.
//  - Many teams: keep teamOrder as a queue and waiting counts in a map, as here, so checks stay cheap.
//  - This is the same family as readers-writers (problem 9): a "team" is like "readers", and turns
//    are the fairness fix that stops one side starving the other.
