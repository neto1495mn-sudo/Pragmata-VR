// Offline test of pv_reset_guard.h: a made-up game where a restart waits 0.3 s, runs 0.3 s, and itself makes the screen
// again, like the real one. "left dirty" = the last screen from outside came after the last restart.
#include <cstdio>
#include <vector>
#include "../pv_reset_guard.h"

struct Result { int restarts; bool dirty; };

// real: times the screen is made from outside; other: restarts asked by other parts of the mod; echo: delays after a
// restart is asked at which the restart makes screens of its own.
static Result run(double seconds, double fps, std::vector<double> real, std::vector<double> echo, std::vector<double> other = {}) {
    ResetGuard g;
    int resets = 0, restarts = 0;
    double asked = -1e9, last_real = -1, last_restart = -1;
    std::vector<double> coming, outside = real;
    const auto take = [](std::vector<double>& v, double t) {
        int n = 0;
        for (size_t i = 0; i < v.size();)
            if (v[i] <= t) ++n, v.erase(v.begin() + i);
            else ++i;
        return n;
    };
    for (double t = 0; t < seconds; t += 1 / fps) {
        if (const int n = take(outside, t)) resets += n, last_real = t;
        resets += take(coming, t);
        const auto start = [&] {
            asked = last_restart = t;
            for (double d : echo) coming.push_back(t + d);
        };
        if (take(other, t)) start();
        const bool waiting = t < asked + 0.3, running = !waiting && t < asked + 0.6;
        if (g.tick(t, resets, waiting, running)) { ++restarts; start(); }
    }
    return { restarts, last_real > last_restart };
}

static int failed = 0;
static void check(const char* what, Result r, int lo, int hi, bool must_be_clean = true) {
    const bool ok = r.restarts >= lo && r.restarts <= hi && !(must_be_clean && r.dirty);
    failed += !ok;
    printf("%s  %-62s restarts %d%s\n", ok ? "ok  " : "FAIL", what, r.restarts, r.dirty ? "  left dirty" : "");
}

int main() {
    const std::vector<double> echo = { 0.35, 0.65 };             // the game: one as it goes off, one as it comes back
    // the session of 18:39 (seconds after 18:39:00): the screen made 12 times, a restart from elsewhere at 49
    const std::vector<double> log1839 = { 42.0, 42.5, 43, 44, 45.0, 45.5, 46, 47, 50, 51.0, 51.3, 52 };
    for (double fps : { 90.0, 10.0, 2.0 }) {
        printf("-- %.0f fps\n", fps);
        check("nothing happens", run(3600, fps, {}, echo), 0, 0);
        check("one new screen", run(3600, fps, { 100 }, echo), 1, 1);
        check("burst of 6 new screens", run(3600, fps, { 100, 100.6, 101, 104, 104.5, 105 }, echo), 1, 2);
        check("two new screens far apart", run(3600, fps, { 100, 900 }, echo), 2, 2);
        check("18:39 today: screens around someone else's restart", run(3600, fps, log1839, echo, { 49 }), 1, 3);
        check("one new screen 1 s after someone else's restart", run(3600, fps, { 101, 101.1, 101.2 }, echo, { 100 }), 1, 2);
        check("restart of another part, nothing else", run(3600, fps, {}, echo, { 100 }), 0, 0);
        check("restart echo very late (20 s): at most 3 per 10 min", run(3600, fps, { 100 }, { 20, 20.5 }), 1, 18, false);
        check("restart echo late (40 s), the worst loop", run(3600, fps, { 100 }, { 40 }), 1, 18, false);
        check("restart echo after 5 minutes, 10 hours", run(36000, fps, { 100 }, { 300 }), 1, ResetGuard::TOTAL, false);
        check("a restart that makes 3 screens, not 2", run(3600, fps, { 100 }, { 0.35, 0.5, 0.65 }), 1, 18, false);
    }
    std::vector<double> storm;
    for (double t = 10; t < 3600; t += 1) storm.push_back(t);
    check("a new screen every second for an hour (never quiet)", run(3600, 90, storm, echo), 0, 0, false);
    std::vector<double> often;
    for (double t = 10; t < 3600; t += 12) often.push_back(t);
    check("a new screen every 12 s for an hour: 3 per 10 min", run(3600, 90, often, echo), 15, 18, false);
    check("6 screens, 1 per minute: the last ones wait, none lost", run(3600, 90, { 100, 160, 220, 280, 340, 400 }, echo), 4, 6);
    check("new screen 5 s after a cleanup is cleaned too", run(3600, 90, { 100, 109 }, echo), 2, 2);
    printf(failed ? "FAILED %d\n" : "ALL OK\n", failed);
    return failed != 0;
}
