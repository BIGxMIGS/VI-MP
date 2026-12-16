// S5: Pedestrian activity sync (scenarios, phone use, conversations) via NODE_ACTIVITY (14).
// ped_activity_sync (on by default; 0 in vimp.ini or vimp_ped_activity_sync off turns it off).
// Ours: while our ped is in a scenario a resource started on it (scripts::lastScenarioAsk: this build has no native
// that names the scenario a ped is in), its hash goes in the node; a scenario the game started itself (a bench it
// offered) goes as kind 1 with hash 0, which a receiver leaves alone. Theirs: the copy plays it as a stance
// (animsync.h stanceRemote, stance 5), held while its player stays in it.
// Included by vimp.cpp inside its anonymous namespace.
// Log: "activity:" every 60 s with sent/applied/errors counters.
#pragma once

namespace pedactivity {

constexpr uint8_t NODE_ACTIVITY = 14;
constexpr uint8_t ACT_NONE = 0, ACT_SCENARIO = 1, ACT_PHONE = 2, ACT_CONVERSE = 3;
constexpr uint64_t kIsUsingAnyScenario = 0x7F07AEBCA854B5CFull;      // IS_PED_USING_ANY_SCENARIO
constexpr uint64_t kTaskStartScenarioHash = 0xEDD6EAB0ADB4ABC9ull;   // TASK_START_SCENARIO_IN_PLACE_HASH

struct Rec {
    uint8_t kind = 0;
    uint32_t scenario = 0;
    uint16_t target = 0;
    uint8_t flags = 0;
    bool operator==(const Rec& o) const {
        return kind == o.kind && scenario == o.scenario && target == o.target && flags == o.flags;
    }
    bool operator!=(const Rec& o) const { return !(*this == o); }
};

struct State {
    bool broken = false;
    std::map<uint16_t, Rec> sent;
    std::map<uint16_t, Rec> want;
    std::map<uint16_t, Rec> applied;
    uint64_t stepAt = 0, sumAt = 0;
    uint32_t askSeen = 0;       // scripts::lastScenarioAsk().seq last looked at
    uint32_t askedHash = 0;     // the scenario a resource asked of our ped
    uint64_t askedAt = 0;
    uint32_t txCount = 0, rxCount = 0, applyCount = 0, errCount = 0;
} g;

inline void reset() {
    g.sent.clear();
    g.want.clear();
    g.applied.clear();
}

inline void forget(uint16_t net) {
    g.sent.erase(net);
    g.want.erase(net);
    g.applied.erase(net);
}

inline std::vector<uint8_t> encode(const Rec& r) {
    std::vector<uint8_t> d(8, 0);
    d[0] = r.kind;
    std::memcpy(d.data() + 1, &r.scenario, 4);
    std::memcpy(d.data() + 5, &r.target, 2);
    d[7] = r.flags;
    return d;
}

inline bool decode(const std::vector<uint8_t>& d, Rec& r) {
    if (d.size() < 8) return false;
    r.kind = d[0];
    std::memcpy(&r.scenario, d.data() + 1, 4);
    std::memcpy(&r.target, d.data() + 5, 2);
    r.flags = d[7];
    return true;
}

inline void onNode(uint16_t net, const std::vector<uint8_t>& d) {
    Rec r;
    if (!decode(d, r)) return;
    g.want[net] = r;
    ++g.rxCount;
}

inline bool isUsingScenario(Ped ped, bool& usingIt) {
    __try {
        usingIt = vh::invoke<BOOL>(kIsUsingAnyScenario, ped, TRUE) != 0;
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}

inline bool startScenario(Ped ped, uint32_t hash) {
    __try {
        if (hash) {
            vh::invoke<void>(kTaskStartScenarioHash, ped, hash, -1, TRUE, 0u, 0.0f, FALSE);
        }
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}

// The scenario a copy should play: the one its player's last ACTIVITY node names (0: none, or one we cannot play).
inline uint32_t scenarioFor(uint16_t net) {
    if (g.broken) return 0;
    auto it = g.want.find(net);
    return it != g.want.end() && it->second.kind == ACT_SCENARIO ? it->second.scenario : 0;
}

// Plays it on a copy (the stance's start). A fault turns this off for the session.
inline bool start(Ped copy, uint32_t hash) {
    if (startScenario(copy, hash)) {
        ++g.applyCount;
        return true;
    }
    g.broken = true;
    ++g.errCount;
    logf("activity: off: TASK_START_SCENARIO_IN_PLACE_HASH failed (guarded)");
    return false;
}

inline void step(Ped me, uint64_t now) {
    if (!g_cfg.pedActivitySync || g.broken || g_myId < 0) return;
    if (now - g.sumAt >= 60000) {
        if (g.sumAt && (g.txCount || g.rxCount || g.applyCount || g.errCount))
            logf("activity: sent %u, recv %u, applied %u, err %u", g.txCount, g.rxCount, g.applyCount, g.errCount);
        g.sumAt = now;
    }
    if (now - g.stepAt < 500) return;
    g.stepAt = now;
    // Check local player activity.
    bool usingScen = false;
    if (!isUsingScenario(me, usingScen)) {
        g.broken = true;
        ++g.errCount;
        logf("activity: off: IS_PED_USING_ANY_SCENARIO failed (guarded)");
        return;
    }
    // A resource asking our ped for a scenario: kept while we are in one (or for 3 s, until the game starts it).
    scripts::ScenarioAsk ask = scripts::lastScenarioAsk();
    if (ask.seq != g.askSeen) {
        g.askSeen = ask.seq;
        if (ask.ped == me) {
            g.askedHash = ask.hash;
            g.askedAt = now;
        }
    }
    if (!usingScen && g.askedHash && now - g.askedAt > 3000) g.askedHash = 0;
    Rec mine;
    if (usingScen) {
        mine.kind = ACT_SCENARIO;
        mine.scenario = g.askedHash;
    }
    uint16_t myNet = static_cast<uint16_t>(g_myId);
    if (g.sent[myNet] != mine) {
        g.sent[myNet] = mine;
        pushNode(myNet, NODE_ACTIVITY, encode(mine));
        ++g.txCount;
        if (mine.scenario) logf("activity: ours: scenario 0x%08X", mine.scenario);
    }
}

}  // namespace pedactivity
