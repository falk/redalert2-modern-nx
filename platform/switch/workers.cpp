// SPDX-License-Identifier: GPL-3.0-or-later
#include "workers.hpp"
#ifdef __SWITCH__
#include <switch.h>
#else
#include <condition_variable>
#include <mutex>
#include <system_error>
#include <thread>
#endif

namespace {
struct Event {
#ifdef __SWITCH__
    Semaphore value;
    void init() { semaphoreInit(&value, 0); }
    void post() { semaphoreSignal(&value); }
    void wait() { semaphoreWait(&value); }
#else
    std::mutex m;
    std::condition_variable cv;
    bool ready = false;
    void post() {
        std::lock_guard<std::mutex> lock(m);
        ready = true;
        cv.notify_one();
    }
    void wait() {
        std::unique_lock<std::mutex> lock(m);
        cv.wait(lock, [&]{ return ready; });
        ready = false;
    }
#endif
};
struct Worker {
    Event wake, done;
    void (*run)(void *) = nullptr;
    void *context = nullptr;
    bool started = false, busy = false, unavailable = false;
#ifdef __SWITCH__
    Thread thread{};
#else
    std::thread thread;
#endif
    static void loop(void *arg) {
        auto &w = *static_cast<Worker *>(arg);
        for (;;) {
            w.wake.wait();
            if (!w.run) break;
            w.run(w.context);
            w.done.post();
        }
    }
    bool init(unsigned slot) {
#ifdef __SWITCH__
        wake.init(); done.init();
        if (appletGetAppletType() != AppletType_Application ||
            R_FAILED(threadCreate(&thread, loop, this, nullptr, 128*1024, 0x2d, slot+1)))
            return false;
        if (R_FAILED(threadStart(&thread))) {
            threadClose(&thread);
            return false;
        }
#else
        (void)slot;
        try { thread = std::thread(loop, this); }
        catch (const std::system_error &) { return false; }
#endif
        return true;
    }
    void wait() {
        if (busy) done.wait();
        busy = false;
    }
    void stop() {
        if (!started) return;
        wait();
        run = nullptr;
        wake.post();
#ifdef __SWITCH__
        threadWaitForExit(&thread);
        threadClose(&thread);
#else
        thread.join();
#endif
        started = false;
    }
    ~Worker() { stop(); }
};
Worker pool[2];
}

extern "C" bool ra2_worker_start(unsigned slot, void (*run)(void *), void *context)
{
    if (slot >= 2 || !run) return false;
    Worker &w = pool[slot];
    if (w.busy || w.unavailable) return false;
    if (!w.started) {
        w.started = w.init(slot);
        if (!w.started) { w.unavailable = true; return false; }
    }
    w.run = run;
    w.context = context;
    w.busy = true;
    w.wake.post();
    return true;
}

extern "C" void ra2_worker_wait(unsigned slot)
{
    if (slot < 2) pool[slot].wait();
}
extern "C" void ra2_workers_shutdown()
{
    for (auto &w : pool) w.stop();
}
