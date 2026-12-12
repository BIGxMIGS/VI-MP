// The game's pause menu (Escape) in a game with other players.
//
// What was seen (2026-12-12, Staging, our log and ViceHook.log): with the menu open our pass did not run for 4.7 s
// (no line at all, no other game script took over in ViceHook), then 321 packets came at once. Our pass runs inside
// a game script (ViceHook's tick, in the game script thread that calls PLAYER_PED_ID the most), and the pause stops
// game scripts with the world. So while one player looks at the menu, the others stand frozen in their game, and
// when the menu closes they jump to where they are now. GTA Online's menu does not pause the world; this game's
// single player one does.
//
// What this does, every pass (first thing in tickBody):
// - pause_keep_running=1 (default): SET_THIS_SCRIPT_CAN_BE_PAUSED(FALSE) in the game script thread our pass runs in,
//   again whenever ViceHook moves us to another one. That thread then runs under the menu, and our pass with it
//   (receiving, moving the copies). pause_keep_running=0 gives the thread its pause back (as before).
// - The pause told from the game's clock (pausecalc.h: GET_GAME_TIMER still while ours goes on). pause_world_runs=1
//   (default), once we are in a game with others and no loading screen is up: SET_GAME_PAUSED(FALSE) every pass
//   while the clock stands and 1 s after, so the world goes on under the menu as in GTA Online.
//   pause_world_runs=0: the world pauses under the menu (as before).
// Every native is looked up first and called under a guard; one that is missing or faults is not called again.
//
// The log ("pause:"): the thread set, each pause the game's clock showed (and whether SET_GAME_PAUSED(FALSE) got it
// going again), and each time our pass stopped with the game anyway ("our pass did not run for N ms"): then
// pause_keep_running did not keep us running.
#pragma once

namespace pausekeep {

constexpr uint64_t kCanBePaused = 0x860915E7CDEAC891ull;  // SET_THIS_SCRIPT_CAN_BE_PAUSED(BOOL)
constexpr uint64_t kSetGamePaused = 0xD74E21B50513F772ull;  // SET_GAME_PAUSED(BOOL)
constexpr uint64_t kThisThread = 0x9410969FAAADA3CBull;     // GET_ID_OF_THIS_THREAD()
constexpr uint64_t kGameTimer = 0x582C0998B0981713ull;      // GET_GAME_TIMER()

struct State {
    pausecalc::Watch watch;
    int thread = 0;  // the game script thread we set not to pause (0: none)
    bool keepBroken = false, unpauseBroken = false, timerBroken = false, checked = false;
    uint64_t holdUntil = 0;  // SET_GAME_PAUSED(FALSE) every pass until then
    int calls = 0;           // in this pause
    bool stuckSaid = false;
    int pauses = 0, slept = 0;
} g;

bool guardedSet(uint64_t hash, BOOL on) {
    __try {
        vh::invoke<void>(hash, on);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}
bool guardedInt(uint64_t hash, int& out) {
    __try {
        out = vh::invoke<int>(hash);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}

void keepRunning() {
    if (g.keepBroken) return;
    if (!g.checked) {
        g.checked = true;
        if (!nativeExists(kCanBePaused) || !nativeExists(kThisThread)) {
            g.keepBroken = true;
            logf("pause: SET_THIS_SCRIPT_CAN_BE_PAUSED or GET_ID_OF_THIS_THREAD is not in this game: our pass stops with "
                 "the game's pause");
            return;
        }
    }
    int th = 0;
    if (!guardedInt(kThisThread, th) || th <= 0) return;
    if (g_cfg.pauseKeepRunning && th != g.thread) {
        if (!guardedSet(kCanBePaused, FALSE)) {
            g.keepBroken = true;
            logf("pause: SET_THIS_SCRIPT_CAN_BE_PAUSED faulted (guarded): not called again; our pass stops with the "
                 "game's pause");
            return;
        }
        logf("pause: game script thread %d (the one our pass runs in) set not to pause with the game%s", th,
             g.thread ? " (ViceHook moved us from another one)" : "");
        g.thread = th;
    } else if (!g_cfg.pauseKeepRunning && g.thread && th == g.thread) {
        guardedSet(kCanBePaused, TRUE);
        logf("pause: pause_keep_running=0: game script thread %d pauses with the game again", th);
        g.thread = 0;
    }
}

void step(Ped me, uint64_t now) {
    keepRunning();
    if (g.timerBroken) return;
    int game = 0;
    if (!guardedInt(kGameTimer, game)) {
        g.timerBroken = true;
        logf("pause: GET_GAME_TIMER faulted (guarded): the pause is not watched");
        return;
    }
    switch (g.watch.feed(now, game)) {
    case pausecalc::STOPPED:
        ++g.pauses;
        g.calls = 0;
        g.stuckSaid = false;
        logf("pause: the game's clock stopped %llu ms ago (paused, %d so far) and our pass still runs; %s",
             (unsigned long long)(now - g.watch.pausedAt), g.pauses,
             !g_cfg.pauseWorldRuns ? "the world stays paused (pause_world_runs=0)"
             : g.unpauseBroken     ? "SET_GAME_PAUSED does not work here: the world stays paused"
                                   : "SET_GAME_PAUSED(FALSE) to keep the world going");
        break;
    case pausecalc::GOING:
        logf("pause: the game's clock going again after %llu ms (%d calls of SET_GAME_PAUSED(FALSE))",
             (unsigned long long)(now - g.watch.pausedAt), g.calls);
        break;
    case pausecalc::SLEPT:
        ++g.slept;
        logf("pause: our pass did not run for %llu ms and the game's clock moved %lld ms: the game paused us with it "
             "(%d so far; pause_keep_running %d, thread set %d)",
             (unsigned long long)g.watch.gapMs, (long long)g.watch.gameMs, g.slept, (int)g_cfg.pauseKeepRunning, g.thread);
        break;
    default:
        break;
    }
    if (g.watch.paused) g.holdUntil = now + 1000;
    // In a game with others, the world up: the menu does not stop it.
    bool inGame = g_myId >= 0 && me.valid() && !DLC::GET_IS_LOADING_SCREEN_ACTIVE();
    if (!g_cfg.pauseWorldRuns || g.unpauseBroken || !inGame || now >= g.holdUntil) return;
    if (!nativeExists(kSetGamePaused)) {
        g.unpauseBroken = true;
        logf("pause: SET_GAME_PAUSED is not in this game: the world stays paused under the menu");
        return;
    }
    if (!guardedSet(kSetGamePaused, FALSE)) {
        g.unpauseBroken = true;
        logf("pause: SET_GAME_PAUSED faulted (guarded): not called again; the world stays paused under the menu");
        return;
    }
    ++g.calls;
    if (g.watch.paused && !g.stuckSaid && now - g.watch.pausedAt > 3000) {
        g.stuckSaid = true;
        logf("pause: %d calls of SET_GAME_PAUSED(FALSE) and the game's clock still stands after 3 s: it does not "
             "unpause this game (pause_world_runs=0 stops trying)", g.calls);
    }
}

}  // namespace pausekeep
