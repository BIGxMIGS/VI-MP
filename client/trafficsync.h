// S13-S16: Shared traffic (driven cars + parked cars, separate quotas/rates, parked car matching on entry,
// and seamless handover when owner moves away).
// Behind traffic_sync=0, parked_sync=0, traffic_handover=0 in vimp.ini (all off by default).
// Included by vimp.cpp inside its anonymous namespace, after npcsync.h.
// Log: "traffic:" every 60 s with driven/parked/handover/matched counters.
#pragma once

namespace trafficsync {

constexpr uint8_t KIND_HELLO_TRAFFIC = 45, KIND_TRAFFIC_RELEASE = 46;
constexpr uint8_t NODE_TRAFFIC = 16;
constexpr uint8_t TRAFFIC_DRIVEN = 1, TRAFFIC_PARKED = 2;
constexpr uint16_t kLocalTrafficBase = 0x5000;

struct SharedVeh {
    Vehicle ref;
    uintptr_t ptr = 0;
    uint16_t net = 0;
    uint64_t model = 0;
    uint8_t kind = TRAFFIC_DRIVEN;  // 1 driven, 2 parked
    bool metaSent = false;
    uint64_t lastMove = 0, claimedAt = 0;
    double nextMove = 0;  // when its next pose goes (syncrates::due)
    uint16_t version = 0;
};

struct State {
    bool asked = false, active = false, handover = false, drivenOk = false, parkedOk = false;
    int maxDriven = 0, maxParked = 0;
    std::map<uint16_t, SharedVeh> mine;
    std::unordered_map<uintptr_t, uint16_t> byPtr;
    std::unordered_map<uint16_t, uint8_t> remoteKind;  // net -> TRAFFIC_DRIVEN / TRAFFIC_PARKED (from NODE_TRAFFIC)
    uint16_t nextLocal = 0;
    uint64_t scanAt = 0, sumAt = 0;
    uint32_t claimed = 0, released = 0, handoversIn = 0, matchedOnEntry = 0;
} g;

inline bool active() { return g.active; }
inline bool drivenActive() { return g.active && g.drivenOk; }
inline bool parkedActive() { return g.active && g.parkedOk; }
inline bool shares(uintptr_t p) { return g.byPtr.count(p) != 0; }
inline float radius() { return g_cfg.trafficRadius; }
inline bool full() {
    int driven = 0, parked = 0;
    for (const auto& [_, sv] : g.mine) ++(sv.kind == TRAFFIC_PARKED ? parked : driven);
    return (!g.drivenOk || driven >= g.maxDriven) && (!g.parkedOk || parked >= g.maxParked);
}

inline void reset() {
    g.asked = g.active = g.handover = g.drivenOk = g.parkedOk = false;
    g.mine.clear();
    g.byPtr.clear();
    g.remoteKind.clear();
}

inline void forget(uint16_t net) { g.remoteKind.erase(net); }

inline void onNode(uint16_t net, const std::vector<uint8_t>& d) {
    if (!d.empty() && (d[0] == TRAFFIC_DRIVEN || d[0] == TRAFFIC_PARKED)) g.remoteKind[net] = d[0];
}

inline void hello() {
    reset();
    if (g_cfg.trafficSync || g_cfg.parkedSync) {
        g.asked = true;
        sendBlob(KIND_HELLO_TRAFFIC, {});
    }
}

inline bool onBlob(uint8_t kind, const std::vector<uint8_t>& b) {
    if (kind != KIND_HELLO_TRAFFIC) return false;
    if (b.size() < 3) return true;
    g.maxDriven = std::min<int>(b[0], 48);
    g.maxParked = std::min<int>(b[1], 48);
    g.handover = (b[2] & 1) != 0;
    g.parkedOk = g.maxParked > 0 && (b[2] & 2) != 0;
    g.drivenOk = g.maxDriven > 0;
    g.active = g.asked && (g.drivenOk || g.parkedOk);
    if (g.active)
        logf("traffic: server shares traffic (up to %d driven, %d parked, handover %d)", g.maxDriven, g.maxParked, (int)g.handover);
    return true;
}

inline bool onEntity(uint16_t net, uint16_t local) {
    if (local < kLocalTrafficBase || local >= kLocalTrafficBase + 0x2000) return false;
    auto it = g.mine.find(local);
    if (it == g.mine.end()) {
        Item g_item;
        g_item.kind = ITEM_GONE;
        g_item.net = net;
        g_relSend.push(g_item);
        return true;
    }
    it->second.net = net;
    return true;
}

// S16: Server handed a traffic vehicle to us via KIND_OWNER, or took one of ours away.
inline bool onOwner(uint16_t net, uint16_t owner) {
    if (static_cast<int>(owner) == g_myId) {
        if (!g.handover) return false;
        auto rk = g.remoteKind.find(net);
        if (rk == g.remoteKind.end()) return false;  // not a traffic/parked entity (e.g. a player vehicle)
        auto it = g_remotes.find(net);
        if (it == g_remotes.end() || it->second.kind != ENTITY_VEHICLE || !it->second.spawned || !ENTITY::DOES_ENTITY_EXIST(it->second.ped))
            return false;
        // If our local player is sitting in this car (e.g. entered a parked car), let normal onOwner promote it to g_myVehicles.
        Ped me = PLAYER::PLAYER_PED_ID();
        if (me.valid() && PED::IS_PED_IN_VEHICLE(me, it->second.ped, FALSE, FALSE, FALSE)) return false;
        uintptr_t ptr = resolveEntity(&it->second.ped);
        if (!ptr || g.byPtr.count(ptr)) return true;
        uint16_t local = static_cast<uint16_t>(kLocalTrafficBase + g.nextLocal);
        g.nextLocal = static_cast<uint16_t>((g.nextLocal + 1) % 0x1FFF);
        SharedVeh& sv = g.mine[local];
        sv.ref = it->second.ped;
        sv.ptr = ptr;
        sv.net = net;
        sv.model = it->second.model;
        sv.kind = rk->second;
        sv.metaSent = true;
        sv.claimedAt = nowMs();
        ENTITY::SET_ENTITY_INVINCIBLE(sv.ref, FALSE);
        ENTITY::SET_ENTITY_COLLISION(sv.ref, TRUE, TRUE, FALSE);
        g.byPtr[ptr] = local;
        g_remotes.erase(it);  // prevent trySpawn from creating a duplicate copy
        ++g.handoversIn;
        return true;
    }
    for (auto it = g.mine.begin(); it != g.mine.end(); ++it) {
        if (it->second.net == net) {
            if (ENTITY::DOES_ENTITY_EXIST(it->second.ref)) {
                uint64_t now = nowMs();
                Remote& rm = g_remotes[net];
                rm.kind = ENTITY_VEHICLE;
                rm.owner = owner;
                rm.ped = it->second.ref;
                rm.spawned = true;
                rm.model = rm.spawnedModel = it->second.model;
                rm.haveInfo = true;
                rm.left = false;
                rm.firstSeen = rm.lastSeen = now;
                rm.carPlaced = true;
                rm.carPrevT = 0;
                rm.carBoat = -1;
                rm.carAirSince = 0;
            }
            g.byPtr.erase(it->second.ptr);
            g.mine.erase(it);
            return true;
        }
    }
    return false;
}

inline bool guardedIsMissionVeh(Entity ref, bool& out) {
    __try {
        out = vh::invoke<BOOL>(0xB24B442EEC7E6F09ull, ref) != 0;
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}

// S15: Match a local ambient parked car the player is entering against a known remote parked vehicle (same model within 4 m).
// Replaces any unentered duplicate remote copy with `v` so subsequent frames recognize `rm.ped == v` and handover promotes `v`.
// Only a car shared as parked (NODE_TRAFFIC) that no player sits in: another player's car of the same model close by
// (two cars that crash, a derby where everyone has the same one) is theirs, and taking it wrecks it for them.
// The caller never passes a vehicle of our own (g_myVehicles).
inline bool remoteHasPlayer(uint16_t net) {
    for (const auto& [_, p] : g_remotes)
        if (p.kind == ENTITY_PLAYER && p.vehNet == net) return true;
    return false;
}

inline uint16_t matchParkedOnEntry(Vehicle v) {
    if (!parkedActive() || !ENTITY::DOES_ENTITY_EXIST(v)) return 0;
    uint64_t mod = modelOf(v);
    Vector3 at = ENTITY::GET_ENTITY_COORDS(v, FALSE);
    const float r2 = 4.0f * 4.0f;
    for (auto& [net, rm] : g_remotes) {
        if (rm.kind != ENTITY_VEHICLE || rm.model != mod || rm.samples.empty()) continue;
        auto kind = g.remoteKind.find(net);
        if (kind == g.remoteKind.end() || kind->second != TRAFFIC_PARKED || remoteHasPlayer(net)) continue;
        const Pose& p = rm.samples.back().second;
        float dx = p.pos[0] - at.x, dy = p.pos[1] - at.y, dz = p.pos[2] - at.z;
        if (dx * dx + dy * dy + dz * dz <= r2) {
            if (rm.spawned && rm.ped != v) deletePed(rm);
            rm.ped = v;
            rm.spawned = true;
            rm.spawnedModel = mod;
            rm.haveInfo = true;
            rm.carPlaced = true;
            ++g.matchedOnEntry;
            return net;
        }
    }
    return 0;
}

inline void step(Ped me, uint64_t now) {
    if (!g.active || g_myId < 0 || !me.valid()) return;
    if (now - g.sumAt >= 60000) {
        int driven = 0, parked = 0;
        for (auto& [_, sv] : g.mine) ++(sv.kind == TRAFFIC_PARKED ? parked : driven);
        if (g.sumAt && (driven || parked || g.claimed || g.released || g.handoversIn || g.matchedOnEntry))
            logf("traffic: sharing %d driven, %d parked (claimed %u, released %u, handoverIn %u, matched %u)",
                 driven, parked, g.claimed, g.released, g.handoversIn, g.matchedOnEntry);
        g.sumAt = now;
    }
    if (population::g.posAt < 0) return;
    Vector3 at = ENTITY::GET_ENTITY_COORDS(me, FALSE);
    if (now - g.scanAt >= 500) {
        g.scanAt = now;
        const float out2 = (g_cfg.trafficRadius + 25.f) * (g_cfg.trafficRadius + 25.f);
        for (auto it = g.mine.begin(); it != g.mine.end();) {
            auto& sv = it->second;
            float x = 0, y = 0, z = 0;
            bool same = resolveEntity(&sv.ref) == sv.ptr && ENTITY::DOES_ENTITY_EXIST(sv.ref);
            bool inReach = same && population::entityPos(sv.ptr, x, y, z) &&
                           (x - at.x) * (x - at.x) + (y - at.y) * (y - at.y) + (z - at.z) * (z - at.z) <= out2;
            bool unanswered = !sv.net && now - sv.claimedAt > 10000;
            if (!same || !inReach || unanswered) {
                if (sv.net) {
                    if (same && !inReach && g.handover) {
                        std::vector<uint8_t> b(2);
                        std::memcpy(b.data(), &sv.net, 2);
                        sendBlob(KIND_TRAFFIC_RELEASE, b);
                    } else {
                        Item gi;
                        gi.kind = ITEM_GONE;
                        gi.net = sv.net;
                        g_relSend.push(gi);
                    }
                    ++g.released;
                }
                g.byPtr.erase(sv.ptr);
                it = g.mine.erase(it);
            } else {
                ++it;
            }
        }
        int driven = 0, parked = 0;
        for (auto& [_, sv] : g.mine) ++(sv.kind == TRAFFIC_PARKED ? parked : driven);
        std::unordered_set<uintptr_t> skip;
        for (auto& [_, mv] : g_myVehicles)
            if (ENTITY::DOES_ENTITY_EXIST(mv.veh))
                if (uintptr_t p = resolveEntity(&mv.veh)) skip.insert(p);
        for (auto& [_, rm] : g_remotes)
            if (rm.kind == ENTITY_VEHICLE && rm.spawned && ENTITY::DOES_ENTITY_EXIST(rm.ped))
                if (uintptr_t p = resolveEntity(&rm.ped)) skip.insert(p);
        if (PED::IS_PED_IN_ANY_VEHICLE(me, FALSE, FALSE, FALSE)) {
            Entity v = vh::invoke<Entity>(0xE5D157829F6B52FEull, me, FALSE);  // GET_VEHICLE_PED_IS_USING
            if (v.valid())
                if (uintptr_t p = resolveEntity(&v)) skip.insert(p);
        }
        const float r2 = g_cfg.trafficRadius * g_cfg.trafficRadius;
        for (uintptr_t ptr : poolEntries(2, 2048)) {
            if (skip.count(ptr) || g.byPtr.count(ptr)) continue;
            float x = 0, y = 0, z = 0;
            if (!population::entityPos(ptr, x, y, z)) continue;
            float d2 = (x - at.x) * (x - at.x) + (y - at.y) * (y - at.y) + (z - at.z) * (z - at.z);
            if (d2 > r2) continue;
            Entity ref;
            if (!clearworld::refOf(ptr, ref) || !ENTITY::DOES_ENTITY_EXIST(ref)) continue;
            bool isMission = false;
            if (!guardedIsMissionVeh(ref, isMission) || isMission) continue;
            Entity driver = pedInSeat(ref, -1);
            bool hasDriver = driver.valid() && ENTITY::DOES_ENTITY_EXIST(driver);
            uint8_t k = hasDriver ? TRAFFIC_DRIVEN : TRAFFIC_PARKED;
            if (k == TRAFFIC_DRIVEN && (!g.drivenOk || driven >= g.maxDriven)) continue;
            if (k == TRAFFIC_PARKED && (!g.parkedOk || parked >= g.maxParked)) continue;
            uint16_t local = static_cast<uint16_t>(kLocalTrafficBase + g.nextLocal);
            g.nextLocal = static_cast<uint16_t>((g.nextLocal + 1) % 0x1FFF);
            SharedVeh& sv = g.mine[local];
            sv.ref = ref;
            sv.ptr = ptr;
            sv.model = modelOf(ref);
            sv.kind = k;
            sv.claimedAt = now;
            g.byPtr[ptr] = local;
            ++g.claimed;
            if (k == TRAFFIC_DRIVEN) ++driven; else ++parked;
            Item c;
            c.kind = ITEM_CLAIM;
            c.local = local;
            c.entityKind = ENTITY_VEHICLE;
            g_relSend.push(c);
        }
    }
    // Emit poses (driven at 10 Hz or the server's vimp_traffic_hz, parked at 1 Hz).
    for (auto& [local, sv] : g.mine) {
        if (!sv.net || !ENTITY::DOES_ENTITY_EXIST(sv.ref)) continue;
        double every = sv.kind == TRAFFIC_PARKED ? 1000.0 : g_rates.everyMs(syncrates::kTraffic);
        if (!syncrates::due(sv.nextMove, now, every)) continue;
        sv.lastMove = now;
        if (!sv.metaSent) {
            Item app;
            app.kind = ITEM_NODE;
            app.net = sv.net;
            app.node = NODE_APPEARANCE;
            app.version = ++sv.version;
            app.data.assign(16, 0);
            std::memcpy(app.data.data(), &sv.model, 8);
            g_relSend.push(app);
            Item tm;
            tm.kind = ITEM_NODE;
            tm.net = sv.net;
            tm.node = NODE_TRAFFIC;
            tm.version = ++sv.version;
            tm.data = {sv.kind, 0, 0};
            g_relSend.push(tm);
            sv.metaSent = true;
        }
        Vector3 c = ENTITY::GET_ENTITY_COORDS(sv.ref, FALSE);
        Pose p;
        p.pos[0] = c.x; p.pos[1] = c.y; p.pos[2] = c.z;
        p.heading = ENTITY::GET_ENTITY_HEADING(sv.ref);
        p.flags = 1 << 5;
        Writer w(MOVE);
        w.put<uint16_t>(sv.net);
        w.put<uint32_t>(++g_seq);
        w.put<uint32_t>(sharedNow(now));
        w.pose(p);
        sendMsg(w);
    }
}

}  // namespace trafficsync
