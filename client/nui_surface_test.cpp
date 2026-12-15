// nui_surface_test: in-game pages without the game or the helper (nui_surface.h): the picture's triple buffer and
// changed rectangles, the input ring, which messages a page with the focus takes, and the page's cursor.
#include "nui_surface.h"

#include <cstdio>
#include <vector>

static int g_failed = 0, g_checks = 0;
static void check(bool ok, const char* what) {
    ++g_checks;
    if (!ok) {
        ++g_failed;
        std::printf("FAILED: %s\n", what);
    }
}

using namespace nuisurf;

// The helper's side of the triple buffer (cli/src/nui_surface.rs, Publisher), to drive take() with.
struct Writer {
    uint32_t back = 0;
    Rect carried;
    static Rect unite(Rect a, Rect b) {
        if (a.empty()) return b;
        if (b.empty()) return a;
        return Rect{std::min(a.left, b.left), std::min(a.top, b.top), std::max(a.right, b.right), std::max(a.bottom, b.bottom)};
    }
    void publish(std::atomic<uint32_t>& middle, Rect changed, Rect* dirty) {
        const bool pending = (middle.load() & kFresh) != 0;
        const Rect r = pending ? unite(carried, changed) : changed;
        dirty[back] = r;
        const uint32_t prev = middle.exchange(back | kFresh);
        carried = r;
        back = prev & 3;
    }
};

int main() {
    {
        // The section's layout is the helper's.
        check(surfaceBytes(1920, 1080) == 4096 + 3ull * 1920 * 1080 * 4, "three slots after a 4 KB header");
        check(slotOffset(2, 1280, 720) == 4096 + 2ull * 1280 * 720 * 4, "slot 2's offset");
        check(slotOffset(1, 7, 3) % 4 == 0, "a slot starts on a DWORD (CreateDIBSection's offset)");
    }
    {
        std::atomic<uint32_t> middle{1};
        uint32_t front = 2;
        Writer w;
        Rect dirty[3];
        check(take(middle, front) == -1, "nothing published: nothing to show");
        w.publish(middle, Rect{0, 0, 10, 10}, dirty);
        const int s1 = take(middle, front);
        check(s1 == 0, "the first picture is in slot 0");
        check(take(middle, front) == -1, "taken once: nothing new");
        // Two pictures before the reader looks: it gets the newest, with both changes.
        w.publish(middle, Rect{100, 100, 110, 110}, dirty);
        w.publish(middle, Rect{200, 5, 201, 6}, dirty);
        const int s2 = take(middle, front);
        check(s2 >= 0 && s2 != static_cast<int>(w.back), "never the slot being written");
        check(s2 >= 0 && dirty[s2].left == 100 && dirty[s2].top == 5 && dirty[s2].right == 201 && dirty[s2].bottom == 110,
              "a skipped picture's change is in the next one's rectangle");
        // Many rounds: the three slots stay three.
        bool ok = true;
        for (int i = 0; i < 100; ++i) {
            w.publish(middle, Rect{i, i, i + 1, i + 1}, dirty);
            if (i % 3) {
                const int s = take(middle, front);
                const uint32_t m = middle.load() & 3;
                ok &= s >= 0 && static_cast<uint32_t>(s) != w.back && m != w.back && static_cast<uint32_t>(s) != m;
            }
        }
        check(ok, "reader, writer and middle always hold three different slots");
    }
    {
        Rect r = clampDirty(Rect{-5, 10, 5000, 20}, 1920, 1080);
        check(r.left == 0 && r.right == 1920 && r.top == 10 && r.bottom == 20, "a rectangle is cut to the picture");
        r = clampDirty(Rect{50, 50, 10, 10}, 640, 480);
        check(r.left == 0 && r.right == 640 && r.bottom == 480, "a broken rectangle means the whole picture");
    }
    {
        // The ring: 4 events, wrapping, full.
        std::vector<uint8_t> ring(kInOffEvents + 4 * kEventBytes);
        const uint32_t cap = 4;
        std::memcpy(ring.data() + kInOffCapacity, &cap, 4);
        const uint32_t start = 0xFFFFFFFEu;  // about to wrap
        std::memcpy(ring.data() + kInOffHead, &start, 4);
        std::memcpy(ring.data() + kInOffTail, &start, 4);
        Event e;
        e.kind = EV_CHAR;
        bool all = true;
        for (uint32_t i = 0; i < 4; ++i) e.a = 'a' + i, all &= push(ring.data(), e);
        check(all, "four events fit");
        e.a = 'z';
        check(!push(ring.data(), e), "the fifth does not");
        uint32_t dropped = 0, head = 0;
        std::memcpy(&dropped, ring.data() + kInOffDropped, 4);
        std::memcpy(&head, ring.data() + kInOffHead, 4);
        check(dropped == 1 && head == 2, "dropped counted; the head wrapped");
        Event got;
        std::memcpy(&got, ring.data() + kInOffEvents + (0xFFFFFFFFu & 3) * kEventBytes, kEventBytes);
        check(got.a == 'b', "the second event sits at slot (start + 1) & 3");
        // The event's bytes are the helper's: u8 kind, u8 flags, u16 mods, u32 a, i32 x, i32 y.
        Event k;
        k.kind = EV_WHEEL;
        k.flags = 1;
        k.mods = 0x0102;
        k.a = static_cast<uint32_t>(-240);
        k.x = -5;
        k.y = 1080;
        uint8_t b[16];
        std::memcpy(b, &k, 16);
        const uint8_t want[16] = {7, 1, 0x02, 0x01, 0x10, 0xFF, 0xFF, 0xFF, 0xFB, 0xFF, 0xFF, 0xFF, 0x38, 0x04, 0, 0};
        check(std::memcmp(b, want, 16) == 0, "event bytes as cli/src/nui_surface.rs reads them");
        // A ring with a broken capacity takes nothing.
        std::vector<uint8_t> bad(kInOffEvents + 64);
        const uint32_t three = 3;
        std::memcpy(bad.data() + kInOffCapacity, &three, 4);
        check(!push(bad.data(), e), "a capacity that is not a power of two: nothing written");
    }
    {
        const Focus none{}, kb{true, false, false}, kbKeep{true, false, true}, cursor{false, true, false}, both{true, true, false};
        check(route(WM_KEYDOWN, 'A', none, false) == Route::Pass, "no focus: keys are the game's");
        check(route(WM_KEYDOWN, 'A', kb, false) == Route::Take, "keyboard focus: the page takes keys");
        check(route(WM_KEYDOWN, 'A', kbKeep, false) == Route::Take, "keepInput: still the page's (the game reads its own)");
        check(route(WM_SYSKEYDOWN, VK_F4, kb, false) == Route::Pass, "Alt+F4 still reaches the game's window");
        check(route(WM_KEYUP, 'A', none, true) == Route::Forward, "a key the page saw go down: its up goes there too");
        check(route(WM_KEYUP, 'A', none, false) == Route::Pass, "an up of a key the page never saw: the game's");
        check(route(WM_CHAR, 'a', kb, false) == Route::Take, "characters go to the page");
        check(route(WM_DEADCHAR, '^', kb, false) == Route::Drop, "a dead key's half goes nowhere");
        check(route(WM_SYSCHAR, 'f', kb, false) == Route::Drop, "Alt+key's character is not text");
        check(route(WM_CHAR, 'a', cursor, false) == Route::Pass, "cursor-only focus: characters stay the game's");
        check(route(WM_MOUSEMOVE, 0, kb, false) == Route::Pass, "keyboard-only focus: the mouse stays the game's");
        check(route(WM_LBUTTONDOWN, 0, cursor, false) == Route::Take, "cursor focus: the page takes clicks");
        check(route(WM_MOUSEWHEEL, 0, both, false) == Route::Take, "and the wheel");
        check(route(WM_XBUTTONUP, 0, cursor, false) == Route::Take, "and the side buttons");
        check(route(WM_TIMER, 0, both, false) == Route::Pass, "other messages are never touched");
        check(takeRaw(true, cursor) && !takeRaw(true, Focus{false, true, true}), "raw mouse: held back unless keepInput");
        check(takeRaw(false, kb) && !takeRaw(false, kbKeep) && !takeRaw(false, cursor), "raw keyboard: only with the keyboard");
    }
    {
        // WM_KEYDOWN's lParam: repeat count 1, scan 0x1E, extended, previous state down.
        const LPARAM lp = 1 | (0x1E << 16) | (1 << 24) | (1 << 30);
        check(keyBits('A', lp) == (0x41u | 0x1Eu << 8 | 1u << 16 | 1u << 17), "vk, scan, extended and repeat");
        check(buttonOf(WM_RBUTTONDBLCLK, 0) == 1 && buttonOf(WM_MBUTTONUP, 0) == 2, "right and middle");
        check(buttonOf(WM_XBUTTONDOWN, MAKEWPARAM(0, XBUTTON2)) == 4 && buttonOf(WM_XBUTTONDOWN, MAKEWPARAM(0, XBUTTON1)) == 3,
              "back and forward");
        check(isButtonDown(WM_LBUTTONDBLCLK) && isButtonUp(WM_XBUTTONUP) && !isButtonDown(WM_MOUSEWHEEL), "down, up");
    }
    {
        Cursor c;
        c.size(1920, 1080);
        c.absolute(100, 200);
        check(c.x == 100 && c.y == 200, "absolute: Windows' cursor");
        check(!c.step(10, 10) && c.x == 100, "absolute: raw steps do not move it");
        c.absolute(5000, -3);
        check(c.x == 1919 && c.y == 0, "kept inside the client area");
        c.relative = true;
        c.center();
        check(c.x == 960 && c.y == 540, "relative starts in the middle");
        c.absolute(0, 0);
        check(c.x == 960, "relative: a pinned Windows cursor is ignored");
        check(c.step(-1000, 25) && c.x == 0 && c.y == 565, "relative: raw steps, clamped");
        c.place(0.5f, 1.0f);
        check(c.x == 960 && c.y == 1079, "SetCursorLocation's 0..1");
        c.size(800, 600);
        check(c.x == 799 && c.y == 599, "a smaller window pulls it in");
    }
    {
        std::vector<uint32_t> px(32 * 32);
        drawArrow(px.data(), 32, 32);
        check(px[0] == 0xFF000000u && px[2 * 32 + 1] == 0xFFFFFFFFu && px[31] == 0 && px[31 * 32 + 31] == 0,
              "the arrow: black edge, white fill, clear around");
    }
    std::printf("%d checks, %d failed\n", g_checks, g_failed);
    return g_failed ? 1 : 0;
}
