// Traffic Light Controlled Intersection (LeetCode 1279)
// Two roads cross: road A (cars going north/south, directions 1 and 2) and road B (east/west,
// directions 3 and 4). There is one traffic light. Only cars on the road with the green light
// may cross. Initially road A is green.
// Each car is a thread that calls
//     carArrived(carId, roadId, direction, turnGreen, crossCar)
// If the car's road is red, it must call turnGreen() to switch the light, then crossCar().
// Rules: no two cars from DIFFERENT roads in the intersection at once; don't switch the light
// if it's already green for your road (no pointless switching).

// KEY LEARNING POINTS
//  - The LeetCode version (Solution 1) is just a mutex around "switch if needed, then cross".
//    Simple and correct, but only ONE car crosses at a time, even on the same road.
//  - The realistic version (Solution 2) lets every car on the green road cross together, and
//    switches the light only once the intersection is empty: it's a reader–writer lock where
//    both sides are "readers" of their own road (compare problems 9 and 11).
//  - Then starvation: if road A has endless traffic, road B never gets green. The fix is the
//    same "bounded bypass" as the party bathroom: after K cars from one road while the other
//    road is waiting, stop letting new cars in and switch.
#include <iostream>
#include <thread>
#include <mutex>
#include <condition_variable>
#include <functional>
#include <vector>
#include <atomic>
#include <cassert>
#include <string>
#include <chrono>
#include <map>
#include <set>
#include <deque>
#include <random>
#include <stdexcept>
#include <algorithm>
using namespace std;

// =====================================================================================
// SOLUTION 1 — beginner-friendly. Read this first.
// Plain class, simple names. This is what to write for the LeetCode problem.
// =====================================================================================

// NEW IN THIS FILE (explained in BASICS.md):
//  - function<void()> callbacks passed in by the caller (turnGreen, crossCar) — BASICS §7
//  - bind(f, x): a function<void()> that calls f(x) later — BASICS §7

namespace followups { void run(); }
namespace advanced { void run(); }

class TrafficLight {
    mutex m;
    int greenRoad;                  // 1 = road A is green, 2 = road B is green

public:
    TrafficLight() { greenRoad = 1; }

    void carArrived(int carId, int roadId, int direction,
                    function<void()> turnGreen, function<void()> crossCar) {
        lock_guard<mutex> lock(m);              // one car in the intersection at a time
        if (greenRoad != roadId) {              // my road is red: switch it
            turnGreen();
            greenRoad = roadId;
        }
        crossCar();
    }
};

// ---------- test ----------
// We count cars inside per road and check a car never enters while the other road has cars in.
TrafficLight* light1;
atomic<int> onRoad[3];              // onRoad[road]: cars from that road crossing right now
atomic<int> switches(0);
atomic<bool> violation(false);

void crossFor(int roadId) {
    onRoad[roadId]++;
    if (onRoad[3 - roadId] > 0) violation = true;     // the other road is in the intersection!
    this_thread::yield();
    onRoad[roadId]--;
}

void countSwitch() {                // what turnGreen() does in the test: count the switches
    switches++;
}

void runCar(int carId) {
    int roadId;
    if (carId % 3 == 0) roadId = 2;     // every third car is on road B, the rest on road A
    else roadId = 1;

    int direction;
    if (roadId == 1) direction = 1 + carId % 2;    // road A: directions 1 and 2
    else direction = 3 + carId % 2;                // road B: directions 3 and 4

    function<void()> turnGreen = countSwitch;
    function<void()> crossCar = bind(crossFor, roadId);   // "call crossFor(roadId) later"
    light1->carArrived(carId, roadId, direction, turnGreen, crossCar);
}

int main() {
    light1 = new TrafficLight();
    vector<thread> cars;
    for (int i = 0; i < 200; i++) cars.push_back(thread(runCar, i));
    for (int i = 0; i < (int)cars.size(); i++) cars[i].join();
    assert(!violation);
    assert(switches > 0);
    delete light1;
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
// FOLLOW-UP 1: "Solution 1 lets only one car cross at a time. Cars on the SAME road could
//   cross together."
// Why they ask: one mutex around the whole crossing is correct but wastes the intersection.
// What we propose: entry/exit counting (like the reader–writer lock): cars of the green road
//   enter together; the light may switch only when the intersection is empty. Cars cross
//   WITHOUT holding the mutex.
//
// FOLLOW-UP 2: "Road A is busy all day. Will road B ever get green?"
// Why they ask: with follow-up 1, road A's cars keep arriving and the intersection never
//   empties — road B starves.
// What we propose: bounded bypass. Once road B is waiting, at most `maxBypass` more cars from
//   road A may enter; then A's cars hold back, the intersection empties, and B gets green.
//
// FOLLOW-UP 3: "An ambulance arrives."
// Why they ask: priority on top of fairness.
// What we propose: emergency vehicles count separately. While one waits, no ordinary car may
//   enter on either road; once the intersection is empty the light switches to the ambulance's
//   road (if needed) and it goes first.
// ---------------------------------------------------------------------------------------
class SmartIntersection {
    int green;                      // 1 = road A, 2 = road B
    int inside;                     // cars crossing now (all on the green road)
    int waiting[3];                 // waiting[road]: ordinary cars waiting
    int passedWhileOtherWaits;      // cars let in on the green road while the other road waited
    int maxBypass;
    int emergenciesWaiting;
    mutex m;
    condition_variable cv;

public:
    int switches = 0;

    SmartIntersection(int maxBypass) {
        green = 1;
        inside = 0;
        waiting[0] = waiting[1] = waiting[2] = 0;
        passedWhileOtherWaits = 0;
        this->maxBypass = maxBypass;
        emergenciesWaiting = 0;
    }

    void switchTo(int road) {       // call with the lock held, only when inside == 0
        if (green != road) {
            green = road;
            switches++;
        }
        passedWhileOtherWaits = 0;
    }

    void carArrives(int road, bool emergency, function<void()> cross) {
        int other = 3 - road;
        {
            unique_lock<mutex> lock(m);
            if (emergency) {
                emergenciesWaiting++;
                while (inside > 0) cv.wait(lock);           // let the intersection empty
                emergenciesWaiting--;
                switchTo(road);
            } else {
                waiting[road]++;
                while (true) {
                    if (emergenciesWaiting > 0) {                       // follow-up 3: give way
                        cv.wait(lock);
                        continue;
                    }
                    bool otherWaits = waiting[other] > 0;
                    if (green == road && !(otherWaits && passedWhileOtherWaits >= maxBypass)) break;
                    if (green != road && inside == 0 && (!otherWaits || passedWhileOtherWaits >= maxBypass)) {
                        switchTo(road);
                        break;
                    }
                    cv.wait(lock);
                }
                waiting[road]--;
                if (waiting[other] > 0) passedWhileOtherWaits++;
            }
            inside++;
            cv.notify_all();                                // my road may be green now for others too
        }
        cross();                                            // follow-up 1: crossing without the lock
        {
            lock_guard<mutex> lock(m);
            inside--;
            if (inside == 0) cv.notify_all();
        }
    }
};

SmartIntersection* x;
mutex testMutex;
int onRoad[3] = {0, 0, 0};
bool crash = false;
int mostTogether = 0;

void cross(int road) {
    {
        lock_guard<mutex> lock(testMutex);
        onRoad[road]++;
        if (onRoad[3 - road] > 0) crash = true;
        if (onRoad[road] > mostTogether) mostTogether = onRoad[road];
    }
    this_thread::sleep_for(chrono::microseconds(200));
    lock_guard<mutex> lock(testMutex);
    onRoad[road]--;
}
void crossA() { cross(1); }
void crossB() { cross(2); }

void car(int id) {
    bool emergency = (id % 50 == 7);
    if (id % 4 == 0) x->carArrives(2, emergency, crossB);    // road B is the quiet road
    else x->carArrives(1, emergency, crossA);
}

void run() {
    x = new SmartIntersection(5);
    vector<thread> cars;
    for (int i = 0; i < 300; i++) cars.push_back(thread(car, i));
    for (int i = 0; i < (int)cars.size(); i++) cars[i].join();
    assert(!crash);
    cout << "Solution 2 OK: up to " << mostTogether << " cars crossed together, " << x->switches
         << " switches, roads never mixed\n";
    delete x;
}

}  // namespace followups

// =====================================================================================
// SOLUTION 3 — advanced. Cars on the green road cross IN PARALLEL; the light switches
// only when the intersection is empty; and a waiting road gets green after at most
// maxBypass more cars from the other road (no starvation). Read after Solution 2.
// =====================================================================================

// NEW IN THIS FILE (explained in BASICS.md):
//  - entry/exit protocol: lock to check-and-register, cross WITHOUT the lock, lock to leave
//    (the same shape as problem 15) — BASICS §19 rule 4
//  - arrays indexed by road: waiting[road], so the code has no if/else per road

namespace advanced {
class Intersection {
    std::mutex m; std::condition_variable cv;
    int green = 1;                    // road whose light is green
    int inside = 0;                   // cars currently crossing (all from road `green`)
    int waiting[3] = {0, 0, 0};       // waiting[road]: cars queued at a red light, or held back
    int passedWhileOtherWaits = 0;    // cars from `green` let in while the other road waited
    const int maxBypass;
public:
    std::atomic<int> switches{0};
    explicit Intersection(int maxBypass) : maxBypass(maxBypass) {}

    void carArrived(int road, const std::function<void()>& crossCar) {
        int other = 3 - road;
        {
            std::unique_lock lk(m);
            ++waiting[road];
            bool iSwitched = false;
            cv.wait(lk, [&] {
                if (green == road) {
                    // Green for me — but if the other road has waited through maxBypass cars, hold.
                    return !(waiting[other] > 0 && passedWhileOtherWaits >= maxBypass);
                }
                // Red for me: I may switch it only when the intersection is empty and either
                // nobody on the green road is waiting, or they've had their fair share.
                if (inside == 0 && (waiting[other] == 0 || passedWhileOtherWaits >= maxBypass)) {
                    green = road; passedWhileOtherWaits = 0; ++switches; iSwitched = true;
                    return true;
                }
                return false;
            });
            --waiting[road];
            if (waiting[other] > 0) ++passedWhileOtherWaits;
            ++inside;
            if (iSwitched) cv.notify_all();           // wake the other cars on my road: it's green now
        }
        crossCar();                                   // many cars from the same road at once
        {
            std::lock_guard lk(m);
            if (--inside == 0) cv.notify_all();       // last one out: the other road may switch
        }
    }
};

void run() {
    Intersection x(/*maxBypass=*/5);
    std::atomic<int> onRoad[3] = {0, 0, 0}, maxTogether{0};
    std::atomic<bool> bad{false};
    std::vector<std::thread> cars;
    for (int i = 0; i < 300; ++i) {
        int road = (i % 4 == 0) ? 2 : 1;              // road A is 3x busier than road B
        cars.emplace_back([&, road] {
            x.carArrived(road, [&] {
                int now = ++onRoad[road];
                if (onRoad[3 - road] > 0) bad = true;          // roads mixed
                int seen = maxTogether.load();
                while (now > seen && !maxTogether.compare_exchange_weak(seen, now)) {}
                std::this_thread::sleep_for(std::chrono::microseconds(200));
                --onRoad[road];
            });
        });
    }
    for (auto& t : cars) t.join();
    assert(!bad);
    std::cout << "Solution 3 OK: roads never mix, up to " << maxTogether
              << " cars crossed together, " << x.switches << " light switches\n";
}
// Discuss: maxBypass trades throughput (fewer switches, more cars per green) for fairness
// (shorter worst-case wait on the quiet road). Real controllers also use a timer: green for at
// most T seconds — swap the car count for a deadline and wait_until.
}  // namespace advanced
