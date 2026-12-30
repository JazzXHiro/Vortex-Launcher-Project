// What counts as idle in a play session (source/idle_tracker.cpp).
// Build with -DVORTEX_BUILD_TESTS=ON, run VortexIdleTrackerTest.exe.
//
// Includes the source itself: the controller half is private to that file.

#include "../source/idle_tracker.cpp"

#include <cstdio>

static int g_failed = 0;
static int g_checks = 0;

static void check(bool ok, const std::string &what) {
    ++g_checks;
    if (!ok) {
        ++g_failed;
        std::printf("FAIL  %s\n", what.c_str());
    }
}

static void about(const std::string &what, long long got, long long wanted) {
    check(got >= wanted - 2 && got <= wanted + 2,
          what + "  got " + std::to_string(got) + ", wanted " + std::to_string(wanted));
}

// ── Stretches ────────────────────────────────────────────────────────────────

// A session on a made-up clock, sampled every two seconds while awake.
struct Session {
    IdleStretches stretches;
    unsigned long long now = 1000000, lastInput = 1000000;

    void sample() { stretches.sample(now, now - lastInput); }
    void quiet(int seconds) {
        for (int i = 0; i < seconds; i += 2) { now += 2000; sample(); }
    }
    void played(int seconds) {
        for (int i = 0; i < seconds; i += 2) { now += 2000; lastInput = now - 300; sample(); }
    }
    // Nothing runs while the PC sleeps; wakeInput is a key or the mouse.
    void sleep(int seconds, bool wakeInput) {
        now += seconds * 1000ULL;
        if (wakeInput) lastInput = now - 50;
        sample();
    }
};

static void testStretches() {
    { Session s; s.played(3600);
      about("an hour played", s.stretches.seconds(), 0); }
    { Session s; s.played(60); s.quiet(290); s.played(60);
      about("a pause under the threshold", s.stretches.seconds(), 0); }
    { Session s; s.played(60); s.quiet(600);
      about("a pause still open", s.stretches.seconds(), 600);
      s.played(60);
      about("a pause that ended", s.stretches.seconds(), 600);
      s.quiet(400); s.played(60);
      // Each runs from the last input before it to the first one after.
      about("a second pause", s.stretches.seconds(), 602 + 402); }

    { Session s; s.played(600); s.sleep(8 * 3600, true); s.played(600);
      about("a sleep ended by a key", s.stretches.seconds(), 8 * 3600); }
    { Session s; s.played(600); s.sleep(8 * 3600, false); s.quiet(20); s.played(600);
      about("a sleep ended by the lid", s.stretches.seconds(), 8 * 3600 + 20); }
    // 27 December 2026: nine minutes without input, then half an hour asleep.
    { Session s; s.played(600); s.quiet(527); s.sleep(1839, true); s.played(600);
      about("a pause that went into a sleep", s.stretches.seconds(), 527 + 1839); }
    { Session s; s.played(600); s.quiet(600); s.sleep(900, false); s.sleep(900, true); s.played(60);
      about("a sleep woken briefly in the middle", s.stretches.seconds(), 2400); }
    { Session s; s.played(600); s.sleep(120, true); s.played(600);
      about("a sleep under the threshold", s.stretches.seconds(), 0); }

    // The tick count moves in steps of up to 16 ms, so a stretch that goes on
    // does not come out to the millisecond.
    { IdleStretches s; unsigned long long now = 0;
      for (int i = 0; i < 600; ++i) { now += 2000; s.sample(now, now - (i % 2 ? 0 : 16)); }
      about("a pause on a coarse clock", s.seconds(), 1200); }
    check(IdleStretches().seconds() == 0, "never sampled");
}

// ── Controllers ──────────────────────────────────────────────────────────────

static XINPUT_STATE g_pad{};
static bool g_plugged = true;
static int  g_emptyQueries = 0;

static DWORD WINAPI fakeState(DWORD slot, XINPUT_STATE *out) {
    if (slot != 0 || !g_plugged) { ++g_emptyQueries; return ERROR_DEVICE_NOT_CONNECTED; }
    *out = g_pad;
    return ERROR_SUCCESS;
}

static void set(WORD buttons, SHORT lx = 0, BYTE trigger = 0) {
    ++g_pad.dwPacketNumber;
    g_pad.Gamepad = {};
    g_pad.Gamepad.wButtons     = buttons;
    g_pad.Gamepad.sThumbLX     = lx;
    g_pad.Gamepad.bLeftTrigger = trigger;
}

static void testPads() {
    set(XINPUT_GAMEPAD_A);
    GamepadWatcher pads(fakeState);
    check(!pads.sample(), "a button down from the start is no input");
    check(pads.any_connected(), "the pad is found");
    set(0);
    check(pads.poll(), "letting it go is");
    check(!pads.poll() && !pads.sample(), "a pad at rest is quiet");

    set(XINPUT_GAMEPAD_A);
    const bool down = pads.poll();
    set(0);
    const bool up = pads.poll();
    check(down && up && !pads.poll(), "a tap between two samples is seen");
    check(!pads.sample() && pads.counted[0] == 2 && pads.connected[0] == 3,
          "and goes down as one sample with input");
    check(pads.changed[0] == 2, "and as one with changes");

    set(0, 3000);
    check(!pads.poll() && !pads.poll() && !pads.sample(), "a drifting stick is no input");
    set(0, 20000);
    const bool blip = pads.poll();
    set(0);
    check(!blip && !pads.poll(), "one stray stick report is no input");
    set(0, 20000);
    pads.poll();
    check(pads.poll() && pads.sample(), "a stick held out is");
    set(0, 0, 200);
    check(pads.poll(), "a trigger is");
    set(0);
    pads.sample();

    g_emptyQueries = 0;
    for (int i = 0; i < 40; ++i) pads.poll();
    check(g_emptyQueries == 0, "polling leaves empty slots alone");
    g_plugged = false;
    check(!pads.poll() && !pads.any_connected(), "a pad unplugged");
    g_plugged = true;
    set(XINPUT_GAMEPAD_B);
    check(!pads.poll() && !pads.sample(), "plugged back in with a button down");

    GamepadWatcher none(nullptr);
    check(!none.sample() && !none.poll() && !none.any_connected(), "no XInput");
}

int main() {
    testStretches();
    testPads();
    std::printf("%d checks, %d failed\n", g_checks, g_failed);
    return g_failed ? 1 : 0;
}
