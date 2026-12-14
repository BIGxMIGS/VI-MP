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
    uint16_t version = 0;
};

struct State {
    bool asked = false, active = false, handover = false, parkedOk = false;
    int maxDriven = 0, maxParked = 0;
    std::map<uint16_t, SharedVeh> mine;
    std::unordered_map<uintptr_t, uint16_t> byPtr;
    uint16_t nextLocal = 0;
    uint64_t scanAt = 0, sumAt = 0;
    uint32_t claimed = 0, released = 0, handoversIn = 0, matchedOnEntry = 0;
} g;

inline void reset() {
    g.asked = g.active = g.handover = g.parkedOk = false;
    g.mine.clear();
    g.byPtr.clear();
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
    g.maxDriven = std::min<int>(b[0], g_cfg.trafficMax);
    g.maxParked = std::min<int>(b[1], g_cfg.parkedMax);
    g.handover = (b[2] & 1) != 0;
    g.parkedOk = (b[2] & 2) != 0;
    g.active = g.asked && (g.maxDriven > 0 || g.maxParked > 0);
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

// S16: Server handed a traffic vehicle to us via KIND_OWNER.
inline bool onOwner(uint16_t net, uint16_t owner) {
    if (!g_cfg.trafficHandover || !g.handover) return false;
    if (static_cast<int>(owner) == g_myId) {
        auto it = g_remotes.find(net);
        if (it == g_remotes.end() || it->second.kind != ENTITY_VEHICLE || !it->second.spawned || !ENTITY::DOES_ENTITY_EXIST(it->second.ped))
            return false;
        uintptr_t ptr = resolveEntity(&it->second.ped);
        if (!ptr || g.byPtr.count(ptr)) return true;
        uint16_t local = static_cast<uint16_t>(kLocalTrafficBase + g.nextLocal);
        g.nextLocal = static_cast<uint16_t>((g.nextLocal + 1) % 0x1FFF);
        SharedVeh& sv = g.mine[local];
        sv.ref = it->second.ped;
        sv.ptr = ptr;
        sv.net = net;
        sv.model = it->second.model;
        sv.metaSent = true;
        sv.claimedAt = nowMs();
        g.byPtr[ptr] = local;
        it->second.spawned = false;
        it->second.ped = Entity{};
        ++g.handoversIn;
        return true;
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
inline uint16_t matchParkedOnEntry(Vehicle v) {
    if (!g_cfg.parkedSync || !ENTITY::DOES_ENTITY_EXIST(v)) return 0;
    uint64_t mod = modelOf(v);
    Vector3 at = ENTITY::GET_ENTITY_COORDS(v, FALSE);
    const float r2 = 4.0f * 4.0f;
    for (auto& [net, rm] : g_remotes) {
        if (rm.kind != ENTITY_VEHICLE || rm.model != mod || rm.samples.empty()) continue;
        const Pose& p = rm.samples.back().second;
        float dx = p.pos[0] - at.x, dy = p.pos[1] - at.y, dz = p.pos[2] - at.z;
        if (dx * dx + dy * dy + dz * dz <= r2) {
            ++g.matchedOnEntry;
            return net;
        }
    }
    return 0;
}

inline void step(Ped me, uint64_t now) {
    if (!g.active || (!g_cfg.trafficSync && !g_cfg.parkedSync) || g_myId < 0 || !me.valid()) return;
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
                    if (same && !inReach && g.handover && g_cfg.trafficHandover) {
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
        const float r2 = g_cfg.trafficRadius * g_cfg.trafficRadius;
        for (uintptr_t ptr : poolEntries(1, 2048)) {
            if (g.byPtr.count(ptr)) continue;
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
            if (k == TRAFFIC_DRIVEN && (!g_cfg.trafficSync || driven >= g.maxDriven)) continue;
            if (k == TRAFFIC_PARKED && (!g_cfg.parkedSync || !g.parkedOk || parked >= g.maxParked)) continue;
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
    // Emit poses (driven at ~10 Hz, parked at ~1 Hz).
    for (auto& [local, sv] : g.mine) {
        if (!sv.net || !ENTITY::DOES_ENTITY_EXIST(sv.ref)) continue;
        uint64_t every = sv.kind == TRAFFIC_PARKED ? 1000 : 100;
        if (now - sv.lastMove < every) continue;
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
