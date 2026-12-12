// First person (firstperson.h): the part with no game in it (fpcam_test.cpp).
//
// - Toggle: the key (first_person_key, V) turns it on and off; `want` stays as the player left it. The camera is
//   only on while it can be (we are in the world, alive, no other script camera, no chat or menu taking the keys):
//   decide() says what to do this frame.
// - Where the eye is: the head bone when it is found and near the ped, else the ped's position and a height. Then a
//   little forward along where the game's camera looks (from its position to the head), so the head's own polygons
//   stay behind the near plane.
//
// VI:MP's own.
#pragma once

#include <cmath>
#include <cstdint>

namespace fpcam {

enum Act { NONE, MAKE, DROP };

struct State {
    bool want = false;    // the player asked for first person (the key)
    bool active = false;  // our camera is on
};

// One frame: `pressed` is the key's new press; `can` whether first person can show now. MAKE: make and show the
// camera; DROP: give the screen back to the game's camera.
inline Act decide(State& s, bool pressed, bool can) {
    if (pressed) s.want = !s.want;
    bool show = s.want && can;
    if (show && !s.active) {
        s.active = true;
        return MAKE;
    }
    if (!show && s.active) {
        s.active = false;
        return DROP;
    }
    return NONE;
}

// The eye: the head bone (haveBone) when it is within 2.5 m of the ped and not below it, else the ped's position
// raised by `height`. Returns whether the bone was used.
inline bool eye(const float ped[3], bool haveBone, const float bone[3], float height, float out[3]) {
    if (haveBone && std::isfinite(bone[0]) && std::isfinite(bone[1]) && std::isfinite(bone[2])) {
        float dx = bone[0] - ped[0], dy = bone[1] - ped[1], dz = bone[2] - ped[2];
        if (dx * dx + dy * dy + dz * dz < 2.5f * 2.5f && dz > -0.2f) {
            for (int i = 0; i < 3; ++i) out[i] = bone[i];
            return true;
        }
    }
    out[0] = ped[0];
    out[1] = ped[1];
    out[2] = ped[2] + height;
    return false;
}

// The eye moved `forward` m along the game camera's view (from its position `cam` to the eye), level only (no
// pitch): looking down does not put the camera into the chest.
inline void forwardOf(const float cam[3], float eyeAt[3], float forward) {
    float dx = eyeAt[0] - cam[0], dy = eyeAt[1] - cam[1];
    float d = std::sqrt(dx * dx + dy * dy);
    if (d < 0.05f || !std::isfinite(d)) return;
    eyeAt[0] += dx / d * forward;
    eyeAt[1] += dy / d * forward;
}

// Jenkins one-at-a-time, lower case: a bone's name hash (GET_ENTITY_BONE_INDEX_BY_NAME).
inline uint32_t joaat(const char* s) {
    uint32_t h = 0;
    for (; *s; ++s) {
        char c = *s >= 'A' && *s <= 'Z' ? static_cast<char>(*s + 32) : *s;
        h += static_cast<uint8_t>(c);
        h += h << 10;
        h ^= h >> 6;
    }
    h += h << 3;
    h ^= h >> 11;
    h += h << 15;
    return h;
}

}  // namespace fpcam
