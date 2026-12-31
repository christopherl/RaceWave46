#include <cstdio>
#include <cstdlib>

#include "common/rt64_wr64_native_rate.h"
#include "common/rt64_wr64_rate_governor.h"

static void check(bool condition, const char *message) {
    if (!condition) {
        std::fprintf(stderr, "FAIL: %s\n", message);
        std::exit(1);
    }
}

// Runs native steps at 20 Hz with a fixed cost per frame, as the workload queue does.
struct Sim {
    RT64::Wr64RateGovernor governor;
    uint32_t requested;
    int changes = 0;
    uint32_t last = 0;
    uint32_t run(int steps, double frameMs, double setupMs = 4.0) {
        for (int s = 0; s < steps; s++) {
            const uint32_t rate = governor.rate(requested);
            changes += (last != 0) && (rate != last);
            last = rate;
            const uint32_t count = (rate + 19) / 20;
            double render = 0.0;
            uint32_t frames = 0;
            while (frames < count) {
                if ((frames > 0) && governor.skipRemaining(setupMs + render, render / frames, 20)) break;
                render += frameMs;
                frames++;
            }
            governor.step(render, frames, setupMs, 20);
        }
        return governor.rate(requested);
    }
};

int main() {
    { Sim s{{}, 144}; check(s.run(200, 12.5) == 60 && s.changes == 1, "heavy scene goes straight to 60"); }
    { Sim s{{}, 144}; check(s.run(200, 10.0) == 80, "uses as many frames as fit"); }
    { Sim s{{}, 144}; check(s.run(200, 5.0) == 144, "light scene keeps the requested rate"); }
    { Sim s{{}, 60}; check(s.run(200, 13.0) == 60 && s.run(200, 30.0) == 60 && s.changes == 0, "60 is never reduced"); }
    { Sim s{{}, 48}; check(s.run(200, 30.0) == 48, "a lower manual rate is never touched"); }
    { Sim s{{}, 75}; check(s.run(200, 13.0) == 60, "75 falls back to 60"); }
    { Sim s{{}, 144}; s.run(100, 12.5); check(s.run(1200, 4.0) == 144, "recovers when the scene gets light"); }
    { Sim s{{}, 144}; s.run(100, 12.5); s.changes = 0;
      for (int i = 0; i < 40; i++) { s.run(110, 8.5); s.run(20, 13.5); }
      check(s.changes <= 12, "borderline scene settles"); }
    { Sim s{{}, 144}; s.run(100, 12.5); s.requested = 60; check(s.governor.rate(60) == 60, "user change applies at once"); }
    { RT64::Wr64RateGovernor g; g.rate(144); for (int i = 0; i < 50; i++) g.step(39.0, 3, 2.0, 30);
      check(g.rate(144) == 60, "30 Hz native steps"); }

    { RT64::Wr64RateGovernor g; g.rate(60);
      check(!g.skipRemaining(30.0, 13.0, 20), "normal step is complete");
      check(!g.skipRemaining(44.0, 15.0, 20), "small overrun is absorbed");
      check(g.skipRemaining(80.0, 40.0, 20), "stall leaves frames out");
      check(!g.skipRemaining(500.0, 40.0, 0), "unknown native rate never skips");
      g.step(120.0, 1, 4.0, 20); g.step(39.0, 3, 4.0, 20); g.step(39.0, 3, 4.0, 20);
      check(!g.skipRemaining(30.0, 13.0, 20), "one stall is forgotten quickly"); }

    { RT64::Wr64NativeRate r;
      check(r.of({0, 0, 0}) == 0 && r.of({0, 3, 3}) == 0 && r.of({3, 4, 3}) == 0, "unknown until three steps agree");
      check(r.of({3, 3, 3}) == 20, "three blanks are 20 Hz");
      check(r.of({3, 4, 3}) == 20 && r.of({3, 4, 2}) == 20 && r.of({2, 3, 3}) == 20, "a slip of a blank keeps the rate");
      check(r.of({4, 4, 3}) == 0 && r.of({3, 9, 3}) == 0, "a slower game loses it");
      check(r.of({2, 2, 3}) == 0 && r.of({2, 2, 2}) == 30 && r.of({2, 3, 2}) == 30, "another rate takes over");
      check(r.of({0, 0, 0}) == 0, "gone when nothing is shown"); }

    std::puts("PASS");
}
