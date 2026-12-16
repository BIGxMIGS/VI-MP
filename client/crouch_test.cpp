// crouch_test: crouching told by the head's height (crouch.h), no game.
#include "crouch.h"

#include <cstdio>

static int g_checks = 0, g_failed = 0;
static void check(bool ok, const char* what) {
    ++g_checks;
    if (!ok) {
        ++g_failed;
        std::printf("FAIL: %s\n", what);
    }
}

int main() {
    using crouch::Head;
    {
        Head h;
        uint64_t t = 1000;
        bool any = false;
        for (int i = 0; i < 300; ++i, t += 16) any |= h.step(0.65f + (i % 7) * 0.01f, true, t);  // walking: the head bobs
        check(!any, "a walk's bob is not a crouch");
        check(h.have && h.stand >= 0.7f, "standing height learned from the highest");
    }
    {
        Head h;
        uint64_t t = 1000;
        for (int i = 0; i < 60; ++i, t += 16) h.step(0.70f, true, t);
        check(!h.step(0.30f, true, t), "the first low frame waits");
        t += 100;
        check(!h.step(0.30f, true, t), "still within the hold");
        t += 60;
        check(h.step(0.30f, true, t), "held low: crouched");
        bool still = true;
        for (int i = 0; i < 3000; ++i, t += 16) still &= h.step(0.30f, true, t);
        check(still, "a long crouch stays a crouch (standing height not dragged down)");
        t += 16;
        check(h.step(0.50f, true, t), "half up is still crouched");
        t += 16;
        check(!h.step(0.68f, true, t), "standing again");
    }
    {
        Head h;
        uint64_t t = 1000;
        for (int i = 0; i < 60; ++i, t += 16) h.step(0.70f, true, t);
        h.step(0.30f, true, t);
        t += 100;
        check(!h.step(0.70f, true, t), "a landing's dip shorter than the hold is not a crouch");
        t += 200;
        check(!h.step(0.30f, true, t), "the hold starts again");
    }
    {
        Head h;
        uint64_t t = 1000;
        for (int i = 0; i < 60; ++i, t += 16) h.step(0.70f, true, t);
        h.step(0.30f, true, t);
        t += 200;
        check(h.step(0.30f, true, t), "crouched");
        t += 16;
        check(!h.step(0.30f, false, t), "not on foot (a vehicle, a jump): never crouched");
        t += 16;
        check(!h.step(0.0f, true, t), "no head bone (0): not crouched");
        check(!h.step(3.0f, true, t), "a bad read: not crouched");
    }
    {
        Head h;
        uint64_t t = 1000;
        for (int i = 0; i < 60; ++i, t += 16) h.step(0.70f, true, t);
        for (int i = 0; i < 2000; ++i, t += 16) h.step(0.62f, true, t);  // a lower stance (a slope, an outfit)
        check(h.stand < 0.66f, "standing height follows a lower stance while standing");
        bool any = false;
        for (int i = 0; i < 100; ++i, t += 16) any |= h.step(0.62f, true, t);
        check(!any, "and that stance is not a crouch");
    }
    {
        Head h;
        uint64_t t = 1000;
        for (int i = 0; i < 60; ++i, t += 16) h.step(0.70f, true, t);
        h.step(0.50f, true, t, 0.15f);
        t += 200;
        check(h.step(0.50f, true, t, 0.15f), "duck_drop_m sets how far below counts");
    }
    {
        Head h;
        uint64_t t = 1000;
        for (int i = 0; i < 60; ++i, t += 16) h.step(0.53f, true, t);
        for (int i = 0; i < 260; ++i, t += 16) h.step(0.81f, true, t);
        bool stuck = true;
        for (int i = 0; i < 1000; ++i, t += 16) {
            bool c = h.step(0.50f, true, t);
            if (i > 20) stuck &= c;
        }
        check(stuck, "a truck's cab climbed into taken as on foot: standing reads as a crouch for good");
    }
    {
        Head h;
        uint64_t t = 1000;
        for (int i = 0; i < 60; ++i, t += 16) h.step(0.53f, true, t);
        for (int i = 0; i < 260; ++i, t += 16) h.step(0.81f, false, t);
        check(h.stand < 0.55f, "getting into a truck (not on foot): its cab is not a standing height");
        bool any = false;
        for (int i = 0; i < 1000; ++i, t += 16) any |= h.step(0.50f, true, t);
        check(!any, "standing after the truck is not a crouch");
    }
    {
        Head h;
        uint64_t t = 1000;
        for (int i = 0; i < 60; ++i, t += 16) h.step(0.50f, true, t);
        for (int i = 0; i < 40; ++i, t += 16) h.step(0.90f, true, t);
        check(h.stand < 0.62f, "a punch thrown running lifts the head for a moment: not a standing height");
        bool any = false;
        for (int i = 0; i < 1000; ++i, t += 16) any |= h.step(0.50f, true, t);
        check(!any, "standing after the punch is not a crouch");
    }
    {
        Head h;
        uint64_t t = 1000;
        for (int i = 0; i < 60; ++i, t += 16) h.step(0.50f, true, t);
        for (int k = 0; k < 20; ++k) {
            for (int i = 0; i < 30; ++i, t += 16) h.step(0.90f, true, t);
            for (int i = 0; i < 20; ++i, t += 16) h.step(0.50f, true, t);
        }
        bool any = false;
        for (int i = 0; i < 100; ++i, t += 16) any |= h.step(0.50f, true, t);
        check(!any, "a fight's punches one after another do not add up to a crouch");
        bool down = false;
        for (int i = 0; i < 30; ++i, t += 16) down = h.step(0.20f, true, t);
        check(down, "after the fight a crouch is still a crouch");
        bool up = true;
        for (int i = 0; i < 30; ++i, t += 16) up = h.step(0.50f, true, t);
        check(!up, "and standing up from it is up");
    }
    {
        Head h;
        uint64_t t = 1000;
        for (int i = 0; i < 60; ++i, t += 16) h.step(0.50f, true, t);
        for (int i = 0; i < 250; ++i, t += 16) h.step(0.80f, true, t);
        check(h.stand > 0.79f, "a taller stance that lasts (another model) is learned");
        h.step(0.45f, true, t += 16);
        t += 200;
        check(h.step(0.45f, true, t), "and a crouch is told from it");
    }
    {
        using crouch::Toggle;
        Toggle c;
        uint64_t t = 1000;
        check(!c.step(false, true, false, 0, t), "no tap: up");
        check(c.step(true, true, false, 0, t += 16), "a tap on foot: crouched");
        check(c.step(false, true, false, 1.0f, t += 500), "stays crouched while walking");
        check(!c.step(true, true, false, 0.5f, t += 16), "a second tap: up");
        c.step(true, true, false, 0, t += 16);
        check(!c.step(false, true, true, 4.0f, t += 16), "sprinting off stands it up");
        c.step(true, true, false, 0, t += 16);
        check(!c.step(false, false, false, 0, t += 16), "a jump (not on foot) ends it");
        check(!c.step(false, true, false, 0, t += 16), "and it stays up after landing");
        c.step(true, true, false, 0, t += 16);
        check(c.step(false, true, false, 0, t += 300, true, false), "head known, not low yet: still crouched before the check");
        check(!c.step(false, true, false, 0, t += 700, true, false), "head never went low: dropped");
        check(c.dropped == 1, "dropped once");
        check(c.step(false, true, false, 0, t += 16, true, true), "the head low counts on its own");
        check(c.taps == 5, "taps counted");
    }
    std::printf("crouch_test: %d checks, %d failed\n", g_checks, g_failed);
    return g_failed ? 1 : 0;
}
