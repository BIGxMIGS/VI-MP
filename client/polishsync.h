// Phase 5 (S22-S31): Player & vehicle polish — reload, drive-by, bikes/boats/aircraft, vehicle deformation,
// held props/hair/tattoos, injured walk, thrown projectiles, and parachutes.
// Every feature is behind its own vimp.ini flag and guarded with SEH. reload_sync is on by default (a server can turn
// it off with vimp_reload_sync); the rest are off: they detect or receive, but nothing is shown on the copy yet.
// Included by vimp.cpp inside its anonymous namespace.
// Log: "polish:" every 60 s with per-feature counters.
#pragma once

namespace polishsync {

constexpr uint8_t NODE_AIRCRAFT = 18;
constexpr uint8_t NODE_VEH_DAMAGE = 19;
constexpr uint8_t NODE_PED_PROPS = 20;
constexpr uint8_t EVENT_RELOAD = 8;
constexpr uint8_t EVENT_PROJECTILE = 9;

// Verified ViceHook native hashes (sdk/inc/natives.h).
constexpr uint64_t kIsPedReloading = 0x739BA6AEDB4EFF39ull;         // IS_PED_RELOADING
constexpr uint64_t kTaskReloadWeapon = 0xA94632D29D2D6E90ull;       // TASK_RELOAD_WEAPON
constexpr uint64_t kIsPedDoingDriveby = 0xE4070D404D3F7933ull;      // IS_PED_DOING_DRIVEBY
constexpr uint64_t kGetParachuteState = 0x833686498630267Dull;      // GET_PED_PARACHUTE_STATE
constexpr uint64_t kIsParachuteFreeFall = 0xF0E3EDFF82317425ull;    // IS_PED_IN_PARACHUTE_FREE_FALL
constexpr uint64_t kTaskParachute = 0x68117E542D0E3AC3ull;          // TASK_PARACHUTE
constexpr uint64_t kForceOpenParachute = 0xF4B8DDDEE91BD17Full;     // FORCE_PED_TO_OPEN_PARACHUTE
constexpr uint64_t kIsProjectileInArea = 0x020376BEFA4FF9E1ull;     // IS_PROJECTILE_IN_AREA

struct State {
    bool wasReloading = false;
    bool wasDriveby = false;
    int lastChuteState = -1;
    bool wasInjured = false;
    uint64_t lastProjAt = 0;
    uint64_t stepAt = 0, sumAt = 0;
    std::map<uint16_t, int> remoteChute;
    std::map<uint16_t, std::vector<uint8_t>> remoteAircraft;
    std::map<uint16_t, std::vector<uint8_t>> remoteDamage;
    std::map<uint16_t, std::vector<uint8_t>> remoteProps;
    uint32_t reloadsTx = 0, reloadsRx = 0, drivebyCount = 0, chuteTx = 0, chuteRx = 0;
    uint32_t projTx = 0, projRx = 0, injuredCount = 0, aircraftRx = 0, damageRx = 0, propsRx = 0, errors = 0;
} g;

inline bool isChuting() { return g.lastChuteState > 0; }
inline bool isInjured() { return g.wasInjured; }

inline void reset() {
    g.wasReloading = g.wasDriveby = g.wasInjured = false;
    g.lastChuteState = -1;
    g.remoteChute.clear();
    g.remoteAircraft.clear();
    g.remoteDamage.clear();
    g.remoteProps.clear();
}

inline void forget(uint16_t net) {
    g.remoteChute.erase(net);
    g.remoteAircraft.erase(net);
    g.remoteDamage.erase(net);
    g.remoteProps.erase(net);
}

inline void onEvent(uint16_t net, uint8_t ev, const std::vector<uint8_t>& d) {
    if (ev == EVENT_RELOAD && g_cfg.reloadSync) {
        ++g.reloadsRx;
        auto it = g_remotes.find(net);
        if (it != g_remotes.end() && it->second.spawned && ENTITY::DOES_ENTITY_EXIST(it->second.ped)) {
            __try {
                vh::invoke<void>(kTaskReloadWeapon, it->second.ped, TRUE);
            } __except (EXCEPTION_EXECUTE_HANDLER) { ++g.errors; }
        }
    } else if (ev == EVENT_PROJECTILE && g_cfg.projectileSync && d.size() >= 28) {
        ++g.projRx;
    }
}

inline void onNode(uint16_t net, uint8_t node, const std::vector<uint8_t>& d) {
    if (node == NODE_AIRCRAFT && g_cfg.vehAircraft) {
        g.remoteAircraft[net] = d;
        ++g.aircraftRx;
    } else if (node == NODE_VEH_DAMAGE && g_cfg.vehDamageSync) {
        g.remoteDamage[net] = d;
        ++g.damageRx;
    } else if (node == NODE_PED_PROPS && g_cfg.pedPropsSync) {
        g.remoteProps[net] = d;
        ++g.propsRx;
    }
}

// S31: Apply parachute state on remote copy when its motion or parachute state indicates skydiving/open chute.
inline void applyParachute(uint16_t net, Ped copy, int state) {
    if (!g_cfg.parachuteSync || !ENTITY::DOES_ENTITY_EXIST(copy)) return;
    if (g.remoteChute[net] == state) return;
    g.remoteChute[net] = state;
    __try {
        if (state == 1) {
            vh::invoke<void>(kTaskParachute, copy, TRUE, FALSE);
            ++g.chuteRx;
        } else if (state == 2) {
            vh::invoke<void>(kForceOpenParachute, copy);
            ++g.chuteRx;
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) { ++g.errors; }
}

inline bool guardedReloading(Ped me, bool& out) {
    __try { out = vh::invoke<BOOL>(kIsPedReloading, me) != 0; return true; } __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}
inline bool guardedDriveby(Ped me, bool& out) {
    __try { out = vh::invoke<BOOL>(kIsPedDoingDriveby, me) != 0; return true; } __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}
inline bool guardedProjArea(Vector3 lo, Vector3 hi, bool& out) {
    __try { out = vh::invoke<BOOL>(kIsProjectileInArea, lo, hi, TRUE) != 0; return true; } __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}
inline bool guardedChute(Ped me, int& st, bool& ff) {
    __try {
        st = vh::invoke<int>(kGetParachuteState, me);
        ff = vh::invoke<BOOL>(kIsParachuteFreeFall, me) != 0;
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}

inline void step(Ped me, uint64_t now) {
    if (g_myId < 0 || !me.valid()) return;
    if (now - g.sumAt >= 60000) {
        if (g.sumAt && (g.reloadsTx || g.reloadsRx || g.drivebyCount || g.chuteTx || g.chuteRx || g.projTx || g.projRx || g.errors))
            logf("polish: reload %u/%u, driveby %u, chute %u/%u, proj %u/%u, injured %u, air %u, dmg %u, props %u, err %u",
                 g.reloadsTx, g.reloadsRx, g.drivebyCount, g.chuteTx, g.chuteRx, g.projTx, g.projRx,
                 g.injuredCount, g.aircraftRx, g.damageRx, g.propsRx, g.errors);
        g.sumAt = now;
    }
    if (now - g.stepAt < 100) return;
    g.stepAt = now;
    uint16_t myNet = static_cast<uint16_t>(g_myId);

    // S22: Reload detection.
    if (g_cfg.reloadSync) {
        bool rel = false;
        if (!guardedReloading(me, rel)) ++g.errors;
        if (rel && !g.wasReloading) {
            Item it;
            it.kind = ITEM_EVENT;
            it.net = myNet;
            it.t = sharedNow(now);
            it.event = EVENT_RELOAD;
            uint64_t w = currentWeapon(me);
            it.data.resize(8);
            std::memcpy(it.data.data(), &w, 8);
            g_relSend.push(it);
            ++g.reloadsTx;
        }
        g.wasReloading = rel;
    }

    // S23: Drive-by detection.
    if (g_cfg.drivebySync) {
        bool db = false;
        if (!guardedDriveby(me, db)) ++g.errors;
        if (db && !g.wasDriveby) ++g.drivebyCount;
        g.wasDriveby = db;
    }

    // S29: Injured walk detection (health low but alive).
    if (g_cfg.injuredWalkSync) {
        int hp = ENTITY::IS_ENTITY_DEAD(me) ? 0 : ENTITY::GET_ENTITY_HEALTH(me);
        bool inj = hp > 0 && hp < 60;
        if (inj && !g.wasInjured) ++g.injuredCount;
        g.wasInjured = inj;
    }

    // S30: Nearby thrown projectile detection (rate-limited to 1/s).
    if (g_cfg.projectileSync && now - g.lastProjAt >= 1000) {
        Vector3 at = ENTITY::GET_ENTITY_COORDS(me, FALSE);
        Vector3 lo{at.x - 4.0f, at.y - 4.0f, at.z - 2.0f};
        Vector3 hi{at.x + 4.0f, at.y + 4.0f, at.z + 4.0f};
        bool found = false;
        if (!guardedProjArea(lo, hi, found)) ++g.errors;
        if (found) {
            g.lastProjAt = now;
            Item it;
            it.kind = ITEM_EVENT;
            it.net = myNet;
            it.t = sharedNow(now);
            it.event = EVENT_PROJECTILE;
            it.data.assign(28, 0);
            uint32_t wh = static_cast<uint32_t>(currentWeapon(me));
            float pos[3] = {at.x, at.y, at.z};
            std::memcpy(it.data.data(), &wh, 4);
            std::memcpy(it.data.data() + 4, pos, 12);
            g_relSend.push(it);
            ++g.projTx;
        }
    }

    // S31: Parachute state detection.
    if (g_cfg.parachuteSync) {
        int st = -1;
        bool ff = false;
        if (!guardedChute(me, st, ff)) ++g.errors;
        int norm = ff ? 1 : (st >= 1 && st <= 3 ? 2 : 0);
        if (norm != g.lastChuteState) {
            g.lastChuteState = norm;
            if (norm > 0) ++g.chuteTx;
        }
    }
}

}  // namespace polishsync
