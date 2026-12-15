// gfx.h without the game: the address checks against a made-up image, and the layouts the game reads.
#include <cstdio>
#include <cmath>
#include <cstddef>
#include <map>

#include "gfx.h"

static int failed = 0;
#define CHECK(x)                                            \
    do {                                                    \
        const bool ok = (x);                                \
        std::printf("%s %s\n", ok ? "ok  " : "FAIL", #x);   \
        if (!ok) ++failed;                                  \
    } while (0)

// A sparse image: only the bytes the checks read.
static std::map<uintptr_t, uint8_t> g_image;
static const uintptr_t kBase = 0x7FF600000000ull;
static bool readImage(uintptr_t at, void* out, size_t n) {
    for (size_t i = 0; i < n; ++i) {
        auto f = g_image.find(at + i);
        if (f == g_image.end()) return false;
        static_cast<uint8_t*>(out)[i] = f->second;
    }
    return true;
}
static void plant() {
    g_image.clear();
    for (const gfx::Site* s : gfx::kSites)
        for (size_t i = 0; i < s->n; ++i) g_image[kBase + s->rva + i] = s->bytes[i];
    for (const gfx::Slot& s : gfx::kSlots) {
        const uint64_t target = kBase + s.target;
        for (size_t i = 0; i < 8; ++i) g_image[kBase + s.vtable + s.offset + i] = static_cast<uint8_t>(target >> (8 * i));
    }
}

int main() {
    plant();
    CHECK(gfx::check(kBase, gfx::kBuild, readImage).empty());
    CHECK(gfx::check(0, gfx::kBuild, readImage) == "no game image");
    CHECK(gfx::check(kBase, gfx::kBuild + 1, readImage).find("game build") == 0);
    // One changed byte in one function turns it all off, and says which.
    g_image[kBase + gfx::kSceneAdd.rva + 5] ^= 1;
    CHECK(gfx::check(kBase, gfx::kBuild, readImage).find("UI_SCENE_ADD") == 0);
    plant();
    g_image.erase(kBase + gfx::kFree.rva);  // not readable
    CHECK(gfx::check(kBase, gfx::kBuild, readImage).find("GAME_FREE") == 0);
    plant();
    g_image[kBase + gfx::kAs3RootVtable + 456] ^= 0x10;  // another function in the slot
    CHECK(gfx::check(kBase, gfx::kBuild, readImage).find("AS3Root::Invoke") == 0);
    // No two sites share an address, and each signature has bytes.
    bool distinct = true;
    for (const gfx::Site* a : gfx::kSites)
        for (const gfx::Site* b : gfx::kSites) distinct = distinct && (a == b || a->rva != b->rva) && a->n > 0 && a->n <= 24;
    CHECK(distinct);

    // The view request asks for the game's interface size, at the origin.
    const gfx::ViewParams p = gfx::viewParams(0xDEADBEEF, 3840.0f, 2160.0f);
    auto f32at = [&](size_t at) { float v; std::memcpy(&v, p.b + at, 4); return v; };
    auto u32at = [&](size_t at) { uint32_t v; std::memcpy(&v, p.b + at, 4); return v; };
    CHECK(reinterpret_cast<uintptr_t>(&p) % 16 == 0);
    CHECK(sizeof p.b == 52);
    CHECK(f32at(16) == 3840.0f && f32at(20) == 2160.0f && f32at(24) == 3840.0f && f32at(28) == 2160.0f);
    CHECK(u32at(32) == 0xDEADBEEF && u32at(36) == (6u | 0x80u));
    CHECK(u32at(40) == 0 && u32at(44) == 1 && u32at(48) == 1);
    bool origin = true;
    for (size_t i = 0; i < 16; ++i) origin = origin && p.b[i] == 0;
    CHECK(origin);

    // Values as the game lays them out.
    gfx::Value v = gfx::num(1.5);
    double d = 0;
    std::memcpy(&d, &v.data, 8);
    CHECK(v.kind == 5 && d == 1.5 && v.managed[0] == ~0ull && v.managed[1] == ~0ull && v.object == 0);
    CHECK(offsetof(gfx::Value, kind) == 24 && offsetof(gfx::Value, data) == 32);
    v = gfx::integer(-2);
    CHECK(v.kind == 3 && v.data == 0xFFFFFFFEull);
    const char* text = "Alex";
    v = gfx::str(text);
    CHECK(v.kind == 6 && v.data == reinterpret_cast<uintptr_t>(text));

    CHECK(gfx::ptrOk(0x7FF612345678ull) && !gfx::ptrOk(0) && !gfx::ptrOk(0x1234) && !gfx::ptrOk(0x7FF612345679ull));
    CHECK(gfx::sizeOk(1920.0f) && !gfx::sizeOk(0.0f) && !gfx::sizeOk(1e9f) && !gfx::sizeOk(std::nanf("")));
    CHECK(gfx::asciiName("Alex_99") == "Alex_99");
    CHECK(gfx::asciiName("Jos\xC3\xA9 \xF0\x9F\x98\x80!") == "Jos? ?!");
    CHECK(gfx::asciiName("a\tb\n") == "ab");
    CHECK(gfx::distText(12.4f) == "12 m" && gfx::distText(1530.0f) == "1.5 km" && gfx::distText(-1.0f).empty());

    // Off until init, and init with a wrong build stays off without touching the game.
    CHECK(!gfx::tags::frame(true, 1000));
    static const uint8_t movie[16] = {'G', 'F', 'X', 10};
    gfx::tags::init(kBase, gfx::kBuild + 1, readImage, movie, sizeof movie);
    CHECK(gfx::tags::g_state == gfx::tags::kOff && !gfx::tags::frame(true, 2000));

    std::printf(failed ? "%d FAILED\n" : "all passed\n", failed);
    return failed ? 1 : 0;
}
