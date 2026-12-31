// When to clean the HUD after the game's screen was made again (window resized, Virtual Desktop reconnecting).
// The cleanup is an upscaler restart, and a restart ITSELF makes the screen again (2 times): asking for one on every
// new screen is an endless loop (ERROS.md, 2026-12-27). Throwing away every screen near a restart is wrong too: the
// last real one is then never cleaned (ERROS.md, same day). So:
//   1. of the screens seen while a restart runs, or up to ECHO s after it, at most ECHOES are its own. Any other
//      leaves the HUD dirty, and dirty is remembered until a restart that comes after it;
//   2. screens seen while a restart is still waiting to run are cleaned by that restart;
//   3. at least COOLDOWN s between two automatic restarts;
//   4. never more than MAX in WINDOW s (a screen past that waits its turn), nor TOTAL in one run of the game.
// Locks 3 and 4 bound the harm even if an echo is read wrong. Plain C++, tested by plugin/test/guard_test.cpp.
#pragma once

struct ResetGuard {
    static constexpr double QUIET = 3, ECHO = 1.5, COOLDOWN = 30, WINDOW = 600;
    static constexpr int ECHOES = 2, MAX = 3, TOTAL = 40;

    bool started = false, dirty = false;
    int seen = 0, count = 0, echo_left = 0;
    double quiet_from = 0, echo_until = -1e9, fired[MAX]{};

    // now: seconds; resets: screens made so far; waiting: a restart (from any cause) is scheduled; running: it is on.
    // True: ask for one restart now.
    bool tick(double now, int resets, bool waiting, bool running) {
        if (!started) { started = true; seen = resets; }          // screens from before the first look
        int fresh = resets - seen;
        seen = resets;
        if (waiting) { dirty = false; expect_echo(now); return false; }
        if (running) echo_until = now + ECHO;
        if (running || now < echo_until) {
            const int own = fresh < echo_left ? fresh : echo_left;
            fresh -= own, echo_left -= own;
        }
        if (fresh > 0) dirty = true, quiet_from = now;
        if (running || !dirty || count >= TOTAL || now - quiet_from < QUIET) return false;   // a burst counts as one
        if (count > 0 && now - fired[(count - 1) % MAX] < COOLDOWN) return false;
        if (count >= MAX && now - fired[count % MAX] < WINDOW) return false;
        fired[count++ % MAX] = now;
        dirty = false;
        expect_echo(now);
        return true;
    }

    void expect_echo(double now) { echo_left = ECHOES, echo_until = now + ECHO; }
};
