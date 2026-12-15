// gfx.h: a Scaleform movie of our own shown by the game's interface (the game advances and draws it every frame,
// inside its own picture), and the name tags drawn with it (native_tags=1).
//
// Ported from VIper, https://github.com/viper-community/viper, commit 562e79b (GPL-3.0):
// crates/viper-rt/src/ui.rs (loading a movie from memory, the view, the scene, the draw component, calls into
// ActionScript, the staged unload) and the addresses, signatures and layouts of crates/viper-layout/src/game.rs.
// The name tags' calls (root.playerTag and its arguments) follow ReVIved-MP, https://github.com/ReVIvedMP/ReVIved-MP,
// commit 60ea182 (GPL-3.0-or-later), client/src/game/dedicated.rs (`tags`, `tag_args`, `mark`).
// Changed: C++; one movie, no mod slots, hot reload or game movies; every address is checked against the
// running game's bytes here (VIper's patcher does it for VIper) and a failed check turns the feature off.
//
// Every address is listed in docs/ENGINE-ADDRESSES.md (game build 1.0.2.1). Runs on the game's script thread.
#pragma once
#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <iterator>
#include <set>
#include <string>
#include <vector>

namespace gfx {

constexpr uint32_t kBuild = 1794606036u;  // PE timestamp 0x6AF783D4, what getGameVersion() says

// ---- addresses (docs/ENGINE-ADDRESSES.md) -----------------------------------------------------------------
struct Site {
    const char* name;
    uint32_t rva;
    uint8_t n;
    uint8_t bytes[24];
};

constexpr Site kCreateMovie{"GFX_CREATE_MOVIE", 0x05A99D30, 24, {0x4d, 0x85, 0xc0, 0x74, 0x1d, 0x41, 0x80, 0x38, 0x00, 0x74, 0x17, 0x48, 0x85, 0xc9, 0x74, 0x12, 0x89, 0xd0, 0x4c, 0x89, 0xc2, 0x0d, 0x01, 0x00}};
constexpr Site kMemoryUrl{"MEMORY_URL", 0x014E7EB0, 24, {0x41, 0x57, 0x41, 0x56, 0x56, 0x57, 0x55, 0x53, 0x48, 0x83, 0xec, 0x38, 0x4c, 0x8b, 0xbc, 0x24, 0x98, 0x00, 0x00, 0x00, 0x40, 0x8a, 0xac, 0x24}};
constexpr Site kStoreAddSlot{"SCALEFORM_STORE_ADD_SLOT", 0x0198D1D0, 24, {0x56, 0x57, 0x53, 0x48, 0x83, 0xec, 0x20, 0x4c, 0x89, 0xce, 0x48, 0x89, 0xd7, 0x48, 0x89, 0xcb, 0xe8, 0x2b, 0x00, 0x00, 0x00, 0x8b, 0x17, 0x48}};
constexpr Site kStoreEntry{"SCALEFORM_STORE_ENTRY", 0x0003B530, 24, {0x81, 0xe2, 0xff, 0xff, 0x3f, 0x00, 0x41, 0xb8, 0xff, 0xff, 0xff, 0xff, 0x48, 0x8b, 0x41, 0x60, 0x81, 0xfa, 0xff, 0xff, 0x3f, 0x00, 0x44, 0x0f}};
constexpr Site kHash32{"HASH32_NS", 0x04FC1290, 24, {0x41, 0x57, 0x41, 0x56, 0x41, 0x55, 0x41, 0x54, 0x56, 0x57, 0x55, 0x53, 0x48, 0x83, 0xec, 0x68, 0xc5, 0xf9, 0x7f, 0x74, 0x24, 0x50, 0x49, 0x89}};
constexpr Site kAlloc{"GAME_ALLOC", 0x04F97130, 10, {0xba, 0x10, 0x00, 0x00, 0x00, 0xe9, 0x36, 0x50, 0xe0, 0xff}};
constexpr Site kFree{"GAME_FREE", 0x04D9C130, 6, {0xe9, 0x1b, 0x00, 0x00, 0x00, 0xcc}};
constexpr Site kViewCtor{"SF_MOVIE_VIEW_CTOR", 0x0059D520, 24, {0x56, 0x57, 0x53, 0x48, 0x83, 0xec, 0x20, 0x48, 0x8d, 0x05, 0xd2, 0xb3, 0xfc, 0x05, 0x48, 0xc7, 0x41, 0x08, 0xff, 0xff, 0xff, 0xff, 0xc7, 0x41}};
constexpr Site kSceneCtor{"UI_SCENE_CTOR", 0x01CBFCD0, 24, {0x41, 0x56, 0x56, 0x57, 0x53, 0x48, 0x83, 0xec, 0x38, 0x48, 0x8d, 0x05, 0xf0, 0xf8, 0x64, 0x04, 0x48, 0xc7, 0x41, 0x08, 0xff, 0xff, 0xff, 0xff}};
constexpr Site kSceneAdd{"UI_SCENE_ADD", 0x01B17990, 24, {0x41, 0x57, 0x41, 0x56, 0x41, 0x55, 0x41, 0x54, 0x56, 0x57, 0x55, 0x53, 0x48, 0x83, 0xec, 0x58, 0xc5, 0xf9, 0x7f, 0x74, 0x24, 0x40, 0x48, 0x8d}};
constexpr Site kSceneFind{"UI_SCENE_FIND", 0x05A35620, 24, {0x56, 0x57, 0x48, 0x83, 0xec, 0x28, 0x48, 0x89, 0xcf, 0x8b, 0x49, 0x08, 0x41, 0x89, 0xd0, 0x48, 0x8b, 0x77, 0x10, 0x48, 0x89, 0xf2, 0xe8, 0xe5}};
constexpr Site kSceneSetView{"UI_SCENE_SET_VIEW", 0x0059CAB0, 24, {0x56, 0x57, 0x48, 0x83, 0xec, 0x28, 0x48, 0x89, 0x91, 0x28, 0x13, 0x00, 0x00, 0x48, 0x85, 0xd2, 0x74, 0x3d, 0x48, 0x8b, 0x41, 0x08, 0x48, 0x83}};
constexpr Site kSceneDestroy{"UI_SCENE_DESTROY", 0x04042C90, 17, {0x56, 0x48, 0x83, 0xec, 0x30, 0x48, 0x8b, 0x35, 0x04, 0x7f, 0x95, 0x05, 0x48, 0x85, 0xf6, 0x75, 0x06}};
constexpr Site kComponentCtor{"MOVIE_COMPONENT_CTOR", 0x019C36E0, 24, {0x56, 0x57, 0x48, 0x83, 0xec, 0x28, 0x48, 0x89, 0xce, 0xe8, 0xe2, 0x00, 0x00, 0x00, 0x48, 0x8d, 0x05, 0xab, 0x18, 0x7f, 0x04, 0x48, 0x8d, 0x0d}};
constexpr Site kDrawRegister{"MOVIE_DRAW_REGISTER", 0x0102D7C0, 24, {0x41, 0x56, 0x56, 0x57, 0x53, 0x48, 0x83, 0xec, 0x38, 0x48, 0x89, 0xce, 0x48, 0x8d, 0x0d, 0xb5, 0x9e, 0x4c, 0x06, 0x89, 0xd3, 0xe8, 0x66, 0x73}};
constexpr Site kDrawUnregister{"MOVIE_DRAW_UNREGISTER", 0x0102D8E0, 24, {0x56, 0x57, 0x48, 0x83, 0xec, 0x28, 0x48, 0x89, 0xce, 0x48, 0x8d, 0x0d, 0x98, 0x9d, 0x4c, 0x06, 0xe8, 0x4b, 0x72, 0xfd, 0xfe, 0x8b, 0x3d, 0xb1}};
constexpr Site kLockEnter{"LOCK_ENTER", 0x00004B40, 24, {0x41, 0x57, 0x41, 0x56, 0x56, 0x57, 0x55, 0x53, 0x48, 0x83, 0xec, 0x28, 0x8b, 0x69, 0x1c, 0x48, 0x8b, 0x19, 0x65, 0x48, 0x8b, 0x04, 0x25, 0x58}};
constexpr Site kLockLeave{"LOCK_LEAVE", 0x04D9DAB0, 24, {0x48, 0x8b, 0x01, 0xff, 0x49, 0x10, 0x75, 0x2a, 0x49, 0xb8, 0x00, 0x00, 0x00, 0x00, 0xff, 0xff, 0xff, 0xff, 0x44, 0x8d, 0x48, 0xff, 0x48, 0x89}};
constexpr Site kValueRelease{"GFX_VALUE_RELEASE", 0x00EAEC00, 24, {0x56, 0x57, 0x48, 0x83, 0xec, 0x28, 0xb8, 0x8f, 0x00, 0x00, 0x00, 0x23, 0x41, 0x18, 0x44, 0x8d, 0x40, 0xf8, 0x41, 0x83, 0xf8, 0x03, 0x0f, 0x83}};

// Every function called here: all must match before the first call.
constexpr const Site* kSites[] = {&kCreateMovie, &kMemoryUrl,  &kStoreAddSlot,  &kStoreEntry,    &kHash32,       &kAlloc,         &kFree,
                                  &kViewCtor,    &kSceneCtor,  &kSceneAdd,      &kSceneFind,     &kSceneSetView, &kSceneDestroy,  &kComponentCtor,
                                  &kDrawRegister, &kDrawUnregister, &kLockEnter, &kLockLeave,    &kValueRelease};

// Globals and classes.
constexpr uint32_t kStore = 0x0AB42F70, kStoreVtable = 0x065689A0, kSceneMgr = 0x0999ABA0, kAs3RootVtable = 0x0663E450;
// The vtable slots called, as {vtable RVA, byte offset, the function's RVA}: checked like the sites.
struct Slot {
    const char* name;
    uint32_t vtable, offset, target;
};
constexpr Slot kSlots[] = {
    {"AS3Root::Invoke", kAs3RootVtable, 456, 0x045F7ED0},
    {"MovieView::delete", 0x06568900, 0, 0x04039580},
    {"ScaleformStore::ReleaseSlot", kStoreVtable, 29 * 8, 0x04033A30},
};
constexpr uint32_t kViewVtable = 0x06568900;

// Layouts.
namespace store {
constexpr size_t kModuleBase = 8, kFreeHead = 0x58, kLoader = 184, kLoaderImpl = 8, kLoaderFlags = 24, kEntryMovieDef = 8;
constexpr uint32_t kFreeHeadEmpty = 0xFFFFFFFEu, kSlotIndexMask = 0x3FFFFFu, kRequestLoaded = 0x50000000u;
constexpr size_t kVtReleaseSlot = 29 * 8;
}  // namespace store
namespace view {
constexpr size_t kSize = 4352, kExtent = 0xA0, kMovie = 192, kRoot = 24, kState = 208, kVtInvoke = 456;
constexpr uint32_t kStateReady = 1;
constexpr size_t kParamsSize = 52, kParamsExtent = 16, kParamsScaledExtent = 24, kParamsHash = 32, kParamsFlagsAt = 36;
constexpr uint32_t kParamsFlags = 6, kParamsFlagSized = 0x80;
}  // namespace view
namespace scene {
constexpr size_t kSize = 4944, kLayer = 4900, kView = 0x1328;
constexpr size_t kMgrSceneCount = 0x1C, kMgrScenes = 0x20, kMgrNone = 168, kMgrCtx = 5112, kMgrLock = 0x1420;
constexpr uint8_t kKindLayered = 2;
constexpr uint32_t kLayerOverlay = 10;
}  // namespace scene
namespace component {
constexpr size_t kSize = 208, kOrder = 88, kView = 120, kCtrl = 128, kMode = 200, kFlags = 205;
constexpr uint32_t kModeValue = 2;
constexpr int32_t kOrderOnTop = 0x40000000;
}  // namespace component

// ---- pure parts (gfx_test.cpp) ----------------------------------------------------------------------------
// Reads n bytes of the game's memory; false if any of it is not readable.
using ReadFn = bool (*)(uintptr_t at, void* out, size_t n);

// Checks the build and every site and slot against the running game. Empty if all match, else what did not.
inline std::string check(uintptr_t base, uint32_t build, ReadFn read) {
    char b[160];
    if (!base) return "no game image";
    if (build != kBuild) {
        std::snprintf(b, sizeof b, "game build %u is not %u", build, kBuild);
        return b;
    }
    for (const Site* s : kSites) {
        uint8_t got[24] = {};
        if (!read(base + s->rva, got, s->n) || std::memcmp(got, s->bytes, s->n) != 0) {
            std::snprintf(b, sizeof b, "%s at +0x%X is not what this build has", s->name, s->rva);
            return b;
        }
    }
    for (const Slot& s : kSlots) {
        uint64_t got = 0;
        if (!read(base + s.vtable + s.offset, &got, 8) || got != base + s.target) {
            std::snprintf(b, sizeof b, "%s (vtable +0x%X slot +%u) does not point at +0x%X", s.name, s.vtable, s.offset, s.target);
            return b;
        }
    }
    return {};
}

// A view request. 16-byte aligned: the game's view constructor reads it with aligned vector loads.
struct alignas(16) ViewParams {
    uint8_t b[view::kParamsSize] = {};
};
inline ViewParams viewParams(uint32_t hash, float width, float height) {
    ViewParams p;
    auto putF = [&](size_t at, float v) { std::memcpy(p.b + at, &v, 4); };
    auto putU = [&](size_t at, uint32_t v) { std::memcpy(p.b + at, &v, 4); };
    putF(view::kParamsExtent, width);
    putF(view::kParamsExtent + 4, height);
    putF(view::kParamsScaledExtent, width);
    putF(view::kParamsScaledExtent + 4, height);
    putU(view::kParamsHash, hash);
    putU(view::kParamsFlagsAt, view::kParamsFlags | view::kParamsFlagSized);
    putU(44, 1);
    putU(48, 1);
    return p;
}

// A GFx value as the game lays it out.
struct Value {
    uint64_t managed[2] = {~0ull, ~0ull};
    uintptr_t object = 0;
    uint32_t kind = 0;  // 0 undefined, 1 null, 2 bool, 3 int, 4 uint, 5 number, 6 string; 0x40: holds a reference
    uint32_t pad = 0;
    uint64_t data = 0;
    uint64_t pad2 = 0;
};
static_assert(sizeof(Value) == 48, "GFx value");
constexpr uint32_t kValueManaged = 0x40;

inline Value num(double d) {
    Value v;
    v.kind = 5;
    std::memcpy(&v.data, &d, 8);
    return v;
}
inline Value integer(int32_t i) {
    Value v;
    v.kind = 3;
    v.data = static_cast<uint32_t>(i);
    return v;
}
// The text must outlive the call.
inline Value str(const char* s) {
    Value v;
    v.kind = 6;
    v.data = reinterpret_cast<uintptr_t>(s);
    return v;
}

// Whether a pointer can be a game object (user range, 8-byte aligned).
inline bool ptrOk(uintptr_t p) { return p >= 0x10000 && p < 0x7FFFFFFF0000ull && p % 8 == 0; }
inline bool sizeOk(float v) { return v == v && v >= 1.0f && v <= 16384.0f; }

// Text the tags' font can draw (the movie embeds printable ASCII): anything else becomes '?', and UTF-8
// sequences count as one character.
inline std::string asciiName(const std::string& utf8) {
    std::string out;
    for (size_t i = 0; i < utf8.size();) {
        unsigned char c = static_cast<unsigned char>(utf8[i]);
        if (c >= 0x20 && c < 0x7F) {
            out += static_cast<char>(c);
            ++i;
            continue;
        }
        if (c >= 0x80) out += '?';
        ++i;
        while (i < utf8.size() && (static_cast<unsigned char>(utf8[i]) & 0xC0) == 0x80) ++i;
    }
    return out;
}

inline std::string distText(float metres) {
    char b[24];
    if (!(metres == metres) || metres < 0) return {};
    if (metres < 1000.0f) std::snprintf(b, sizeof b, "%.0f m", metres);
    else std::snprintf(b, sizeof b, "%.1f km", metres / 1000.0f);
    return b;
}

// ---- the game ---------------------------------------------------------------------------------------------
inline uintptr_t g_base = 0;

template <class T>
inline T rd(uintptr_t at) {
    T v;
    std::memcpy(&v, reinterpret_cast<const void*>(at), sizeof v);
    return v;
}
template <class T>
inline void wr(uintptr_t at, T v) { std::memcpy(reinterpret_cast<void*>(at), &v, sizeof v); }
template <class F>
inline F fn(const Site& s) { return reinterpret_cast<F>(g_base + s.rva); }

// Runs f holding the UI scene manager's lock, which the game holds while it advances movies.
template <class F>
inline auto uiLocked(uintptr_t mgr, F f) {
    const uintptr_t lock = mgr + scene::kMgrLock;
    fn<void (*)(uintptr_t)>(kLockEnter)(lock);
    auto r = f();
    fn<void (*)(uintptr_t)>(kLockLeave)(lock);
    return r;
}

// The size the game's own movie views are asked for (its UI resolution, not the window's): the largest
// among the manager's scenes.
inline bool uiExtent(uintptr_t mgr, float& w, float& h) {
    const uint32_t count = std::min<uint32_t>(rd<uint32_t>(mgr + scene::kMgrSceneCount), 256);
    const uintptr_t array = rd<uintptr_t>(mgr + scene::kMgrScenes);
    if (!ptrOk(array)) return false;
    bool any = false;
    for (uint32_t i = 0; i < count; ++i) {
        const uintptr_t sc = rd<uintptr_t>(array + i * 8);
        const uintptr_t vw = ptrOk(sc) ? rd<uintptr_t>(sc + scene::kView) : 0;
        if (!ptrOk(vw)) continue;
        const float vwW = rd<float>(vw + view::kExtent), vwH = rd<float>(vw + view::kExtent + 4);
        if (!sizeOk(vwW) || !sizeOk(vwH)) continue;
        if (!any || vwW * vwH > w * h) w = vwW, h = vwH;
        any = true;
    }
    return any;
}

// One movie on screen. The bytes (an uncompressed AS3 GFX) must stay where they are while it is loaded.
struct Movie {
    uintptr_t mgr = 0, view = 0, comp = 0;
    uint32_t sceneId = 0, storeSlot = 0;
    uint32_t reference[3] = {};  // {name hash, request, flags}: the view points at it
    float width = 0, height = 0;
    bool loaded = false, drawn = false;
    int unloadStage = -1;  // -1: not unloading

    // Loads the movie, hidden until show(). Empty on success, else why not (nothing is kept then). "wait: ..."
    // means the game is not ready yet: ask again later.
    std::string load(const uint8_t* bytes, size_t len, const char* name, uint32_t id) {
        const uintptr_t st = g_base + kStore;
        if (rd<uintptr_t>(st) != g_base + kStoreVtable) return "the movie store is not where this build keeps it";
        mgr = rd<uintptr_t>(g_base + kSceneMgr);
        if (!ptrOk(mgr)) return "wait: the game's interface is not up yet";
        // Every check that can refuse comes before the store slot is taken: the store has only a handful free,
        // and its slot add stops the game when it is full.
        auto find = fn<uintptr_t (*)(uintptr_t, uint32_t)>(kSceneFind);
        if (find(mgr, id) != mgr + scene::kMgrNone) return "the movie's scene already exists";
        if (rd<uint32_t>(st + store::kFreeHead) == store::kFreeHeadEmpty) return "the game's movie store is full";
        if (!uiExtent(mgr, width, height)) return "wait: the game has no movie view to take its interface size from yet";
        const uintptr_t loader = rd<uintptr_t>(st + store::kLoader);
        if (!ptrOk(loader)) return "wait: the game's movie loader is not up yet";
        const uintptr_t impl = rd<uintptr_t>(loader + store::kLoaderImpl);
        if (!ptrOk(impl)) return "wait: the game's movie loader is not up yet";

        // 1. The definition, from our bytes.
        char url[256] = {};
        fn<uintptr_t (*)(char*, uint32_t, const uint8_t*, int32_t, uint8_t, const char*)>(kMemoryUrl)(
            url, sizeof url, bytes, static_cast<int32_t>(len), 0, name);
        const uintptr_t def =
            fn<uintptr_t (*)(uintptr_t, uint32_t, const char*)>(kCreateMovie)(impl, rd<uint32_t>(loader + store::kLoaderFlags), url);
        if (!def) return "the game could not load the movie";

        // 2. In the store, under its name.
        const uint32_t hash = fn<uint32_t (*)(uint32_t, const char*)>(kHash32)(1, name);
        uint32_t slot = 0;
        fn<uintptr_t (*)(uintptr_t, uint32_t*, uint32_t, uint64_t)>(kStoreAddSlot)(st, &slot, hash, 0);
        const uintptr_t entry = fn<uintptr_t (*)(uintptr_t, uint32_t)>(kStoreEntry)(st, slot);
        if (!entry) return "the movie store had no free slot";
        wr<uintptr_t>(entry + store::kEntryMovieDef, def);
        storeSlot = slot;

        // 3. A reference that reads as loaded, and a view of it as big as the game's own views.
        reference[0] = hash;
        reference[1] = store::kRequestLoaded | (rd<uint32_t>(st + store::kModuleBase) + (slot & store::kSlotIndexMask));
        reference[2] = view::kParamsFlags;
        const ViewParams params = viewParams(hash, width, height);
        auto alloc = fn<uintptr_t (*)(size_t)>(kAlloc);
        view = alloc(view::kSize);
        if (!view) {
            releaseSlot();
            return "out of memory";
        }
        const uintptr_t pair[2] = {reinterpret_cast<uintptr_t>(reference), 0};
        fn<uintptr_t (*)(uintptr_t, const uintptr_t*, const ViewParams*)>(kViewCtor)(view, pair, &params);

        // 4. On a scene of its own, which the game advances every frame.
        const uintptr_t sc = alloc(scene::kSize);
        if (!sc) return "out of memory";  // the view and the slot stay (a few KB, once)
        fn<void (*)(uintptr_t, uintptr_t, const uint32_t*, uint8_t)>(kSceneCtor)(sc, rd<uintptr_t>(mgr + scene::kMgrCtx), &id, scene::kKindLayered);
        wr<uint32_t>(sc + scene::kLayer, scene::kLayerOverlay);
        fn<void (*)(uintptr_t, uintptr_t)>(kSceneSetView)(sc, view);
        if (!fn<bool (*)(uintptr_t, uintptr_t)>(kSceneAdd)(mgr, sc)) return "the game refused the scene";
        sceneId = id;
        loaded = true;
        return {};
    }

    // Whether the movie has run its first frame (ActionScript can be called).
    bool ready() const { return loaded && rd<uint32_t>(view + view::kState) == view::kStateReady; }

    // Puts the movie on screen, over the game's own interface. Needs ready().
    bool show() {
        if (drawn) return true;
        if (!ready()) return false;
        if (!comp) {
            comp = fn<uintptr_t (*)(size_t)>(kAlloc)(component::kSize);
            if (!comp) return false;
            fn<uintptr_t (*)(uintptr_t)>(kComponentCtor)(comp);
            wr<uintptr_t>(comp + component::kView, view);
            wr<uintptr_t>(comp + component::kCtrl, 0);
            wr<uint32_t>(comp + component::kMode, component::kModeValue);
            std::memset(reinterpret_cast<void*>(comp + component::kFlags), 0, 3);
            wr<int32_t>(comp + component::kOrder, component::kOrderOnTop);
        }
        fn<void (*)(uintptr_t, uint8_t)>(kDrawRegister)(comp, 0);
        drawn = true;
        return true;
    }

    // Takes it off the screen; it stays loaded and show() puts it back.
    void hide() {
        if (!drawn) return;
        fn<void (*)(uintptr_t)>(kDrawUnregister)(comp);
        drawn = false;
    }

    // Calls the ActionScript function at `path` ("root.playerTag"). False if the movie is not ready, its root
    // is not the AS3 root we know how to call, or the game says the call failed.
    bool invoke(const char* path, const Value* args, uint32_t n) const {
        if (!ready()) return false;
        const uintptr_t movie = rd<uintptr_t>(view + view::kMovie);
        if (!ptrOk(movie)) return false;
        const uintptr_t root = rd<uintptr_t>(movie + view::kRoot);
        if (!ptrOk(root) || rd<uintptr_t>(root) != g_base + kAs3RootVtable) return false;
        auto call = reinterpret_cast<bool (*)(uintptr_t, const char*, Value*, const Value*, uint32_t)>(rd<uintptr_t>(rd<uintptr_t>(root) + view::kVtInvoke));
        Value out;
        const bool ok = uiLocked(mgr, [&] { return call(root, path, &out, args, n); });
        if (out.kind & kValueManaged) fn<void (*)(Value*, uint64_t)>(kValueRelease)(&out, out.data);
        return ok;
    }

    // Unloads in steps: call once, then step() on later frames (about a second apart) until it says true. The
    // game's renderer can still be using the view in the frame being drawn, and doing it all at once tripped
    // the game's main-thread watchdog (VIper, 2026-11-30).
    void unload() {
        if (!loaded || unloadStage >= 0) return;
        hide();
        uiLocked(mgr, [&] {
            const uintptr_t sc = fn<uintptr_t (*)(uintptr_t, uint32_t)>(kSceneFind)(mgr, sceneId);
            if (sc && sc != mgr + scene::kMgrNone) fn<void (*)(uintptr_t, uintptr_t)>(kSceneSetView)(sc, 0);
            return 0;
        });
        unloadStage = 0;
    }
    bool step() {
        if (unloadStage < 0) return true;
        if (unloadStage == 0) {
            fn<void (*)(uint32_t)>(kSceneDestroy)(sceneId);
            if (comp) fn<void (*)(uintptr_t)>(kFree)(comp);
            comp = 0;
            unloadStage = 1;
            return false;
        }
        reinterpret_cast<void (*)(uintptr_t, uint32_t)>(rd<uintptr_t>(rd<uintptr_t>(view)))(view, 1);
        releaseSlot();
        *this = Movie{};
        return true;
    }

    void releaseSlot() {
        const uintptr_t st = g_base + kStore;
        reinterpret_cast<void (*)(uintptr_t, uint32_t)>(rd<uintptr_t>(rd<uintptr_t>(st) + store::kVtReleaseSlot))(st, storeSlot);
    }
};

// ---- name tags --------------------------------------------------------------------------------------------
// One movie (client/gfx/tags.gfx, ReVIved-MP's) with a label per player: root.playerTag(id, name, distance,
// x, y, mode, angle, scale, alpha, depth, colour), x and y in the game's interface pixels; mode 0 removes it.
namespace tags {

constexpr uint32_t kSceneId = 0x56494D50;  // "VIMP"
inline void (*g_log)(const char* line) = nullptr;
inline void say(const char* fmt, const char* a = "") {
    if (!g_log) return;
    char b[240];
    std::snprintf(b, sizeof b, fmt, a);
    g_log(b);
}

enum State { kNew, kOff, kWaiting, kLoaded, kShown };
inline State g_state = kNew;
inline Movie g_movie;
inline const uint8_t* g_bytes = nullptr;
inline size_t g_len = 0;
inline uint64_t g_next = 0;  // when to try or step again
inline int g_tries = 0;
inline std::set<int> g_labels, g_seen;
inline bool g_failedCall = false;

// Once: the checks. `bytes` is the movie (kept by the caller for good).
inline void init(uintptr_t base, uint32_t build, ReadFn read, const uint8_t* bytes, size_t len) {
    if (g_state != kNew) return;
    g_state = kOff;
    if (!bytes || len < 16 || std::memcmp(bytes, "GFX", 3) != 0) {
        say("native tags: off: the movie is not inside this vimp.asi: the overlay's tags are used");
        return;
    }
    const std::string why = check(base, build, read);
    if (!why.empty()) {
        say("native tags: off: %s: the overlay's tags are used (docs/ENGINE-ADDRESSES.md)", why.c_str());
        return;
    }
    g_base = base;
    g_bytes = bytes;
    g_len = len;
    g_state = kWaiting;
    say("native tags: every address matches this build: loading the movie when the game's interface is up");
}

// Whether the movie draws the tags this frame (else the caller draws its own). `want`: native_tags is on and
// tags are shown at all. Turning it off takes the movie off the screen but leaves it loaded for the next time,
// so a store slot is never taken twice.
inline bool frame(bool want, uint64_t now) {
    g_seen.clear();
    switch (g_state) {
        case kNew:
        case kOff:
            return false;
        case kWaiting: {
            if (!want || now < g_next) return false;
            g_next = now + 2000;
            const std::string why = g_movie.load(g_bytes, g_len, "vimp_player_tags", kSceneId);
            if (why.empty()) {
                g_state = kLoaded;
                say("native tags: movie loaded, waiting for its first frame");
            } else if (why.rfind("wait: ", 0) == 0) {
                if (++g_tries == 1 || g_tries % 30 == 0) say("native tags: %s", why.c_str() + 6);
            } else {
                g_state = kOff;
                say("native tags: off: %s: the overlay's tags are used", why.c_str());
            }
            return false;
        }
        case kLoaded:
            if (!want || !g_movie.ready()) return false;
            if (!g_movie.show()) return false;
            g_state = kShown;
            say("native tags: on screen");
            return true;
        case kShown:
            if (!want) {
                g_movie.hide();  // its labels stay inside; end() removes the stale ones when it is back
                return false;
            }
            return g_movie.drawn || g_movie.show();
    }
    return false;
}

// One player's label this frame (only when frame() said true). sx, sy: 0..1 of the picture.
inline void put(int id, const std::string& name, float metres, float sx, float sy, float scale, float alpha, uint32_t rgb) {
    const std::string n = asciiName(name), d = distText(metres);
    const Value a[11] = {integer(id),
                         str(n.c_str()),
                         str(d.c_str()),
                         num(sx * g_movie.width),
                         num(sy * g_movie.height),
                         integer(1),  // over the head
                         num(0),
                         num(scale),
                         num(alpha),
                         num(-static_cast<double>(metres)),  // nearer on top
                         integer(static_cast<int32_t>(rgb & 0xFFFFFF))};
    if (g_movie.invoke("root.playerTag", a, 11)) {
        g_labels.insert(id);
        g_seen.insert(id);
    } else if (!g_failedCall) {
        g_failedCall = true;
        say("native tags: the movie refused a playerTag call (said once)");
    }
}

// After the frame's put calls: removes the labels of players not put this frame.
inline void end() {
    for (auto it = g_labels.begin(); it != g_labels.end();) {
        if (g_seen.count(*it)) {
            ++it;
            continue;
        }
        const Value a[11] = {integer(*it), str(""), str(""), num(0), num(0), integer(0), num(0), num(1), num(1), num(0), integer(0)};
        it = g_movie.invoke("root.playerTag", a, 11) ? g_labels.erase(it) : std::next(it);
    }
}

}  // namespace tags
}  // namespace gfx
