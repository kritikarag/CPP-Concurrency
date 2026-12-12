// DEBUGGING DRILL 6 — 3 bugs. Timebox: 20 minutes.
// A hand-made reader–writer lock. Readers may read together; a writer needs to be alone.
// The writer keeps x and y equal (it adds 1 to both); readers check that they ARE equal.
// Symptoms: the program hangs; fix that and readers can still see x != y now and then,
// and readers wait more than they need to.
// Based on: problems/level2_synchronization/09_reader_writer_lock.cpp
#include <iostream>
#include <thread>
#include <mutex>
#include <condition_variable>
#include <vector>
#include <atomic>
using namespace std;

class ReadWriteLock {
    int readers;                    // readers inside right now
    bool writing;                   // is a writer inside?
    mutex m;
    condition_variable cv;

public:
    ReadWriteLock() {
        readers = 0;
        writing = false;
    }

    void lockRead() {
        unique_lock<mutex> lock(m);
        while (writing) cv.wait(lock);
        readers++;
    }

    void unlockRead() {
        readers--;
        if (readers == 0) cv.notify_one();      // last reader out: a writer may go
    }

    void lockWrite() {
        unique_lock<mutex> lock(m);
        if (writing || readers > 0) cv.wait(lock);
        writing = true;
    }

    void unlockWrite() {
        lock_guard<mutex> lock(m);
        writing = false;
        cv.notify_one();
    }
};

ReadWriteLock rw;
int x = 0, y = 0;                    // protected by rw: always equal when nobody is writing
atomic<int> badReads(0);

void writer() {
    for (int i = 0; i < 2000; i++) {
        rw.lockWrite();
        x++;
        y++;
        rw.unlockWrite();
    }
}

void reader() {
    for (int i = 0; i < 5000; i++) {
        rw.lockRead();
        if (x != y) badReads++;
        rw.unlockRead();
    }
}

int main() {
    vector<thread> threads;
    for (int i = 0; i < 2; i++) threads.push_back(thread(writer));
    for (int i = 0; i < 6; i++) threads.push_back(thread(reader));
    for (int i = 0; i < (int)threads.size(); i++) threads[i].join();
    cout << "x = " << x << ", y = " << y << " (expected 4000 each), bad reads: " << badReads << " (expected 0)\n";
}
