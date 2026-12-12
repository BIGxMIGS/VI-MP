// fpcam_test: first person's toggle, eye and forward step (fpcam.h), no game.
#include "fpcam.h"

#include <cmath>
#include <cstdio>

static int g_failed = 0, g_checks = 0;
static void check(bool ok, const char* what) {
    ++g_checks;
    if (!ok) {
        ++g_failed;
        std::printf("FAILED: %s\n", what);
    }
}

static bool near(float a, float b) { return std::fabs(a - b) < 1e-3f; }

int main() {
    using namespace fpcam;
    State s;
    check(decide(s, false, true) == NONE && !s.active, "nothing pressed: nothing");
    check(decide(s, true, true) == MAKE && s.want && s.active, "pressed: made");
    check(decide(s, false, true) == NONE && s.active, "held on");
    check(decide(s, false, false) == DROP && s.want && !s.active, "cannot show (dead, chat): dropped, still wanted");
    check(decide(s, false, false) == NONE, "and stays dropped");
    check(decide(s, false, true) == MAKE && s.active, "can again: made again");
    check(decide(s, true, true) == DROP && !s.want && !s.active, "pressed again: off");
    check(decide(s, false, true) == NONE, "off stays off");
    check(decide(s, true, false) == NONE && s.want && !s.active, "pressed while it cannot show: wanted, not made");
    check(decide(s, false, true) == MAKE, "made once it can");

    float ped[3] = {10, 20, 5}, out[3];
    float bone[3] = {10.1f, 20.0f, 5.7f};
    check(eye(ped, true, bone, 0.6f, out) && near(out[2], 5.7f), "the head bone near the ped: used");
    float far[3] = {40, 20, 5.7f};
    check(!eye(ped, true, far, 0.6f, out) && near(out[0], 10) && near(out[2], 5.6f), "a bone 30 m off: the height");
    float below[3] = {10, 20, 4.0f};
    check(!eye(ped, true, below, 0.6f, out) && near(out[2], 5.6f), "a bone below the ped: the height");
    float nan[3] = {NAN, 20, 5};
    check(!eye(ped, true, nan, 0.6f, out), "a bone not a number: the height");
    check(!eye(ped, false, bone, 0.65f, out) && near(out[2], 5.65f), "no bone: the height");

    float cam[3] = {10, 16, 7}, at[3] = {10, 20, 5.7f};
    forwardOf(cam, at, 0.12f);
    check(near(at[0], 10) && near(at[1], 20.12f) && near(at[2], 5.7f), "forward along the camera's view, level");
    float same[3] = {at[0], at[1], 9.0f};  // straight above the eye: no level direction
    forwardOf(same, at, 0.12f);
    check(near(at[1], 20.12f), "a camera on the eye: not moved");

    check(joaat("SKEL_Head") == joaat("skel_head"), "bone names: any case");
    check(joaat("gun_muzzle") == 0x614C6A44u, "joaat as the game's (gun_muzzle)");

    std::printf("fpcam_test: %d checks, %d failed\n", g_checks, g_failed);
    return g_failed ? 1 : 0;
}
