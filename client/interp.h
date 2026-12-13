// Where a remote is drawn between two of its poses (interp=hermite, the default): a cubic Hermite curve through
// both positions with the sender's own velocities as its tangents, timed by the sender's clock (the shared-clock
// time each pose was taken at, as poseAt already uses). A walk or a drive that turns between two poses follows the
// turn instead of cutting the corner on a straight line, and the speed changes smoothly at each pose instead of
// jumping. No game here: interp_test.exe checks it against a recorded walk.
//
// A velocity that does not fit the way the poses went (a sender's spike, a pose from before a teleport) would bend
// the curve away from both poses, so each tangent is checked against the straight way between them first and the
// straight way is used where it is off (`tangent`); a span too long to trust (lost poses, a pause) or a jump too far
// (a teleport) is drawn straight (`hermiteOk`). interp=linear draws every span straight, as before 0.2.7.
//
// No code taken from another project: the Hermite basis is the textbook one. (elaaabozak's VI-MP, plugin/vimp_sync.cpp,
// `Sample`, draws the same kind of buffer on a straight line, as interp=linear does.)
#pragma once
#include <cmath>

namespace interp {

// A span longer than this (s) is drawn straight: poses were lost or the sender paused, the velocities are stale.
constexpr float kMaxSpanS = 0.4f;
// A step farther than this (m) between two poses is a teleport: straight (and drive() places the ped anyway).
constexpr float kMaxStepM = 8.0f;
// A sent velocity farther off the straight way than this (m/s) plus the straight way's own speed is not trusted (a
// right-angle turn within one span still fits; a spike does not).
constexpr float kTangentSlackMs = 3.0f;

// The tangent to use at one end: the sender's velocity, or the straight way when that velocity does not fit.
inline void tangent(const float vel[3], const float secant[3], float out[3]) {
    float d2 = 0, s2 = 0;
    for (int k = 0; k < 3; ++k) {
        float d = vel[k] - secant[k];
        d2 += d * d;
        s2 += secant[k] * secant[k];
    }
    float slack = kTangentSlackMs + std::sqrt(s2);
    bool ok = std::isfinite(d2) && d2 <= slack * slack;
    for (int k = 0; k < 3; ++k) out[k] = ok ? vel[k] : secant[k];
}

// Whether a span from p0 to p1 lasting `spanS` seconds may be drawn as a curve.
inline bool hermiteOk(const float p0[3], const float p1[3], float spanS) {
    if (!(spanS > 0.0f) || spanS > kMaxSpanS) return false;
    float d2 = 0;
    for (int k = 0; k < 3; ++k) d2 += (p1[k] - p0[k]) * (p1[k] - p0[k]);
    return d2 <= kMaxStepM * kMaxStepM;
}

// The point and velocity at fraction f (0..1) of a span of `spanS` seconds from (p0, v0) to (p1, v1). false: the span
// is not drawn as a curve (hermiteOk), out untouched.
inline bool hermite(const float p0[3], const float v0[3], const float p1[3], const float v1[3], float spanS, float f,
                    float pos[3], float vel[3]) {
    if (!hermiteOk(p0, p1, spanS)) return false;
    if (f < 0) f = 0;
    if (f > 1) f = 1;
    float secant[3], m0[3], m1[3];
    for (int k = 0; k < 3; ++k) secant[k] = (p1[k] - p0[k]) / spanS;
    tangent(v0, secant, m0);
    tangent(v1, secant, m1);
    float f2 = f * f, f3 = f2 * f;
    float h00 = 2 * f3 - 3 * f2 + 1, h10 = f3 - 2 * f2 + f, h01 = -2 * f3 + 3 * f2, h11 = f3 - f2;
    // Their derivatives over f; over time they are divided by the span.
    float d00 = 6 * f2 - 6 * f, d10 = 3 * f2 - 4 * f + 1, d01 = -6 * f2 + 6 * f, d11 = 3 * f2 - 2 * f;
    for (int k = 0; k < 3; ++k) {
        pos[k] = h00 * p0[k] + h10 * spanS * m0[k] + h01 * p1[k] + h11 * spanS * m1[k];
        vel[k] = (d00 * p0[k] + d10 * spanS * m0[k] + d01 * p1[k] + d11 * spanS * m1[k]) / spanS;
    }
    return true;
}

// ---- angles (a vehicle's pitch, roll and heading, radians) with its spin (their rates, rad/s, Pose::spin) ----
// Between two poses an angle was drawn on a straight line: a car through a bend turned at a steady rate from one pose
// to the next and changed rate with a jerk at each, and past its newest pose (car_lead_ms) it held its heading while
// its velocity carried it on: it slid out of the bend, then snapped round when the next pose came. With the sender's
// spin the angle follows the same Hermite curve as the position, and runs on at its rate past the newest pose.

constexpr float kTwoPi = 6.2831853f;
// A sent rate farther off the straight way's than this (rad/s) plus the straight way's own is not trusted.
constexpr float kSpinSlackRs = 1.5f;
// An angle that moved more than this (rad) between two poses was put there (a reset, a car flipped back): straight.
constexpr float kMaxAngleStep = 1.5f;

// The angle and its rate at fraction f (0..1) of a span of `spanS` seconds from (a0, r0) to (a1, r1), the short way
// round. A span hermiteOk would not draw as a curve, or a step over kMaxAngleStep: the straight way (as angleLerp).
inline float hermiteAngle(float a0, float r0, float a1, float r1, float spanS, float f, float* rate) {
    if (f < 0) f = 0;
    if (f > 1) f = 1;
    float d = std::remainder(a1 - a0, kTwoPi);
    bool curve = spanS > 0.0f && spanS <= kMaxSpanS && std::fabs(d) <= kMaxAngleStep;
    float sec = spanS > 0.0f ? d / spanS : 0.0f;
    if (!curve) {
        if (rate) *rate = sec;
        return a0 + d * f;
    }
    auto fit = [&](float r) { return std::isfinite(r) && std::fabs(r - sec) <= kSpinSlackRs + std::fabs(sec) ? r : sec; };
    float m0 = fit(r0), m1 = fit(r1);
    float f2 = f * f, f3 = f2 * f;
    float h10 = f3 - 2 * f2 + f, h01 = -2 * f3 + 3 * f2, h11 = f3 - f2;
    float d10 = 3 * f2 - 4 * f + 1, d01 = -6 * f2 + 6 * f, d11 = 3 * f2 - 2 * f;
    // From a0 (h00 + h01 = 1, so a0 drops out of the rest): a0 + h01 * d + the tangents' parts.
    if (rate) *rate = (d01 * d + d10 * spanS * m0 + d11 * spanS * m1) / spanS;
    return a0 + h01 * d + h10 * spanS * m0 + h11 * spanS * m1;
}

// The heading `dtS` seconds past a pose that turns at `rate` (rad/s), within the short way round.
inline float runOn(float heading, float rate, float dtS) {
    if (!std::isfinite(rate) || !(dtS > 0.0f)) return heading;
    return heading + std::remainder(rate * dtS, kTwoPi);
}

// The angular velocity (rad/s) to give a copy so it turns at pitch, roll and heading rates `rates`, plus `pull` times
// how far its own angles are off its pose's (`off`, radians: pose minus copy), each pull term within ±maxPull.
// world: pitch turns about the car's right, roll about its forward, heading about up, for a car of heading `heading`
// (radians, 0 north, counter-clockwise: right = (cos, sin, 0), forward = (-sin, cos, 0)); near enough for a car that is
// not far off level. local: the rates as they are (the car's own x, y, z), for a game that takes it in its own axes.
inline void angularVelocity(float heading, const float rates[3], const float off[3], float pull, float maxPull, bool world,
                            float out[3]) {
    float w[3];
    for (int k = 0; k < 3; ++k) {
        float o = std::isfinite(off[k]) ? off[k] * pull : 0.0f;
        o = o < -maxPull ? -maxPull : o > maxPull ? maxPull : o;
        w[k] = (std::isfinite(rates[k]) ? rates[k] : 0.0f) + o;
    }
    if (!world) {
        for (int k = 0; k < 3; ++k) out[k] = w[k];
        return;
    }
    float c = std::cos(heading), s = std::sin(heading);
    out[0] = w[0] * c - w[1] * s;
    out[1] = w[0] * s + w[1] * c;
    out[2] = w[2];
}

}  // namespace interp
