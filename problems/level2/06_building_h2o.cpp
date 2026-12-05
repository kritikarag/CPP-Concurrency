// Building H2O (LeetCode 1117)
// Hydrogen and oxygen threads arrive in any order. They must leave in groups of
// exactly 2 H + 1 O; no thread from the next molecule may bond before the current one is complete.
// Idea: count slots in the current molecule; reset when it reaches 2H+1O.

// KEY LEARNING POINTS
//  - Treat the "current molecule" as a set of open slots: 2 H slots, 1 O slot.
//  - A thread waits until a slot of its kind is free, takes it, and if that completes the molecule,
//    resets the slots so the next molecule can form.
//  - Taking the slot and writing the output in the same critical section keeps the groups intact.
#include <iostream>
#include <thread>
#include <mutex>
#include <condition_variable>
#include <functional>
#include <string>
#include <vector>
#include <algorithm>
#include <cassert>
#include <chrono>
#include <map>
#include <set>
#include <deque>
#include <random>
#include <stdexcept>
#include <atomic>
using namespace std;

// =====================================================================================
// SOLUTION 1 — beginner-friendly. Read this first.
// Plain class, while(...) cv.wait(lock), simple names. This is what to write in an interview.
// =====================================================================================

// NEW IN THIS FILE (explained in BASICS.md):
//  - counting slots in the current group and resetting when the group is complete

namespace followups { void run(); }
namespace advanced { void run(); }

class H2O {
    mutex m;
    condition_variable cv;
    int hydrogenCount;              // H atoms in the molecule being built (0..2)
    int oxygenCount;                // O atoms in the molecule being built (0..1)

    void resetIfMoleculeComplete() {
        if (hydrogenCount == 2 && oxygenCount == 1) {
            hydrogenCount = 0;      // molecule done: open the slots for the next one
            oxygenCount = 0;
        }
    }

public:
    H2O() {
        hydrogenCount = 0;
        oxygenCount = 0;
    }

    void hydrogen(function<void()> releaseHydrogen) {
        unique_lock<mutex> lock(m);
        while (hydrogenCount == 2) cv.wait(lock);   // both H slots taken: wait for the next molecule
        releaseHydrogen();
        hydrogenCount++;
        resetIfMoleculeComplete();
        cv.notify_all();
    }

    void oxygen(function<void()> releaseOxygen) {
        unique_lock<mutex> lock(m);
        while (oxygenCount == 1) cv.wait(lock);     // O slot taken
        releaseOxygen();
        oxygenCount++;
        resetIfMoleculeComplete();
        cv.notify_all();
    }
};

// ---------- test ----------
H2O* water;
string output;
void releaseH() { output += 'H'; }
void releaseO() { output += 'O'; }
void runH() { water->hydrogen(releaseH); }
void runO() { water->oxygen(releaseO); }

int main() {
    water = new H2O();
    vector<thread> threads;
    for (int i = 0; i < 100; i++) {
        threads.push_back(thread(runO));
        threads.push_back(thread(runH));
        threads.push_back(thread(runH));
    }
    for (int i = 0; i < (int)threads.size(); i++) threads[i].join();
    for (int i = 0; i < (int)output.size(); i += 3) {            // every group of 3 = 2 H + 1 O
        int h = 0;
        for (int k = i; k < i + 3; k++) if (output[k] == 'H') h++;
        assert(h == 2);
    }
    cout << "Solution 1 OK: 100 molecules\n";
    delete water;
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
// FOLLOW-UP 1: "Make it work for any molecule: CO2, H2SO4, ..."
// Why they ask: Solution 1 hard-codes "2 H and 1 O". They want the general idea: a recipe
//   says how many atoms of each kind one molecule needs.
// What we propose: a recipe map (e.g. {'H': 2, 'O': 1}) and a count per element for the
//   molecule being built. An atom may join if its element still has a free slot.
//
// FOLLOW-UP 2: "An atom must not leave until its whole molecule is ready (bond together)."
// Why they ask: in Solution 1, the first H can be released before the O even exists — the
//   GROUPS in the output are right, but atoms don't actually wait for their partners.
// What we propose: a barrier per molecule. Each atom takes a slot and remembers the molecule
//   number; the atom that completes the molecule bumps the number and wakes everyone. The
//   others wait until the number changes (the same "generation" trick as the cyclic barrier,
//   problem 14). Only then does each atom call release().
//
// FOLLOW-UP 3: "Isn't there a starvation risk if H atoms flood in?"
// What we propose: no atom of a kind with a full slot can enter, so extra H atoms simply wait
//   for the next molecule; no molecule can be blocked by too many atoms of one kind.
// ---------------------------------------------------------------------------------------
class MoleculeFactory {
    map<char, int> recipe;          // atoms of each element per molecule
    map<char, int> taken;           // slots already taken in the molecule being built
    int atomsNeeded;                // total atoms per molecule
    int atomsJoined;                // atoms in the molecule being built
    int moleculeNumber;             // which molecule is being built (the "generation")
    mutex m;
    condition_variable cv;

public:
    string output;                  // released atoms, in order (written under the lock)

    MoleculeFactory(map<char, int> recipe) {
        this->recipe = recipe;
        atomsNeeded = 0;
        for (map<char, int>::iterator it = recipe.begin(); it != recipe.end(); it++) {
            atomsNeeded += it->second;
            taken[it->first] = 0;
        }
        atomsJoined = 0;
        moleculeNumber = 0;
    }

    void atom(char element) {
        unique_lock<mutex> lock(m);
        while (taken[element] == recipe[element]) cv.wait(lock);    // my slots are full: next molecule
        taken[element]++;
        atomsJoined++;
        int myMolecule = moleculeNumber;
        if (atomsJoined == atomsNeeded) {                           // I completed the molecule
            moleculeNumber++;
            cv.notify_all();                                        // partners may leave
        } else {
            while (moleculeNumber == myMolecule) cv.wait(lock);     // wait for my partners (follow-up 2)
        }
        output += element;                                          // "release" this atom
        // The last atom of this molecule to be released frees the slots for the next one.
        atomsJoined--;
        if (atomsJoined == 0) {
            for (map<char, int>::iterator it = taken.begin(); it != taken.end(); it++) it->second = 0;
            cv.notify_all();
        }
    }
};
// Note: while a molecule's atoms are being released, atomsJoined counts DOWN to 0, and no new
// atom can take a slot until then (all slots are still full), so molecules never interleave.

MoleculeFactory* factory;
void addAtom(char element) { factory->atom(element); }

bool groupsAreCorrect(string out, map<char, int> recipe, int size) {
    for (int i = 0; i < (int)out.size(); i += size) {
        map<char, int> counts;
        for (int k = i; k < i + size; k++) counts[out[k]]++;
        if (counts != recipe) return false;
    }
    return true;
}

void run() {
    map<char, int> water;
    water['H'] = 2;
    water['O'] = 1;
    factory = new MoleculeFactory(water);
    vector<thread> threads;
    for (int i = 0; i < 50; i++) {
        threads.push_back(thread(addAtom, 'H'));
        threads.push_back(thread(addAtom, 'H'));
        threads.push_back(thread(addAtom, 'O'));
    }
    for (int i = 0; i < (int)threads.size(); i++) threads[i].join();
    assert(groupsAreCorrect(factory->output, water, 3));
    delete factory;

    map<char, int> sulphuricAcid;   // H2SO4
    sulphuricAcid['H'] = 2;
    sulphuricAcid['S'] = 1;
    sulphuricAcid['O'] = 4;
    factory = new MoleculeFactory(sulphuricAcid);
    threads.clear();
    for (int i = 0; i < 20; i++) {
        threads.push_back(thread(addAtom, 'O'));
        threads.push_back(thread(addAtom, 'H'));
        threads.push_back(thread(addAtom, 'O'));
        threads.push_back(thread(addAtom, 'S'));
        threads.push_back(thread(addAtom, 'O'));
        threads.push_back(thread(addAtom, 'H'));
        threads.push_back(thread(addAtom, 'O'));
    }
    for (int i = 0; i < (int)threads.size(); i++) threads[i].join();
    assert(groupsAreCorrect(factory->output, sulphuricAcid, 7));
    delete factory;
    cout << "Solution 2 OK: 50 x H2O and 20 x H2SO4, atoms released only as whole molecules\n";
}

}  // namespace followups

// =====================================================================================
// SOLUTION 3 — advanced. Same ideas with more idiomatic C++ (RAII helpers, lambdas,
// templates, std::optional) plus extra variants and follow-ups. Read after Solution 2.
// =====================================================================================

// NEW IN THIS FILE (explained in BASICS.md):
//  - std::count from <algorithm> in the test to count 'H's

namespace advanced {
class H2O {
    std::mutex m; std::condition_variable cv;
    int h = 0, o = 0;                      // atoms bonded into the current molecule
    void finishIfComplete() {
        if (h == 2 && o == 1) { h = 0; o = 0; }
        cv.notify_all();
    }
public:
    std::string out;
    void hydrogen() {
        std::unique_lock lk(m);
        cv.wait(lk, [&] { return h < 2; });
        ++h; out += 'H';
        finishIfComplete();
    }
    void oxygen() {
        std::unique_lock lk(m);
        cv.wait(lk, [&] { return o < 1; });
        ++o; out += 'O';
        finishIfComplete();
    }
};

void run() {
    const int molecules = 300;
    H2O w; std::vector<std::thread> ts;
    for (int i = 0; i < molecules; ++i) {
        ts.emplace_back(&H2O::oxygen, &w);
        ts.emplace_back(&H2O::hydrogen, &w);
        ts.emplace_back(&H2O::hydrogen, &w);
    }
    for (auto& t : ts) t.join();
    for (size_t i = 0; i < w.out.size(); i += 3) {
        std::string g = w.out.substr(i, 3);
        assert(std::count(g.begin(), g.end(), 'H') == 2);
    }
    std::cout << "Solution 3 OK: " << molecules << " molecules, every group of 3 is 2H+1O\n";
}
// Follow-up: the semaphore + barrier solution in The Little Book of Semaphores, section 5.6.
}  // namespace advanced
