// SPDX-License-Identifier: GPL-3.0-or-later
// Simulates a display, its three framebuffers and the game's steps, to check that the cursor and
// the map move at 60 pictures a second without slowing the game down.
// c++ -std=c++17 tests/switch_pacing.cpp -o /tmp/pacing && /tmp/pacing
#include "../platform/switch/step_pacer.hpp"

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <deque>
#include <utility>
#include <vector>

#define CHECK(x)                                                                                     \
    do {                                                                                             \
        if (!(x)) {                                                                                  \
            printf("FAIL %s:%d: %s (%s)\n", __FILE__, __LINE__, #x, name);                           \
            exit(1);                                                                                 \
        }                                                                                            \
    } while (0)

using ra2switch::StepPacer;
constexpr double ms = 1e6;
const char *name = "";

struct Load {
    double draw = 5, step = 4;       // the game's picture and the rest of a step, in ms
    double map = 6, cursor = 1.2;    // a picture between steps
    double hz = 60, gpu = 2;
    int refreshes = 2;
    bool pan = false, aim = false, event = true;
    double spike_at = -1, spike = 0; // seconds, ms
};

struct Sim {
    Load load;
    StepPacer pacer;
    double clock = 5000.3 * ms, period, next_refresh;
    bool set = false;               // the refresh event
    double pointer = 0, camera = 0; // where the player has them, by time
    double drawn_camera = 0, drawn_pointer = 0;
    struct Queued { double ready, value; };
    std::deque<Queued> queue;
    double on_screen = 0, blocked = 0;
    std::vector<double> shown; // what each refresh showed
    int steps = 0, between = 0;

    explicit Sim(const Load &l) : load(l), period(1e9 / l.hz), next_refresh(clock + 7 * ms) {}

    void run_to(double time)
    {
        while (next_refresh <= time) {
            if (!queue.empty() && queue.front().ready <= next_refresh) {
                on_screen = queue.front().value;
                queue.pop_front();
            }
            shown.push_back(on_screen);
            set = true;
            next_refresh += period;
        }
        clock = std::max(clock, time);
    }
    void work(double time) { run_to(clock + time * ms); }
    void present()
    {
        const double start = clock;
        while (queue.size() >= 2) // one of three is on the screen
            run_to(next_refresh);
        blocked += clock - start;
        queue.push_back({clock + load.gpu * ms, drawn_camera + drawn_pointer});
        pacer.submitted(now());
    }

    uint64_t now() { return uint64_t(clock); }
    bool has_event() { return load.event; }
    bool wait_event(uint64_t timeout)
    {
        const double limit = clock + timeout;
        while (!set && next_refresh <= limit)
            run_to(next_refresh);
        if (!set)
            run_to(limit);
        else
            work(.05); // the thread wakes a little later
        return std::exchange(set, false);
    }
    void sleep(uint64_t time) { run_to(clock + time); }
    void poll()
    {
        if (load.pan) camera = clock / ms;
        if (load.aim) pointer = clock / ms;
    }
    bool moved(StepPacer::Picture kind)
    {
        return kind == StepPacer::Map ? camera != drawn_camera : pointer != drawn_pointer;
    }
    void draw(StepPacer::Picture kind)
    {
        ++between;
        if (kind == StepPacer::Map)
            drawn_camera = camera;
        drawn_pointer = pointer;
        work(kind == StepPacer::Map ? load.map : load.cursor);
        present();
    }

    void play(double seconds)
    {
        const double begin = clock, end = clock + seconds * 1e9;
        while (clock < end) {
            const double spike = load.spike_at >= 0 && clock - begin >= load.spike_at * 1e9 ? load.spike : 0;
            if (spike)
                load.spike_at = -1;
            poll(); // Main_Loop reads the input, draws, and works out the step
            drawn_camera = camera;
            work(load.draw);
            drawn_pointer = pointer;
            present();
            work(load.step + spike);
            pacer.wait(*this, load.refreshes);
            if (load.refreshes > 0)
                poll();
            ++steps;
        }
    }
};

struct Result {
    double steps, pictures, between, blocked, uneven; // per second, and the worst change of speed
};

Result run(const char *title, const Load &load, double warm_up = 1)
{
    name = title;
    Sim sim(load);
    sim.play(warm_up);
    const size_t first = sim.shown.size();
    const int steps = sim.steps, between = sim.between;
    const double blocked = sim.blocked, seconds = 10, start = sim.clock;
    sim.play(seconds);
    const double took = (sim.clock - start) / 1e9;
    int pictures = 0;
    double uneven = 0;
    for (size_t i = first; i < sim.shown.size(); ++i) {
        const double moved = sim.shown[i] - sim.shown[i - 1];
        pictures += moved != 0;
        uneven = std::max(uneven, std::fabs(moved - sim.period / ms * (load.pan + load.aim)));
    }
    const Result r{(sim.steps - steps) / took, pictures / took, (sim.between - between) / took,
                   (sim.blocked - blocked) / ms / took, uneven};
    printf("%-44s %5.1f steps  %5.1f pictures  %4.1f between  blocked %5.1f ms/s  uneven %4.1f ms\n", title, r.steps,
           r.pictures, r.between, r.blocked, r.uneven);
    return r;
}

int main()
{
    auto near = [](double value, double wanted, double by) { return std::fabs(value - wanted) <= by; };
    Load load;
    load.aim = true;
    Result r = run("mission, cursor", load);
    CHECK(near(r.steps, 30, .2) && near(r.pictures, 60, .5) && r.uneven < 1 && r.blocked < 1);
    load.pan = true;
    r = run("mission, map and cursor", load);
    CHECK(near(r.steps, 30, .2) && near(r.pictures, 60, .5) && r.uneven < 1 && r.blocked < 1);
    load.aim = false;
    r = run("mission, map", load);
    CHECK(near(r.steps, 30, .2) && near(r.pictures, 60, .5) && r.uneven < 1 && r.blocked < 1);
    for (double hz : {59.7, 60.3}) {
        load.hz = hz;
        r = run(hz < 60 ? "display at 59.7 Hz" : "display at 60.3 Hz", load);
        CHECK(near(r.steps, hz / 2, .2) && near(r.pictures, hz, .5) && r.uneven < 1);
        load.event = false;
        r = run(hz < 60 ? "timer, display at 59.7 Hz" : "timer, display at 60.3 Hz", load);
        CHECK(near(r.steps, 30, .5) && r.pictures > 58);
        load.event = true;
    }
    load.hz = 60;

    // More to do in each step: drawing fits before the first refresh, the rest runs into the second.
    load.draw = 9, load.step = 9, load.map = 9;
    r = run("busy mission, map", load);
    CHECK(near(r.steps, 30, .2) && near(r.pictures, 60, .5));
    // No time left. The steps come as often as they would alone.
    for (double step : {12., 20., 30., 45.}) {
        load.draw = 12, load.step = step, load.map = 12;
        load.pan = false;
        const Result alone = run("heavy battle, nothing moved", load);
        load.pan = true;
        r = run("heavy battle, map", load);
        CHECK(r.steps > alone.steps - .3 && near(alone.steps, std::min(30., 1000 / (12 + step)), 1.2));
        load.pan = false, load.aim = true;
        r = run("heavy battle, cursor", load);
        CHECK(r.steps > alone.steps - .3);
        load.aim = false;
    }

    // Nothing moves: no pictures between the steps.
    load = {};
    r = run("mission, nothing moved", load);
    CHECK(near(r.steps, 30, .2) && r.between == 0);
    load.pan = true, load.refreshes = 3;
    r = run("slow motion, map", load);
    CHECK(near(r.steps, 20, .2) && near(r.pictures, 60, .5) && r.uneven < 1);
    load.refreshes = 1;
    r = run("60 steps, map", load);
    CHECK(near(r.steps, 60, .5) && near(r.pictures, 60, .5) && r.between == 0 && r.blocked < 1);
    load.refreshes = 0, load.draw = 4, load.step = 3;
    r = run("fastest skirmish, map", load);
    CHECK(near(r.steps, 60, .5) && r.between == 0); // as fast as the framebuffers allow

    // After a hitch, the steps go on in time instead of rushing.
    load = {};
    load.pan = true, load.spike_at = 4, load.spike = 150;
    r = run("a 150 ms hitch", load);
    CHECK(near(r.steps, 29.6, .3) && r.pictures > 58);
    // One slow picture doesn't end them all.
    load = {};
    load.pan = true;
    name = "one slow picture";
    Sim sim(load);
    sim.play(1);
    sim.pacer.cost[StepPacer::Map] = StepPacer::refresh;
    sim.play(4);
    const int before = sim.between;
    sim.play(5);
    CHECK(near((sim.between - before) / 5., 30, .5));
    printf("PASS\n");
}
