// Getting into a car as a passenger (passenger_key, G by default; none: off).
//
// The game's own key gets into the driver's seat, and pulls whoever sits there out (another player too: jack_sync).
// To ride along with someone, press passenger_key near a car: our ped walks to the nearest car within 7 m that has a
// free passenger seat and gets into the first one (front first), with the game's animation. From then on it is any
// getting in: seatStep asks the server for that seat, the others see us get in (enter_anim) and sit there (the
// VEHICLE node carries the seat), and the jack guard stays out of it (the seat is free).
// Not while typing, in the settings menu, dead or already in a car. vimp.log: "passenger:" lines.
#pragma once

namespace passenger {

constexpr float kReachM = 7.0f;

struct State {
    bool keyDown = false;
    int tries = 0;
} g;

bool seatFree(Vehicle v, int seat) {
    return vh::invoke<BOOL>(0x355B131B1FAD3E4Eull, v, seat) && !pedInSeat(v, seat).valid();  // IS_VEHICLE_SEAT_FREE
}

// The first free passenger seat of a car (0 the front one), or -3.
int freeSeat(Vehicle v) {
    int max = vh::invoke<int>(0xEA19D1F9563AA0E3ull, v);  // GET_VEHICLE_MAX_NUMBER_OF_PASSENGERS
    if (max <= 0 || max > 15) return -3;
    for (int s = 0; s < max; ++s)
        if (seatFree(v, s)) return s;
    return -3;
}

void step(Ped me, uint64_t now) {
    (void)now;
    if (!g_cfg.passengerKey || !me.valid()) return;
    bool may = gameInFront() && !ui::g_typing && !ui::g_menuOpen && !ENTITY::IS_ENTITY_DEAD(me) &&
               !PED::IS_PED_IN_ANY_VEHICLE(me, FALSE, FALSE, FALSE);
    bool down = may && (GetAsyncKeyState(g_cfg.passengerKey) & 0x8000);
    bool pressed = down && !g.keyDown;
    g.keyDown = down;
    if (!pressed) return;
    Vector3 at = ENTITY::GET_ENTITY_COORDS(me, FALSE);
    std::vector<std::pair<float, uintptr_t>> close;
    for (uintptr_t p : poolEntries(2, 4096)) {
        float x = 0, y = 0, z = 0;
        if (!population::entityPos(p, x, y, z)) continue;
        float d2 = (x - at.x) * (x - at.x) + (y - at.y) * (y - at.y) + (z - at.z) * (z - at.z);
        if (d2 <= kReachM * kReachM) close.push_back({d2, p});
    }
    std::sort(close.begin(), close.end());
    bool sawCar = false;
    for (auto& [d2, p] : close) {
        Entity ref;
        if (!clearworld::refOf(p, ref) || !ENTITY::DOES_ENTITY_EXIST(ref)) continue;
        Vehicle v = ref;
        sawCar = true;
        int seat = freeSeat(v);
        if (seat < 0) continue;
        TASK::TASK_ENTER_VEHICLE(me, v, 10000, seat, 1.0f, 1);
        ++g.tries;
        uint16_t net = netOfVehicle(v);
        logf("passenger: getting into seat %d of %s %.1f m away (%d so far)", seat,
             net ? ("vehicle " + std::to_string(net)).c_str() : "a car of the game's", std::sqrt(d2), g.tries);
        return;
    }
    logf("passenger: no car with a free passenger seat within %.0f m%s", kReachM, sawCar ? " (the near ones are full)" : "");
    kit::chatLine("seat", sawCar ? "no free passenger seat" : "no car near", kit::kSun);
}

}  // namespace passenger
