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
#include <cstdlib>
#include <ctime>
#include <cassert>
using namespace std;

// =====================================================================================
// SOLUTION 1 — beginner-friendly. Read this first.
// Plain class, simple names. This is what to write for the LeetCode problem.
// =====================================================================================

// NEW IN THIS FILE (explained in BASICS.md):
//  - function<void()> callbacks passed in by the caller (turnGreen, crossCar) — BASICS §7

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
// The test plays the LeetCode judge: it starts 200 car threads, each with a random direction,
// and gives carArrived two functions to call. While a car "crosses", the test checks that no
// car from the OTHER road is in the intersection at the same moment.
TrafficLight* light1;
mutex testMutex;                    // protects the three variables below
int carsCrossing[3] = {0, 0, 0};    // carsCrossing[1]: road A cars inside now, [2]: road B
bool crash = false;                 // set if both roads were ever inside together
int lightSwitches = 0;

void turnGreen() {                  // the test's turnGreen(): just count the switches
    lock_guard<mutex> lock(testMutex);
    lightSwitches++;
}

void cross(int road) {              // one car drives through on `road`
    int otherRoad = 3 - road;       // 1 -> 2, 2 -> 1
    {
        lock_guard<mutex> lock(testMutex);
        if (carsCrossing[otherRoad] > 0) crash = true;    // the other road is inside!
        carsCrossing[road]++;                             // I'm in
    }
    this_thread::yield();           // stay inside a moment, so a bad light would get caught
    {
        lock_guard<mutex> lock(testMutex);
        carsCrossing[road]--;                             // I'm out
    }
}

// carArrived wants crossCar as a function with NO arguments, so one tiny function per road:
void crossRoadA() { cross(1); }
void crossRoadB() { cross(2); }

void runCar(int carId, int direction) {
    if (direction <= 2) {           // directions 1 and 2 are on road A
        light1->carArrived(carId, 1, direction, turnGreen, crossRoadA);
    } else {                        // directions 3 and 4 are on road B
        light1->carArrived(carId, 2, direction, turnGreen, crossRoadB);
    }
}

int main() {
    light1 = new TrafficLight();
    srand(time(nullptr));
    vector<thread> cars;
    for (int i = 0; i < 200; i++) {
        int direction = 1 + rand() % 4;     // pick in main: rand() isn't safe to call from many threads
        cars.push_back(thread(runCar, i, direction));
    }
    for (int i = 0; i < (int)cars.size(); i++) cars[i].join();
    assert(!crash);
    assert(lightSwitches > 0);
    delete light1;
    cout << "Solution 1 OK: " << lightSwitches << " light switches, no crashes\n";
    advanced::run();
}

// =====================================================================================
// SOLUTION 2 — advanced. Cars on the green road cross IN PARALLEL; the light switches
// only when the intersection is empty; and a waiting road gets green after at most
// maxBypass more cars from the other road (no starvation). Read after Solution 1.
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
    std::cout << "Solution 2 OK: roads never mix, up to " << maxTogether
              << " cars crossed together, " << x.switches << " light switches\n";
}
// Discuss: maxBypass trades throughput (fewer switches, more cars per green) for fairness
// (shorter worst-case wait on the quiet road). Real controllers also use a timer: green for at
// most T seconds — swap the car count for a deadline and wait_until.
}  // namespace advanced
