// People of the game's own (NPCs) shared between players: what the people near me do, everyone near me sees.
//
// Each game makes its own people around its player, so before this every player saw others (or, with players_only,
// nobody but each player's leftovers: 22 to 39 people within 150 m on 2026-12-12) and no two saw the same. FiveM
// (OneSync) does it with GTA Online's own network objects, which this game does not give us; the idea is the same:
// - Whose game makes a person drives it: it CLAIMs an ENTITY_PED entity for it, sends its model (APPEARANCE), its
//   pose (MOVE, npc_rate a second) and its death (HEALTH), and GONE when its game removes it or it is left behind.
// - Everyone else makes a copy (a mission entity, as a player's copy) and drives it with the same follow and gait
//   code as a player's copy. The server passes it to whoever is in range, as any entity.
// - Only with a server that answers blob HELLO_NPCS (vimp_npc_sync on, the default in 0.2.8+): an older server, or
//   npc_sync=0, keeps the people to each game, as before.
// What is shared: the people on foot within npc_radius (120 m) of us, the nearest npc_max (24, and no more than the
// server allows) of them; not players, not our or anyone's copies, not people a script made (mission entities),
// not people in a vehicle (their cars are not shared). With players_only=1 the game makes people again
// (npc_density of its usual number, so two players together do not see twice as many), and world_sweep deletes the
// people within npc_radius that are not shared once we share all we may (clearworld.h): near us, everyone sees the
// same people. Further off, a game's own people stay its own (the game culls them anyway).
// Not yet: a person hurt or pushed in another game is hurt or pushed only there (copies are invincible, as a player's
// copy is before PvP); their clothes are the model's own pick, not the owner's.
//
// Included inside vimp.cpp's namespace, after clearworld.h (its pool walk and references).
// The log: "npcs:" when the server says yes, then every 60 s how many we share and how many copies we show.
#pragma once

namespace npcsync {

constexpr uint8_t KIND_HELLO_NPCS = 27;
constexpr uint16_t kLocalBase = 0x1000;  // our people's CLAIM numbers: apart from our vehicles' (1..250)

struct Mine {
    Entity ref;
    uintptr_t ptr = 0;
    uint16_t net = 0;
    uint64_t model = 0;
    bool modelSent = false, deadSent = false;
    float prev[3] = {};
    uint64_t prevT = 0, lastMove = 0, claimedAt = 0;
};

struct State {
    bool asked = false, active = false;
    int max = 0;                      // the most we share: the server's limit and npc_max
    std::map<uint16_t, Mine> mine;    // by CLAIM number
    std::unordered_map<uintptr_t, uint16_t> byPtr;
    std::unordered_map<uintptr_t, uint64_t> notOurs;  // a script's or in a vehicle: not looked at again until then
    uint16_t nextLocal = 0;
    uint64_t lastScan = 0, saidAt = 0;
    int claimed = 0, dropped = 0, deaths = 0, unanswered = 0;
} g;

bool active() { return g.active && g_cfg.npcSync; }
bool shares(uintptr_t p) { return g.byPtr.count(p) != 0; }
bool full() { return static_cast<int>(g.mine.size()) >= g.max; }
float radius() { return g_cfg.npcRadius; }

void gone(uint16_t net) {
    if (!net) return;
    Item it;
    it.kind = ITEM_GONE;
    it.net = net;
    g_relSend.push(it);
}

void drop(std::map<uint16_t, Mine>::iterator it) {
    gone(it->second.net);
    g.byPtr.erase(it->second.ptr);
    g.mine.erase(it);
    ++g.dropped;
}

// After WELCOME: a new session, nothing of ours is known to it.
void hello() {
    g.mine.clear();
    g.byPtr.clear();
    g.notOurs.clear();
    g.active = false;
    g.asked = g_cfg.npcSync;
    if (g.asked) sendBlob(KIND_HELLO_NPCS, {});
}

bool onBlob(uint8_t kind, const std::vector<uint8_t>& b) {
    if (kind != KIND_HELLO_NPCS) return false;
    int server = b.empty() ? 24 : b[0];
    g.max = std::max(0, std::min(server, g_cfg.npcMax));
    g.active = g.asked && g.max > 0;
    logf("npcs: the server shares the game's own people (up to %d a player): we share the nearest %d on foot within %.0f m, "
         "%d times a second, and show the others' (up to %d copies)%s",
         server, g.max, g_cfg.npcRadius, g_cfg.npcRate, g_cfg.npcShowMax,
         g_cfg.playersOnly ? "; the game makes people again (npc_density)" : "");
    return true;
}

// ENTITY for one of our CLAIMs. false: not one of ours (a vehicle's).
bool onEntity(uint16_t net, uint16_t local) {
    if (local < kLocalBase) return false;
    auto it = g.mine.find(local);
    if (it == g.mine.end()) {
        gone(net);  // dropped before the server answered
        return true;
    }
    it->second.net = net;
    return true;
}

bool guardedMission(Entity e, bool& mission, bool& player) {
    __try {
        mission = vh::invoke<BOOL>(0xB24B442EEC7E6F09ull, e) != 0;  // IS_ENTITY_A_MISSION_ENTITY
        player = vh::invoke<BOOL>(0x73934974EDACB3CBull, e) != 0;   // IS_PED_A_PLAYER
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}

// Four times a second: which people we share.
void scan(Ped me, uint64_t now) {
    if (population::g.posAt == -1) population::findPos(me);
    if (population::g.posAt < 0) return;
    Vector3 at = ENTITY::GET_ENTITY_COORDS(me, FALSE);
    float r2 = g_cfg.npcRadius * g_cfg.npcRadius, out2 = (g_cfg.npcRadius + 20) * (g_cfg.npcRadius + 20);
    // Ours that are gone, another entity now, or left behind.
    for (auto it = g.mine.begin(); it != g.mine.end();) {
        Mine& m = it->second;
        float x = 0, y = 0, z = 0;
        bool same = resolveEntity(&m.ref) == m.ptr && ENTITY::DOES_ENTITY_EXIST(m.ref);
        bool inReach = same && population::entityPos(m.ptr, x, y, z) &&
                    (x - at.x) * (x - at.x) + (y - at.y) * (y - at.y) + (z - at.z) * (z - at.z) <= out2;
        bool inCar = same && PED::IS_PED_IN_ANY_VEHICLE(m.ref, FALSE, FALSE, FALSE);
        // A CLAIM the server never answered (past its limit, say): its place is freed.
        bool unanswered = !m.net && now - m.claimedAt > 10000;
        if (unanswered && g.unanswered++ < 3) logf("npcs: a person's CLAIM got no answer in 10 s: dropped");
        if (!same || !inReach || inCar || unanswered) drop(it++);
        else ++it;
    }
    if (full()) return;
    // Not ours to share: us, the copies we show, people whose pointer is a script's or in a car (for 5 s).
    std::unordered_set<uintptr_t> skip;
    if (uintptr_t p = resolveEntity(&me)) skip.insert(p);
    for (auto& [id, rm] : g_remotes)
        if (rm.spawned && rm.ped.valid())
            if (uintptr_t p = resolveEntity(&rm.ped)) skip.insert(p);
    for (auto it = g.notOurs.begin(); it != g.notOurs.end();) {
        if (now >= it->second) it = g.notOurs.erase(it);
        else ++it;
    }
    std::vector<std::pair<float, uintptr_t>> close;
    for (uintptr_t p : poolEntries(3, 8192)) {
        if (skip.count(p) || g.byPtr.count(p) || g.notOurs.count(p)) continue;
        float x = 0, y = 0, z = 0;
        if (!population::entityPos(p, x, y, z)) continue;
        float d2 = (x - at.x) * (x - at.x) + (y - at.y) * (y - at.y) + (z - at.z) * (z - at.z);
        if (d2 <= r2) close.push_back({d2, p});
    }
    std::sort(close.begin(), close.end());
    for (auto& [d2, p] : close) {
        if (full()) break;
        Entity ref;
        if (!clearworld::refOf(p, ref)) continue;
        bool mission = false, player = false;
        if (!guardedMission(ref, mission, player) || mission || player || PED::IS_PED_IN_ANY_VEHICLE(ref, FALSE, FALSE, FALSE) ||
            ENTITY::IS_ENTITY_DEAD(ref)) {
            g.notOurs[p] = now + 5000;
            continue;
        }
        uint16_t local = static_cast<uint16_t>(kLocalBase + g.nextLocal);
        g.nextLocal = static_cast<uint16_t>((g.nextLocal + 1) % 0xE000);
        Mine& m = g.mine[local];
        m.ref = ref;
        m.ptr = p;
        m.model = modelOf(ref);
        m.claimedAt = now;
        g.byPtr[p] = local;
        ++g.claimed;
        Item c;
        c.kind = ITEM_CLAIM;
        c.local = local;
        c.entityKind = ENTITY_PED;
        g_relSend.push(c);
    }
}

// Every pass, from tick().
void step(Ped me, uint64_t now) {
    if (!active() || g_myId < 0 || !me.valid()) return;
    if (now - g.lastScan >= 250) {
        g.lastScan = now;
        scan(me, now);
    }
    uint64_t every = static_cast<uint64_t>(1000 / std::max(1, g_cfg.npcRate));
    for (auto& [local, m] : g.mine) {
        if (!m.net || now - m.lastMove < every) continue;
        if (!ENTITY::DOES_ENTITY_EXIST(m.ref)) continue;  // the next scan drops it
        m.lastMove = now;
        if (!m.modelSent) {
            std::vector<uint8_t> d(16, 0);
            std::memcpy(d.data(), &m.model, 8);
            pushNode(m.net, NODE_APPEARANCE, d);
            m.modelSent = true;
        }
        if (!m.deadSent && ENTITY::IS_ENTITY_DEAD(m.ref)) {
            m.deadSent = true;
            ++g.deaths;
            pushNode(m.net, NODE_HEALTH, {0, 0, 1});  // i16 health 0, dead
        }
        Vector3 c = ENTITY::GET_ENTITY_COORDS(m.ref, FALSE);
        Pose p;
        p.pos[0] = c.x;
        p.pos[1] = c.y;
        p.pos[2] = c.z;
        p.heading = ENTITY::GET_ENTITY_HEADING(m.ref);
        if (m.prevT && now > m.prevT) {
            float dt = static_cast<float>(now - m.prevT) / 1000.0f;
            for (int k = 0; k < 3; ++k) p.vel[k] = (p.pos[k] - m.prev[k]) / dt;
            if (p.vel[0] * p.vel[0] + p.vel[1] * p.vel[1] > 50.f * 50.f) p.vel[0] = p.vel[1] = p.vel[2] = 0;  // a jump in place
        }
        std::memcpy(m.prev, p.pos, sizeof m.prev);
        m.prevT = now;
        p.flags = stateFlags(m.ref);
        Writer w(MOVE);
        w.put<uint16_t>(m.net);
        w.put<uint32_t>(++g_seq);
        w.put<uint32_t>(sharedNow(now));
        w.pose(p);
        sendMsg(w);
    }
    if (!g.saidAt) g.saidAt = now;
    if (now - g.saidAt >= 60000) {
        int copies = 0, waiting = 0;
        for (auto& [id, rm] : g_remotes)
            if (rm.kind == ENTITY_PED && !rm.left) ++(rm.spawned ? copies : waiting);
        logf("npcs: we share %zu (%d claimed, %d dropped, %d died in the last %llu s); %d copies of others' shown, %d waiting",
             g.mine.size(), g.claimed, g.dropped, g.deaths, (unsigned long long)((now - g.saidAt) / 1000), copies, waiting);
        g.saidAt = now;
        g.claimed = g.dropped = g.deaths = 0;
    }
}

// trySpawn asks: may this person's copy be made now? Players' copies first, a known model, at most npc_show_max.
bool mayMake(const Remote& rm) {
    if (!g_cfg.npcSync || !rm.haveInfo || !rm.model || badModel(rm.model)) return false;
    int shown = 0;
    for (auto& [id, o] : g_remotes) {
        if (o.kind == ENTITY_PLAYER && id != kMirrorId && !o.spawned && !o.left && !o.stale) return false;
        if (o.kind == ENTITY_PED && o.spawned) ++shown;
    }
    return shown < g_cfg.npcShowMax;
}

// drive() for a person's copy that died in its owner's game: it dies here too and lies there. true: nothing else.
bool holdDead(Remote& rm) {
    if (!rm.haveHealth || !rm.dead) return false;
    if (!ENTITY::IS_ENTITY_DEAD(rm.ped)) {
        ENTITY::SET_ENTITY_INVINCIBLE(rm.ped, FALSE);
        ENTITY::SET_ENTITY_HEALTH(rm.ped, 0, Entity{}, TRUE, TRUE);
    }
    return true;
}

}  // namespace npcsync
