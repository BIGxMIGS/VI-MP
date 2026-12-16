// Body and size of a ped (ported from Kerosene's Body Shape, 0.10.0, MIT, ACDevkit/Kerosene, which in turn follows the
// Modmee Character Editor and the research of KLVS and Z-ROX, GPL-3.0; control names: SixNG/OpenVI). See THIRD_PARTY.md.
// Body and size only: reads and writes the game's named body controls (build 1.0.2.1; each routine is checked by its
// first bytes against the dump, everything under SEH). Works on any ped with an ECS id (your own and remote copies).
// The values come from a script, SetPedBodyShape(ped, {body[1..36], size}), and are held every frame because the game
// gives them back. Off unless body_shape=1 in vimp.ini.
#pragma once

namespace bshape {

constexpr uint32_t kEntityFromId = 0x04D9FA40, kSetParam = 0x04F95310;
constexpr uint32_t kType3 = 0x0ABC3B18, kType1 = 0x099A9FE8, kType2 = 0x0A95DF30;
constexpr uint32_t kBodyDof = 0x2DEEFADD;
constexpr size_t kEcsOff = 0x9C;
const GameFn kEntityFn = {0x04D9FA40, {0x48, 0x83, 0xEC, 0x28, 0xE8, 0x17, 0x00, 0x00, 0x00, 0x48, 0x85, 0xC0, 0x74, 0x09, 0x48, 0x8B}, "body entity"};
const GameFn kSetParamFn = {0x04F95310, {0x41, 0x57, 0x41, 0x56, 0x41, 0x55, 0x41, 0x54, 0x56, 0x57, 0x55, 0x53, 0x48, 0x83, 0xEC, 0x58}, "body setter"};

// kind 0: shape; 1: fat; 2: muscle. more/less: the game's ids above and below the character's own value (less 0: one entry only).
struct Control { const char* key; uint32_t more, less; int kind; };
const Control kControls[] = {
    {"chest_fat", 0xFBC18785u, 0x47164EB7u, 1},
    {"chest_muscle", 0xF8CA1901u, 0u, 2},
    {"breast_size", 0x377B0101u, 0x48F90678u, 0},
    {"breast_height", 0xF9BC636Eu, 0x12B6DD5Fu, 0},
    {"breast_spacing", 0xB3E7142Fu, 0x36C800C8u, 0},
    {"breast_round", 0x8A7D0C78u, 0xB2EFCB7Fu, 0},
    {"cleavage", 0xF9DC7B4Cu, 0xC7717EDFu, 0},
    {"chest_height", 0xA064C82Bu, 0x9B89A2B0u, 0},
    {"belly_fat", 0xEFC858C0u, 0x74A5940Eu, 1},
    {"belly_muscle", 0x860A629Au, 0u, 2},
    {"belly_round", 0xA1AEDE2Au, 0u, 0},
    {"love_handles", 0xB0C81E7Fu, 0x9FFEC641u, 1},
    {"love_handles_muscle", 0x3F088CD7u, 0u, 2},
    {"hip_fat", 0x0978BF99u, 0x596B89F1u, 1},
    {"hip_muscle", 0xFC1AAED3u, 0u, 2},
    {"hip_width", 0x6C83D62Bu, 0u, 0},
    {"hip_height", 0xA64A2B22u, 0xEE16A69Cu, 0},
    {"butt_fat", 0xB65F7951u, 0x1D70BFC2u, 1},
    {"butt_muscle", 0x2267FEEBu, 0u, 2},
    {"butt_size", 0x5A502AE2u, 0u, 0},
    {"thigh_fat", 0x525A6395u, 0x7636CA63u, 1},
    {"thigh_muscle", 0x9E37DC2Eu, 0u, 2},
    {"calf_fat", 0x4C92B04Au, 0xB3925C52u, 1},
    {"calf_muscle", 0x798AA11Fu, 0u, 2},
    {"shoulder_fat", 0x6D8264CAu, 0xFB039566u, 1},
    {"shoulder_muscle", 0xAB82DA7Bu, 0u, 2},
    {"upper_arm_fat", 0xC8A41369u, 0x5A7029E5u, 1},
    {"upper_arm_muscle", 0x37657A6Bu, 0u, 2},
    {"biceps", 0xC0FD5915u, 0u, 2},
    {"triceps", 0xA981E727u, 0u, 2},
    {"forearm_fat", 0x7E5F130Bu, 0x49C5AC98u, 1},
    {"forearm_muscle", 0x33C4E1EAu, 0u, 2},
    {"back_fat", 0x722B3991u, 0xE79422CFu, 1},
    {"back_muscle", 0x083E8443u, 0u, 2},
    {"neck_fat", 0x334633C1u, 0xEFC4DBFFu, 1},
    {"neck_muscle", 0x97D111CFu, 0u, 2},
};
constexpr int NC = int(sizeof kControls / sizeof kControls[0]);
constexpr float kCtlMin = -0.5f, kCtlMax = 1.5f, kMaxSize = 1.25f;

struct Dof { uint32_t id; float value; bool has; };

int g_on = -1;
uintptr_t g_base = 0;

bool peek(uintptr_t a, void* out, size_t n) {
    __try {
        memcpy(out, reinterpret_cast<const void*>(a), n);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}
template <class T> bool rd(uintptr_t a, T& v) { return a > 0x10000 && peek(a, &v, sizeof(T)); }
bool readable(uintptr_t a, size_t n) {
    if (a < 0x10000 || !n) return false;
    MEMORY_BASIC_INFORMATION mi{};
    if (!VirtualQuery(reinterpret_cast<const void*>(a), &mi, sizeof mi) || mi.State != MEM_COMMIT || (mi.Protect & (PAGE_GUARD | PAGE_NOACCESS)))
        return false;
    return a + n <= reinterpret_cast<uintptr_t>(mi.BaseAddress) + mi.RegionSize;
}
bool writeFloat(uintptr_t a, float v) {
    if (!readable(a, 4)) return false;
    __try {
        *reinterpret_cast<volatile float*>(a) = v;
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

bool ready() {
    if (g_on >= 0) return g_on == 1;
    g_on = 0;
    g_base = reinterpret_cast<uintptr_t>(getGameBase());
    if (!g_base) return false;
    for (const GameFn* f : {&kEntityFn, &kSetParamFn})
        if (!headMatches(g_base, *f)) {
            logf("body shape: off: the %s at +0x%X is not what the dump has", f->what, f->rva);
            return false;
        }
    g_on = 1;
    logf("body shape: on (the game's body-control routines match the dump)");
    return true;
}

bool g_fault = false;
uintptr_t entityFromId(uint32_t id) {
    __try {
        return reinterpret_cast<uintptr_t (*)(uint32_t)>(g_base + kEntityFromId)(id);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        g_fault = true;
        return 0;
    }
}
bool setParam(uintptr_t store, uint32_t id, float v) {
    __try {
        reinterpret_cast<void (*)(uintptr_t, uint32_t, float)>(g_base + kSetParam)(store, id, v);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        g_fault = true;
        return false;
    }
}
uintptr_t component(uintptr_t obj, size_t type) {
    for (int k = 0; k < 6; ++k) {
        uint8_t s = 0;
        if (!rd(obj + 0x18 + type * 6 + k, s)) return 0;
        if (s != 0x1E) {
            uintptr_t v = 0;
            return rd(obj + 0xA0 + size_t(s) * 8, v) ? v : 0;
        }
    }
    return 0;
}
uintptr_t storeOf(uintptr_t ped) {
    uint32_t ecs = 0;
    if (!ped || !rd(ped + kEcsOff, ecs) || !ecs) return 0;
    const uintptr_t ent = entityFromId(ecs);
    uint8_t t3 = 0, t1 = 0, t2 = 0;
    if (!ent || !rd(g_base + kType3, t3) || !rd(g_base + kType1, t1) || !rd(g_base + kType2, t2)) return 0;
    const uintptr_t x = component(ent, t3);
    uintptr_t obj = 0, c = 0, s = 0;
    if (!x || !rd(x + 8, obj) || !obj) return 0;
    const uintptr_t a = component(obj, t1);
    uint8_t i = 0xFF;
    if (!a || !rd(a + 0x18, c) || !c || !rd(c + 0xC0 + t2, i) || i == 0xFF || !rd(c + 0x10 + size_t(i) * 8, s)) return 0;
    return s;
}
void dofsOf(uintptr_t s, std::vector<Dof>& out) {
    out.clear();
    uintptr_t list = 0, frame = 0;
    uint32_t n = 0;
    if (!s || !rd(s + 0x20, list) || !rd(s + 0x50, n) || n == 0 || n > 50000) return;
    rd(s + 0x68, frame);
    for (uint32_t k = 0; k < n; ++k) {
        uint32_t id = 0, ty = 0;
        uint16_t slot = 0;
        if (!rd(list + k * 12, id) || !rd(list + k * 12 + 4, ty) || !rd(list + k * 12 + 0xA, slot)) break;
        if (ty != kBodyDof) continue;
        Dof d{id, 0.f, false};
        if (frame) d.has = rd(frame + size_t(slot) * 4, d.value) && std::isfinite(d.value);
        out.push_back(d);
    }
}
bool ours(uint32_t id) {
    for (const Control& c : kControls)
        if (c.more == id || (c.less && c.less == id)) return true;
    return false;
}

// Size: the four matrices that hold it; only the ones that look like the ped's (same place, matching size pair) are written.
bool sizeSet(uintptr_t ped, float want, float* old = nullptr) {
    float pm[16];
    if (!ped || !peek(ped + 0x40, pm, sizeof pm)) return false;
    uintptr_t oa = 0, ob = 0;
    rd(ped + 0x28, oa);
    rd(ped + 0x38, ob);
    const uintptr_t mats[4] = {ped + 0x40, oa > 0x10000 ? oa + 0x160 : 0, oa > 0x10000 ? oa + 0x1E0 : 0, ob > 0x10000 ? ob + 0x50 : 0};
    bool wrote = false;
    for (int k = 0; k < 4; ++k) {
        float m[16];
        if (!mats[k] || !readable(mats[k], sizeof m) || !peek(mats[k], m, sizeof m)) continue;
        const float w1 = m[7], w2 = m[11];
        if (!std::isfinite(w1) || !std::isfinite(w2) || std::fabs(w1) > 0.3f || std::fabs(w2) > 0.3f || std::fabs(w1 - w2) > 1e-5f) continue;
        if (std::fabs(m[12] - pm[12]) > 1.f || std::fabs(m[13] - pm[13]) > 1.f || std::fabs(m[14] - pm[14]) > 1.f) continue;
        if (k == 0 && old) *old = w1;
        if (std::fabs(w1 - want) < 1e-5f) continue;
        if (writeFloat(mats[k] + 0x1C, want) && writeFloat(mats[k] + 0x2C, want)) wrote = true;
    }
    return wrote;
}
float sizeNow(uintptr_t ped) {
    float m[16];
    if (!ped || !peek(ped + 0x40, m, sizeof m) || !std::isfinite(m[7]) || std::fabs(m[7]) > 0.3f || std::fabs(m[7] - m[11]) > 1e-5f) return 0.f;
    return 1.f + m[7];
}

// What a script asked for a ped: percentages per control (+ the "more", - the "less") and the size in percent.
struct Want {
    Ped ped;
    float body[NC] = {};
    float size = 100.f;
    std::map<uint32_t, float> base;      // the character's own values, read before writing
    std::map<uint32_t, float> written;   // what we wrote
    float own = 0.f;                     // own size (0: not read yet)
    bool sizeWritten = false, release = false;
    int fights = 0;
};
std::map<uint64_t, Want> g_want;   // key: the ped's reference
std::vector<Dof> g_dofs;
uint64_t keyOf(Ped p) { return p.a ^ (p.b * 0x9E3779B97F4A7C15ull); }

bool any(const Want& w) {
    if (w.size > 100.5f) return true;
    for (float v : w.body) if (v != 0.f) return true;
    return false;
}

// 1: accepted, 0: the game has no such ped or the routine does not match, -1: off (body_shape=0) or not the expected game.
int set(Ped p, const float* v, int n) {
    if (!g_cfg.bodyShape || !ready()) return -1;
    if (!p.valid() || !ometa::resolvePed(p)) return 0;
    Want& w = g_want[keyOf(p)];
    w.ped = p;
    w.release = false;
    for (int i = 0; i < NC; ++i) w.body[i] = i < n ? std::min(100.f, std::max(-100.f, v[i])) : 0.f;
    w.size = n > NC ? std::min(125.f, std::max(100.f, v[NC])) : 100.f;
    return 1;
}

void want(const Want& w, const std::vector<Dof>& present, std::map<uint32_t, float>& out) {
    out.clear();
    auto has = [&](uint32_t id) {
        for (const Dof& d : present) if (d.id == id) return true;
        return false;
    };
    auto baseOf = [&](uint32_t id) { auto it = w.base.find(id); return it != w.base.end() ? it->second : 0.f; };
    for (int i = 0; i < NC; ++i) {
        const Control& c = kControls[i];
        if (!has(c.more) || w.body[i] == 0) continue;
        const float s = w.body[i] / 100.f;
        const bool pair = c.less && has(c.less);
        out[c.more] = std::min(kCtlMax, std::max(kCtlMin, baseOf(c.more) + (pair ? std::max(s, 0.f) : s)));
        if (pair) out[c.less] = std::min(kCtlMax, std::max(kCtlMin, baseOf(c.less) + std::max(-s, 0.f)));
    }
}

void applyOne(Want& w, uint64_t now) {
    const uintptr_t ped = ometa::resolvePed(w.ped);
    if (!ped) { w.release = true; w.written.clear(); return; }
    const uintptr_t store = storeOf(ped);
    if (!store) return;
    dofsOf(store, g_dofs);
    for (const Dof& d : g_dofs)
        if (d.has && ours(d.id) && !w.base.count(d.id) && !w.written.count(d.id)) w.base[d.id] = std::min(kCtlMax, std::max(kCtlMin, d.value));
    std::map<uint32_t, float> wanted;
    want(w, g_dofs, wanted);
    for (auto it = w.written.begin(); it != w.written.end();) {   // what is no longer asked goes back to its own value, once
        if (wanted.count(it->first)) { ++it; continue; }
        auto b = w.base.find(it->first);
        if (b != w.base.end()) setParam(store, it->first, b->second);
        it = w.written.erase(it);
    }
    for (const auto& e : wanted) {
        const Dof* d = nullptr;
        for (const Dof& x : g_dofs) if (x.id == e.first) { d = &x; break; }
        if (!d || (d->has && std::fabs(d->value - e.second) <= 1e-4f)) continue;
        if (setParam(store, e.first, e.second)) w.written[e.first] = e.second;
    }
    // size
    if (w.own <= 0.f && (w.size > 100.5f)) {
        const float s = sizeNow(ped);
        if (s > 0.8f && s < 1.25f) w.own = s;
    }
    if (w.own > 0.f) {
        const float target = w.size > 100.5f ? w.own * std::min(w.size, kMaxSize * 100.f) / 100.f : w.own;
        if (w.size > 100.5f || w.sizeWritten) {
            sizeSet(ped, target - 1.f);
            w.sizeWritten = w.size > 100.5f;
        }
    }
}

// Every frame: holds what scripts asked for; lets go of a ped that vanished or was zeroed after giving its own body back.
void step(uint64_t now) {
    if (g_want.empty() || !ready() || g_fault) return;
    for (auto it = g_want.begin(); it != g_want.end();) {
        Want& w = it->second;
        applyOne(w, now);
        if (w.release || (!any(w) && w.written.empty() && !w.sizeWritten)) it = g_want.erase(it);
        else ++it;
    }
}

}  // namespace bshape
