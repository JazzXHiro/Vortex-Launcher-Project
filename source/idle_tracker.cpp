// Input sampling behind IdleTracker. See idle_tracker.h for why this exists.

#include "idle_tracker.h"
#include "vortex_log.h"

#include <algorithm>
#include <chrono>
#include <iterator>

#ifdef _WIN32
#define NOMINMAX
#include <windows.h>
#include <xinput.h>
#endif

namespace {

// Matches monitor_steam_session()'s poll interval. The system's idle clock needs
// nothing finer: the numbers that come out are compared against a five-minute
// threshold, and the OS reports how long it has been idle, so a late sample
// cannot skew the total.
constexpr int kSampleIntervalMs = 2000;

// A pad has no such clock: a button pressed and let go between two looks at it
// was never seen. A quick tap lasts around 80 ms, so connected pads are looked
// at this often in between.
constexpr int kPadPollMs = 50;

constexpr unsigned long kIdleThresholdMs = 5UL * 60UL * 1000UL;

#ifdef _WIN32

// XInput, resolved at runtime exactly as ui/controller_support.cpp does it, so
// a box without the DLL degrades to keyboard-and-mouse rather than failing to
// start. That file cannot be reused here: it is a QObject in the UI-only
// target, and this has to build into the CLI too.
class GamepadWatcher {
public:
    using XInputGetStateFn = DWORD(WINAPI *)(DWORD, XINPUT_STATE *);

    explicit GamepadWatcher(XInputGetStateFn getState) : m_getState(getState) {}

    GamepadWatcher() {
        // Newest first. 9_1_0 ships with every Windows since 7.
        const wchar_t *candidates[] = {L"xinput1_4.dll", L"xinput1_3.dll",
                                       L"xinput9_1_0.dll"};
        for (const wchar_t *name : candidates) {
            if (HMODULE lib = LoadLibraryW(name)) {
                m_getState = reinterpret_cast<XInputGetStateFn>(
                    GetProcAddress(lib, "XInputGetState"));
                if (m_getState) break;
                FreeLibrary(lib);
            }
        }
    }

    // True when any pad shows someone using it. sample() looks at every slot,
    // poll() only at the pads the last sample() found: empty slots are
    // expensive to query (XInputGetState re-enumerates USB), which is why
    // controller_support.cpp backs off on them, to this same sample interval.
    //
    // This is the whole reason the class exists: XInput activity does not
    // update GetLastInputInfo, so without it a session played entirely on a
    // controller reads as one long idle stretch.
    //
    // A changed packet number is NOT that signal. It moves on any change at
    // all, so a stick drifting a few units at rest, or a virtual pad
    // (ViGEm, DS4Windows, a Moonlight stream) re-sending near-identical
    // reports, ticked it on every sample and held idle at zero for whole
    // sessions. Input is a button pressed or released, a trigger pulled, or a
    // stick out past its deadzone -- the deadzones XInput itself recommends,
    // which are what a real hand clears and drift does not. Holding a stick
    // steadily out, auto-running, still counts: that is a stick off centre,
    // not a small change. A stick has to be out on two looks in a row, though:
    // at poll()'s rate a single stray report would otherwise be caught, and
    // each one would restart the idle clock.
    bool sample() {
        bool used = false;
        for (DWORD slot = 0; slot < XUSER_MAX_COUNT; ++slot) {
            used |= look(slot);
            if (m_known[slot]) {
                ++connected[slot];
                if (m_moved[slot]) ++changed[slot];
                if (m_used[slot]) ++counted[slot];
            }
            m_moved[slot] = m_used[slot] = false;
        }
        return used;
    }

    bool poll() {
        bool used = false;
        for (DWORD slot = 0; slot < XUSER_MAX_COUNT; ++slot)
            if (m_known[slot]) used |= look(slot);
        return used;
    }

    bool any_connected() const {
        return std::any_of(std::begin(m_known), std::end(m_known),
                           [](bool known) { return known; });
    }

    // Per slot, for IdleTracker::summary(): samples the pad was connected
    // for, samples its packet number moved on, samples that were real input --
    // each counting the polls since the sample before.
    long long connected[XUSER_MAX_COUNT] = {};
    long long changed[XUSER_MAX_COUNT]   = {};
    long long counted[XUSER_MAX_COUNT]   = {};

private:
    bool look(DWORD slot) {
        XINPUT_STATE state{};
        if (!m_getState || m_getState(slot, &state) != ERROR_SUCCESS) {
            m_known[slot] = false;
            return false;
        }

        const XINPUT_GAMEPAD &pad = state.Gamepad;
        const bool stickOut = outside(pad.sThumbLX, pad.sThumbLY,
                                      XINPUT_GAMEPAD_LEFT_THUMB_DEADZONE) ||
                              outside(pad.sThumbRX, pad.sThumbRY,
                                      XINPUT_GAMEPAD_RIGHT_THUMB_DEADZONE);
        // The first look after a pad appears is its baseline: a button already
        // down is not new input, and there is nothing to compare.
        const bool used =
            m_known[slot] &&
            (pad.wButtons != m_buttons[slot] || pad.wButtons != 0 ||
             pad.bLeftTrigger > XINPUT_GAMEPAD_TRIGGER_THRESHOLD ||
             pad.bRightTrigger > XINPUT_GAMEPAD_TRIGGER_THRESHOLD ||
             (stickOut && m_stickOut[slot]));

        if (m_known[slot] && state.dwPacketNumber != m_packet[slot])
            m_moved[slot] = true;
        m_packet[slot]   = state.dwPacketNumber;
        m_buttons[slot]  = pad.wButtons;
        m_stickOut[slot] = stickOut;
        m_known[slot]    = true;
        if (used) m_used[slot] = true;
        return used;
    }

    // Measured as a radius, so a diagonal is held to the same distance as a
    // straight push.
    static bool outside(SHORT x, SHORT y, int deadzone) {
        const long long dx = x, dy = y;
        return dx * dx + dy * dy >
               static_cast<long long>(deadzone) * deadzone;
    }

    XInputGetStateFn m_getState = nullptr;
    DWORD            m_packet[XUSER_MAX_COUNT]  = {};
    WORD             m_buttons[XUSER_MAX_COUNT] = {};
    bool             m_stickOut[XUSER_MAX_COUNT] = {};
    bool             m_known[XUSER_MAX_COUNT]   = {};
    // Since the last sample(): its packet number changed; it was used.
    bool             m_moved[XUSER_MAX_COUNT]   = {};
    bool             m_used[XUSER_MAX_COUNT]    = {};
};

unsigned long system_idle_ms() {
    LASTINPUTINFO info{};
    info.cbSize = sizeof(info);
    if (!GetLastInputInfo(&info)) return 0;

    // dwTime is a 32-bit tick count and wraps every ~49.7 days. Truncating the
    // 64-bit clock to match keeps the subtraction correct across that wrap --
    // comparing the two widths directly yields a nonsense delta afterwards.
    const DWORD now = static_cast<DWORD>(GetTickCount64());
    return static_cast<unsigned long>(now - info.dwTime);
}

#endif  // _WIN32

}  // namespace

std::string IdleTracker::summary() const {
    std::lock_guard<std::mutex> lock(m_mutex);
    if (m_samples == 0)
        return "idle check: no samples taken";

    std::string out = "idle check: longest without keyboard/mouse " +
                      vlog::duration(static_cast<long long>(m_maxSystemIdleMs / 1000UL));

    std::string pads;
    for (int slot = 0; slot < kPadSlots; ++slot) {
        const long long seen = m_padConnected[slot];
        if (seen == 0) continue;
        const auto pct = [seen](long long n) {
            return std::to_string(n * 100 / seen) + "%";
        };
        if (!pads.empty()) pads += ", ";
        pads += "pad " + std::to_string(slot + 1) + " reported changes on " +
                pct(m_padChanged[slot]) + " of samples, real input on " +
                pct(m_padCounted[slot]);
    }
    if (pads.empty()) {
        out += "; no controller connected";
    } else {
        out += ", without controller input " +
               vlog::duration(static_cast<long long>(m_maxPadQuietMs / 1000UL)) +
               " (" + pads + ")";
    }
    out += "; idle counts after " + vlog::duration(idle_threshold_seconds());
    return out;
}

long long idle_threshold_seconds() {
    return static_cast<long long>(kIdleThresholdMs / 1000UL);
}

IdleTracker::~IdleTracker() {
    stop();
}

void IdleTracker::start() {
    if (m_thread.joinable()) return;
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        m_stopping  = false;
        m_stretches = {};
    }
    m_thread = std::thread([this]() { run(); });
}

long long IdleTracker::stop() {
    if (m_thread.joinable()) {
        {
            std::lock_guard<std::mutex> lock(m_mutex);
            m_stopping = true;
        }
        m_wake.notify_all();
        m_thread.join();
    }
    return idle_seconds();
}

long long IdleTracker::idle_seconds() const {
    std::lock_guard<std::mutex> lock(m_mutex);
    return m_stretches.seconds();
}

void IdleStretches::sample(unsigned long long nowMs, unsigned long long idleMs) {
    if (m_sampled) {
        // How far the start of the stretch moved: nothing (or a clock tick)
        // when it simply went on, and its whole length when input ended it.
        const unsigned long long wentOnMs = m_openMs + (nowMs - m_atMs);
        const unsigned long long endedMs  = wentOnMs > idleMs ? wentOnMs - idleMs : 0;
        if (endedMs >= kIdleThresholdMs)
            m_closed += static_cast<long long>(endedMs / 1000ULL);
    }
    m_sampled = true;
    m_atMs    = nowMs;
    m_openMs  = idleMs;
}

long long IdleStretches::seconds() const {
    return m_openMs < kIdleThresholdMs
               ? m_closed
               : m_closed + static_cast<long long>(m_openMs / 1000ULL);
}

void IdleTracker::run() {
#ifdef _WIN32
    GamepadWatcher pads;

    // Establish the pads' baseline before the first comparison, or the first
    // sample reports input that never happened.
    pads.sample();

    // When a pad last reported input -- or, until one does, when sampling
    // began, since no-input time from before the game came up is not this
    // session's to charge. On the tick count, like the system's own idle clock:
    // it runs on through a sleep.
    unsigned long long lastPadInput = GetTickCount64();

    // A pad sample can only say "input since the last sample", so it becomes
    // an idle figure of its own and the smaller of that and the system's wins.
    // Zeroing just the one sample is not enough: the next quiet interval would
    // hand back GetLastInputInfo's figure, which counts from the last keyboard
    // or mouse touch -- for a controller player, possibly the whole session --
    // and the following pad press would then charge all of it as idle.
    const auto take = [this, &pads, &lastPadInput]() -> unsigned long long {
        // Read outside the lock on purpose: XInputGetState on an empty slot
        // re-enumerates USB, and holding the mutex across that would stall
        // stop() behind it.
        const bool               padUsed  = pads.sample();
        const unsigned long      systemMs = system_idle_ms();
        const unsigned long long now      = GetTickCount64();
        if (padUsed) lastPadInput = now;
        const unsigned long sincePadMs = static_cast<unsigned long>(now - lastPadInput);

        std::lock_guard<std::mutex> guard(m_mutex);
        ++m_samples;
        m_maxSystemIdleMs = std::max(m_maxSystemIdleMs, systemMs);
        m_maxPadQuietMs   = std::max(m_maxPadQuietMs, sincePadMs);
        m_stretches.sample(now, std::min(systemMs, sincePadMs));
        return now;
    };

    // Waits, and says whether the session is over.
    const auto stopped_within = [this](int ms) {
        std::unique_lock<std::mutex> lock(m_mutex);
        return m_wake.wait_for(lock, std::chrono::milliseconds(ms),
                               [this] { return m_stopping; });
    };

    for (bool stopped = false; !stopped;) {
        const unsigned long long sampledAt = take();
        while (!stopped && pads.any_connected() &&
               GetTickCount64() - sampledAt < kSampleIntervalMs) {
            stopped = stopped_within(kPadPollMs);
            if (pads.poll()) lastPadInput = GetTickCount64();
        }
        if (!stopped && !pads.any_connected())
            stopped = stopped_within(kSampleIntervalMs);
    }

    // The game exited somewhere inside the last interval, so take a final
    // reading rather than trusting one that could be two seconds stale.
    take();

    std::lock_guard<std::mutex> guard(m_mutex);
    for (int slot = 0; slot < kPadSlots; ++slot) {
        m_padConnected[slot] = pads.connected[slot];
        m_padChanged[slot]   = pads.changed[slot];
        m_padCounted[slot]   = pads.counted[slot];
    }
#else
    // No input source to sample off Windows; the session simply reports no idle
    // rather than guessing at one.
    std::unique_lock<std::mutex> lock(m_mutex);
    m_wake.wait(lock, [this] { return m_stopping; });
#endif
}
