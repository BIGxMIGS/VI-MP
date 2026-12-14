// S4: Broken and looted world objects synced across clients and persisted for late joiners (object_sync=0 by default).
// Included by vimp.cpp inside its anonymous namespace, after clearworld.h.
// Protocol: KIND_HELLO_OBJECTS (42), KIND_OBJ_STATE (43) (docs/PROTOCOL.md).
// Log: "objects:" every 60 s with tracked/sent/applied/errors counters.
#pragma once

namespace objsync {

constexpr uint8_t KIND_HELLO_OBJECTS = 42, KIND_OBJ_STATE = 43;
constexpr uint8_t OBJ_BROKEN = 1, OBJ_LOOTED = 2, OBJ_FRAG = 4;
constexpr uint64_t kGetObjFragHealth = 0x6472FA69490402F8ull;   // GET_OBJECT_FRAGMENT_DAMAGE_HEALTH
constexpr uint64_t kDamageObjFrag = 0x406466F555530CC3ull;      // _DAMAGE_OBJECT_FRAGMENT_BY_INDEX

struct Rec {
    uint32_t model = 0;
    float pos[3] = {};
    uint8_t state = 0;
    uint8_t fragIdx = 0;
    uint16_t flags = 0;
    bool applied = false;
};

struct State {
    bool active = false, broken = false;
    std::vector<Rec> remote;
    std::unordered_set<uint64_t> sentKeys;
    uint64_t scanAt = 0, applyAt = 0, sumAt = 0;
    uint32_t sent = 0, received = 0, applied = 0, errors = 0;
} g;

inline uint64_t objKey(uint32_t model, float x, float y, float z) {
    uint64_t h = model;
    auto mix = [&](int32_t v) { h = (h * 0x100000001B3ull) ^ static_cast<uint32_t>(v); };
    mix(static_cast<int32_t>(std::lround(x * 2.0f)));
    mix(static_cast<int32_t>(std::lround(y * 2.0f)));
    mix(static_cast<int32_t>(std::lround(z * 2.0f)));
    return h;
}

inline void reset() {
    g.active = false;
    g.remote.clear();
    g.sentKeys.clear();
}

inline void hello() {
    reset();
    if (g_cfg.objectSync) sendBlob(KIND_HELLO_OBJECTS, {});
}

inline bool onBlob(uint8_t kind, const std::vector<uint8_t>& b) {
    if (kind == KIND_HELLO_OBJECTS) {
        g.active = g_cfg.objectSync;
        if (g.active) logf("objects: server shares broken/looted world objects (object_sync=1)");
        return true;
    }
    if (kind != KIND_OBJ_STATE) return false;
    if (b.size() < 20) return true;
    Rec r;
    std::memcpy(&r.model, b.data(), 4);
    std::memcpy(r.pos, b.data() + 4, 12);
    r.state = b[16];
    r.fragIdx = b[17];
    std::memcpy(&r.flags, b.data() + 18, 2);
    if (!std::isfinite(r.pos[0]) || !std::isfinite(r.pos[1]) || !std::isfinite(r.pos[2])) return true;
    uint64_t k = objKey(r.model, r.pos[0], r.pos[1], r.pos[2]);
    g.sentKeys.insert(k);
    bool updated = false;
    for (auto& e : g.remote) {
        if (objKey(e.model, e.pos[0], e.pos[1], e.pos[2]) == k) {
            e.state |= r.state;
            e.fragIdx = r.fragIdx;
            e.flags |= r.flags;
            e.applied = false;
            updated = true;
            break;
        }
    }
    if (!updated && g.remote.size() < 2048) g.remote.push_back(r);
    ++g.received;
    return true;
}

inline bool readFragHealth(Entity e, float& hp) {
    __try {
        hp = vh::invoke<float>(kGetObjFragHealth, e, TRUE, FALSE);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}

inline bool applyDamage(Entity e, uint8_t fragIdx) {
    __try {
        vh::invoke<void>(kDamageObjFrag, e, static_cast<int>(fragIdx));
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}

inline void step(Ped me, uint64_t now) {
    if (!g_cfg.objectSync || !g.active || g.broken || g_myId < 0) return;
    if (now - g.sumAt >= 60000) {
        if (g.sumAt && (g.sent || g.received || g.applied || g.errors))
            logf("objects: tracked %zu, sent %u, recv %u, applied %u, err %u", g.remote.size(), g.sent, g.received, g.applied, g.errors);
        g.sumAt = now;
    }
    if (population::g.posAt < 0) return;
    // Every 500 ms: scan nearby objects in object pool (pool 2) for newly broken fragments or incoming damage to apply.
    if (now - g.scanAt < 500) return;
    g.scanAt = now;
    Vector3 at = ENTITY::GET_ENTITY_COORDS(me, FALSE);
    const float r2 = 80.f * 80.f;
    for (uintptr_t p : poolEntries(2, 2048)) {
        float x = 0, y = 0, z = 0;
        if (!population::entityPos(p, x, y, z)) continue;
        float d2 = (x - at.x) * (x - at.x) + (y - at.y) * (y - at.y) + (z - at.z) * (z - at.z);
        if (d2 > r2) continue;
        Entity ref;
        if (!clearworld::refOf(p, ref) || !ENTITY::DOES_ENTITY_EXIST(ref)) continue;
        uint32_t model = static_cast<uint32_t>(modelOf(ref));
        if (!model) continue;
        uint64_t k = objKey(model, x, y, z);
        // Apply pending remote state if this object matches one.
        for (auto& rec : g.remote) {
            if (rec.applied || rec.model != model) continue;
            float dx = rec.pos[0] - x, dy = rec.pos[1] - y, dz = rec.pos[2] - z;
            if (dx * dx + dy * dy + dz * dz <= 2.25f) {
                if (applyDamage(ref, rec.fragIdx)) {
                    rec.applied = true;
                    ++g.applied;
                } else {
                    ++g.errors;
                    g.broken = true;
                    logf("objects: off: _DAMAGE_OBJECT_FRAGMENT_BY_INDEX failed (guarded)");
                    return;
                }
            }
        }
        // Check if this local object was newly broken.
        if (g.sentKeys.count(k)) continue;
        float hp = 1.0f;
        if (!readFragHealth(ref, hp)) {
            ++g.errors;
            g.broken = true;
            logf("objects: off: GET_OBJECT_FRAGMENT_DAMAGE_HEALTH failed (guarded)");
            return;
        }
        if (hp < 0.25f) {
            g.sentKeys.insert(k);
            std::vector<uint8_t> body(20, 0);
            std::memcpy(body.data(), &model, 4);
            float pos[3] = {x, y, z};
            std::memcpy(body.data() + 4, pos, 12);
            body[16] = OBJ_BROKEN | OBJ_FRAG;
            body[17] = 0;
            sendBlob(KIND_OBJ_STATE, body);
            ++g.sent;
        }
    }
}

}  // namespace objsync
