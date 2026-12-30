#pragma once

// Measures how much of a play session the player was actually there for.
//
// Playtime used to be pure wall clock: monitor_steam_session() watched the
// process come and go, and every second in between counted. A game left on a
// pause menu overnight was indistinguishable from one being played.
//
// This samples user input for the life of a session on its own thread, so it
// works for both launch paths -- the Steam one polls a registry flag, the local
// one blocks inside WaitForSingleObject, and neither has a spare loop to hang
// sampling off.
//
// Deliberately Qt-free: VORTEX_ENGINE_SOURCES is shared with VortexCLI, which
// builds with AUTOMOC off and does not link Qt, so this cannot be a QTimer.

#include <atomic>
#include <condition_variable>
#include <mutex>
#include <string>
#include <thread>

// Adds up the stretches without input that crossed the threshold, grace period
// included, from readings of how long there has been none.
//
// A stretch is measured from where it began to the input that ended it, not
// taken from the last reading before that input. The two differ by one sample
// interval, except across a sleep: nothing is sampled while the PC is
// suspended, and waking it with a key or the mouse resets the system's idle
// clock, so the last reading there is from before the whole sleep.
class IdleStretches {
public:
    // At nowMs, the last input was idleMs ago. nowMs has to come off a clock
    // that runs on through a sleep.
    void sample(unsigned long long nowMs, unsigned long long idleMs);

    // Every stretch so far, one still open included.
    long long seconds() const;

private:
    bool               m_sampled = false;
    unsigned long long m_atMs    = 0;   // the last sample
    unsigned long long m_openMs  = 0;   // no input for this long at m_atMs
    long long          m_closed  = 0;   // seconds in stretches that have ended
};

class IdleTracker {
public:
    IdleTracker() = default;
    ~IdleTracker();

    IdleTracker(const IdleTracker&)            = delete;
    IdleTracker& operator=(const IdleTracker&) = delete;

    // Begins sampling. Call once the game is actually up -- time spent waiting
    // for it to start is not part of the session and must not be charged as
    // idle.
    void start();

    // Stops sampling, joins the thread and returns the total idle seconds.
    // Safe to call when start() never ran, or twice; returns the same figure.
    long long stop();

    // Idle so far, a stretch still open included, without stopping: what a
    // checkpoint saves in case this process never gets to call stop().
    long long idle_seconds() const;

    // One line saying why the session came out with the idle it did, for the
    // log, read after stop(): the longest stretch without keyboard or mouse,
    // the longest without controller input, and per connected pad how often it
    // reported a change against how often that change was real input.
    //
    // Idle is the shorter of those two stretches, so a figure of 0 over a long
    // session has exactly two explanations, and this tells them apart. Without
    // it, an 11-hour session with no idle left nothing to go on.
    std::string summary() const;

    static constexpr int kPadSlots = 4;

private:
    void run();

    std::thread             m_thread;
    mutable std::mutex      m_mutex;
    std::condition_variable m_wake;
    bool                    m_stopping = false;
    IdleStretches           m_stretches;

    // Diagnostics only; nothing here feeds the idle figure.
    long long     m_samples          = 0;
    unsigned long m_maxSystemIdleMs  = 0;
    unsigned long m_maxPadQuietMs    = 0;
    long long     m_padConnected[kPadSlots] = {};
    long long     m_padChanged[kPadSlots]   = {};
    long long     m_padCounted[kPadSlots]   = {};
};

// How long the player must go without touching anything before that stretch
// counts as idle. Five minutes is a grace period, not a guess: cutscenes,
// reading a quest log and a slow turn in a turn-based game all routinely pass a
// minute with no input, and charging those as idle would make the figure
// meaningless for whole genres.
long long idle_threshold_seconds();
