// First person: a key (first_person_key, V by default) puts our view in our ped's head and back. Included by
// vimp.cpp after settings.h; the part with no game in it is fpcam.h.
//
// The game has no first-person view mode to switch to by script (no SET_FOLLOW_PED_CAM_VIEW_MODE in its natives),
// so this is a script camera (DEFAULT_SCRIPTED_CAMERA, made and rendered as top_cam's way 1, the one that took the
// screen here): every frame at our head (the head bone, else our position and first_person_height), a little forward
// (first_person_forward), turned as the game's own camera is turned. The game's camera still follows the mouse and
// the pad underneath, so walking, turning and aiming go as in third person; only what is drawn changes.
//
// It gives the screen back while it cannot be shown (not in the world, dead, top_cam on, the chat or the settings
// menu open) and comes back after, until the key is pressed again. The overlay shows the key, lit while on
// (first_person_hint). first_person=0: no key, no camera.
//
// Log lines start "first person:". VI:MP's own.
#pragma once

#include "fpcam.h"

namespace firstperson {

fpcam::State g_state;
int g_cam = 0;
int g_bone = -2;            // the head bone's index on our ped: -2 not looked for yet, -1 none found
Ped g_boneOf{};            // which ped the bone index is of (a new ped after a respawn: looked for again)
const char* g_boneName = "";
uint64_t g_madeAt = 0;      // when the camera was made (the 5 s check)
bool g_checked = false;
float g_rotAtMake[3] = {};

// The head bone of our ped, looked for by name (guarded: a native that faults gives none).
int headBone(Ped me) {
    static const char* kNames[] = {"SKEL_Head", "head", "Head", "skel_head_bone"};
    __try {
        if (!nativeExists(aimsync::kBoneIndexByName) || !nativeExists(aimsync::kBonePosition)) return -1;
        for (const char* n : kNames) {
            int b = vh::invoke<int>(aimsync::kBoneIndexByName, me, static_cast<int>(fpcam::joaat(n)));
            if (b >= 0) {
                g_boneName = n;
                return b;
            }
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) {
    }
    return -1;
}

bool bonePos(Ped me, int bone, float out[3]) {
    __try {
        Vector3 b = vh::invoke<Vector3>(aimsync::kBonePosition, me, bone);
        out[0] = b.x;
        out[1] = b.y;
        out[2] = b.z;
        return !(b.x == 0 && b.y == 0 && b.z == 0);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

void drop() {
    if (!g_cam) return;
    CAM::RENDER_SCRIPT_CAMS(FALSE, FALSE, 0, TRUE, FALSE, 0);
    CAM::SET_CAM_ACTIVE(g_cam, FALSE);
    CAM::DESTROY_CAM(g_cam, FALSE);
    g_cam = 0;
}

// Where the eye is now (and whether the head bone gave it).
bool eyeNow(Ped me, float out[3]) {
    if (g_bone == -2 || g_boneOf != me) {
        g_boneOf = me;
        g_bone = headBone(me);
        if (g_bone >= 0) logf("first person: the eye is our ped's head bone (%s, index %d)", g_boneName, g_bone);
        else logf("first person: no head bone found on our ped: the eye is %.2f m over its position (first_person_height)",
                  g_cfg.firstPersonHeight);
    }
    Vector3 p = ENTITY::GET_ENTITY_COORDS(me, FALSE);
    float ped[3] = {p.x, p.y, p.z}, bone[3] = {0, 0, 0};
    bool have = g_bone >= 0 && bonePos(me, g_bone, bone);
    return fpcam::eye(ped, have, bone, g_cfg.firstPersonHeight, out);
}

// Every frame, after the overlay: the key, the camera, and the key's hint beside the connection badge.
void step(Ped me, uint64_t now) {
    if (!g_cfg.firstPerson) return;
    static bool said = false;
    if (!said) {
        said = true;
        logf("first person: key %s turns it on and off (first_person=0: none)", settings::keyName(g_cfg.firstPersonKey).c_str());
    }
    static bool wasDown = false;
    bool down = gameInFront() && (GetAsyncKeyState(g_cfg.firstPersonKey) & 0x8000) != 0;
    bool pressed = down && !wasDown && !ui::g_typing && !ui::g_menuOpen;
    wasDown = down;
    bool alive = me.valid() && !ENTITY::IS_ENTITY_DEAD(me);
    bool can = alive && g_myId >= 0 && g_cfg.topCam <= 0 && !ui::g_typing && !ui::g_menuOpen;
    bool wanted = g_state.want;
    switch (fpcam::decide(g_state, pressed, can)) {
    case fpcam::MAKE: {
        float at[3];
        eyeNow(me, at);
        Vector3 rot = CAM::GET_GAMEPLAY_CAM_ROT(2);
        g_cam = CAM::CREATE_CAMERA_WITH_PARAMS(0x019286A9u, vec(at[0], at[1], at[2]), rot, g_cfg.firstPersonFov, FALSE, 2);
        if (!g_cam) {
            logf("first person: the game made no camera: off");
            g_state = fpcam::State{};
            break;
        }
        CAM::SET_CAM_ACTIVE(g_cam, TRUE);
        CAM::RENDER_SCRIPT_CAMS(TRUE, FALSE, 0, TRUE, FALSE, 0);
        logf("first person: on (camera %d, fov %.0f; the game's camera turned %.3f %.3f %.3f)", g_cam, g_cfg.firstPersonFov, rot.x,
             rot.y, rot.z);
        g_madeAt = now;
        g_checked = false;
        g_rotAtMake[0] = rot.x;
        g_rotAtMake[1] = rot.y;
        g_rotAtMake[2] = rot.z;
        break;
    }
    case fpcam::DROP:
        drop();
        logf("first person: %s", g_state.want ? "the game's camera while it cannot show (back after)" : "off");
        break;
    default:
        if (pressed && !g_state.want && wanted) logf("first person: off");
        break;
    }
    if (g_cam && g_state.active) {
        float at[3];
        eyeNow(me, at);
        Vector3 gc = CAM::GET_GAMEPLAY_CAM_COORD();
        float camAt[3] = {gc.x, gc.y, gc.z};
        fpcam::forwardOf(camAt, at, g_cfg.firstPersonForward);
        CAM::RENDER_SCRIPT_CAMS(TRUE, FALSE, 0, TRUE, FALSE, 0);  // top_cam's way 1: again every frame
        CAM::SET_CAM_COORD(g_cam, vec(at[0], at[1], at[2]), FALSE);
        CAM::SET_CAM_ROT(g_cam, CAM::GET_GAMEPLAY_CAM_ROT(2), 2, FALSE);
        CAM::SET_CAM_FOV(g_cam, g_cfg.firstPersonFov);
        CAM::SET_CAM_NEAR_CLIP(g_cam, 0.05f);
        // Once, 5 s after it is on: does the game's camera still turn under ours (the mouse and the pad), and is ours
        // the one drawn? Said in the log for the first test in game.
        if (!g_checked && now - g_madeAt > 5000) {
            g_checked = true;
            Vector3 r = CAM::GET_GAMEPLAY_CAM_ROT(2);
            Vector3 fc = CAM::GET_FINAL_RENDERED_CAM_COORD();
            float d = std::sqrt((fc.x - at[0]) * (fc.x - at[0]) + (fc.y - at[1]) * (fc.y - at[1]) + (fc.z - at[2]) * (fc.z - at[2]));
            logf("first person: after 5 s the game's camera is turned %.3f %.3f %.3f (%s since on); the camera drawn is %.2f m from "
                 "our eye (%s)",
                 r.x, r.y, r.z,
                 std::fabs(r.x - g_rotAtMake[0]) + std::fabs(r.z - g_rotAtMake[2]) > 0.01f ? "it turned" : "it did NOT turn", d,
                 d < 0.5f ? "ours" : "NOT ours");
        }
    }
    if (g_cfg.firstPersonHint && ui::g_badgeRight > 0)
        kit::keyHint(ui::g_badgeRight + kit::u(10), kit::H - kit::u(24) - kit::u(40), kit::u(40), settings::keyName(g_cfg.firstPersonKey),
                     "FIRST PERSON", g_state.want);
}

}  // namespace firstperson
