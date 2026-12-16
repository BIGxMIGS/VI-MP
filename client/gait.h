// How fast a player goes, told from its buttons and its speed, and how a running copy is kept going; no game
// (gait_test.exe checks it). The game side is vimp.cpp (stateFlags, keepStraight, drive).
//
// Why (staging, 2026-12-16, 0.3.3-beta.7): a player sprinting at 5.2-5.6 m/s was sent as "run" (IS_PED_SPRINTING
// never said it), so its copy was given a run's pace (blend 2.5) and went 2-3.6 m/s, fell 2-4 m behind and was placed
// ahead every few seconds: "it stops, then a cut, then it is somewhere else". And at that speed the copy's go-straight
// order (8 m ahead, renewed past half way) was renewed every 1-1.5 s, each one restarting its stride.
// - input_gait (1): the sprint button held (INPUT_SPRINT, the joaat of V's name, as INPUT_VEH_EXIT already is) while
//   going over kSprintHeldMps, or going over kSprintMps whatever the buttons say, is a sprint.
// - run_horizon (1): a running copy's go-straight order looks kHorizonS of its speed ahead (at least 8 m) and is
//   renewed once less than kRenewPart of that is left, not at a fixed 4 m: a sprint gets a new order every ~2 s.
// - A sprint's copy is given the sprint pace (blend 3), not one read from the speed.
#pragma once
#include <cmath>
#include <cstdint>

namespace gait {

constexpr uint8_t STILL = 0, WALK = 1, RUN = 2, SPRINT = 3;
constexpr float kSprintMps = 4.8f;      // faster than this on foot is a sprint, whatever the game says
constexpr float kSprintHeldMps = 3.0f;  // with the sprint button held, faster than this is a sprint
constexpr float kRunMps = 2.4f;         // the game said walk but it goes faster than this: a run
constexpr float kHorizonS = 3.0f;
constexpr float kMinHorizonM = 8.0f;
constexpr float kRenewPart = 0.4f;

// The gait to send: what the game said (0-3), raised by the speed and the sprint button (input_gait). Never lowered.
inline uint8_t fromInput(uint8_t said, float speedMps, bool sprintHeld, bool inputGait) {
    if (!inputGait || speedMps < 0.5f) return said;
    uint8_t g = said;
    if (speedMps > kSprintMps || (sprintHeld && speedMps > kSprintHeldMps)) g = SPRINT;
    else if (speedMps > kRunMps && g < RUN) g = RUN;
    return g > said ? g : said;
}

// run_horizon: how far ahead a go-straight order looks at this speed, and how much of it may be left before a new one.
inline float horizon(float speedMps, bool runHorizon) {
    return runHorizon ? std::fmax(kMinHorizonM, kHorizonS * speedMps) : std::fmax(kMinHorizonM, 2.0f * speedMps);
}
inline float renewWhenLeft(float horizonM, bool runHorizon) { return runHorizon ? kRenewPart * horizonM : 4.0f; }

// The pace (move blend ratio) for a sprint's copy: at least a sprint's.
inline float pace(float fromSpeed, uint8_t g) { return g == SPRINT && fromSpeed < 3.0f ? 3.0f : fromSpeed; }

}  // namespace gait
