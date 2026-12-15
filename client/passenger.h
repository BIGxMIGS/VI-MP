// Getting into a car as a passenger (passenger_key, G by default; none: off).
//
// The game's own key gets into the driver's seat, and pulls whoever sits there out (another player too: jack_sync).
// To ride along with someone, press passenger_key near a car: our ped walks to the nearest car within 7 m that has a
// free passenger seat and gets into the first one (front first), with the game's animation. From then on it is any
// getting in: seatStep asks the server for that seat, the others see us get in (enter_anim) and sit there (the
// VEHICLE node carries the seat), and the jack guard stays out of it (the seat is free).
// Not while typing, in the settings menu, dead or already in a car. vimp.log: "passenger:" lines.
//
// From the 12-12 test of 0.2.8-beta.3 (passenger_seats, passenger_stay):
// - Two players pressed G by a car whose driver's seat was empty in their game (its driver was still getting in
//   there) and were seen in the driver's seat 1.5 s after sitting down: the game moves a passenger over to an empty
//   driver's seat by itself. passenger_stay=1 puts us back in the seat we asked for while we sit (and sets the ped
//   flag that stops that move in GTA V, 184, passenger_flag; 0 sets none). 0: the game's move, as in beta.3.
// From the test of 0.2.8-beta.4 (passenger_stay, reworked):
// - In an empty car the game moved us to the wheel every 1.3 s and we put ourselves back each time (23 times in a
//   row, seen as a loop). Now an empty car is left to the game: it seats us at the wheel and we drive.
// - Each of those moments at the wheel was sent, and the server gave us the wheel of a car another player drove (the
//   driver was pulled out). While we ride by G, the wheel another player holds is never claimed: our seat is sent as
//   the one we asked for.
// - The driver's copy sat down here 8.5 s after its player: meanwhile the game moved us to the empty wheel, and its
//   copy, seated at last, threw us out of the car. Now a driver the server knows is seated here as we get in.
// - A car of two seats took three people (seats -1, 0 and 6). passenger_seats=model counts the seats of the car's
//   model (GET_VEHICLE_MODEL_NUMBER_OF_SEATS) and takes none past them, counting the people sitting in it here and
//   the players the server says sit in it. max: the seats GET_VEHICLE_MAX_NUMBER_OF_PASSENGERS gives, as in beta.3.
#pragma once

namespace passenger {

constexpr float kReachM = 7.0f;

// How G gets us in (the dev bench, paxtest.h, tries others): the game's walk and animation (TASK_ENTER_VEHICLE with
// these flags, speed and timeout) or a warp into the seat (SET_PED_INTO_VEHICLE); waitDriver: a driver the server
// knows is seated in our game first, and we start walking only once its copy sits at the wheel (2 s at most).
struct EnterOpts {
    bool warp = false;
    int flags = 1;
    float speed = 1.0f;
    int timeoutMs = 10000;
    bool waitDriver = false;
};

struct State {
    bool keyDown = false;
    uint64_t pressedAt = 0;
    int tries = 0;
    // passenger_stay: the car and seat we got in by G
    Vehicle car;
    int seat = -3;
    uint64_t since = 0;
    bool sat = false, flagSet = false, saidOurs = false, saidKept = false;
    int putBack = 0, driversSeated = 0;
    int jackStops = 0;  // the guard: times we started pulling the driver out from our seat and were put back
    // enter_lock_door: the driver's door locked here while we get in past a player at the wheel, and how it was.
    Vehicle lockedCar;
    int doorWas = 0;
    uint64_t lockedAt = 0;
    // waitDriver: the car and seat we walk to once the driver's copy sits, and until when we wait for it.
    Vehicle pendCar;
    int pendSeat = -3;
    uint64_t pendUntil = 0;
    EnterOpts pendOpts;
} g;

// enter_lock_door (12-13 test of 0.2.9-beta.1): getting in by G past bcortezf at the wheel, our ped went for the
// driver's door and started to pull his copy out (93 ms in); seated at once in our seat, we were thrown out 3.3 s later
// when his copy was put back at the wheel. With that door locked here (only in our game) the way in is the passenger's.
void lockDriverDoor(Vehicle v, uint64_t now) {
    if (!g_cfg.enterLockDoor || !v.valid()) return;
    g.doorWas = vh::invoke<int>(0xE972168150B97EF6ull, v, 0);  // GET_VEHICLE_INDIVIDUAL_DOOR_LOCK_STATUS
    vh::invoke<void>(0x6A33BF09560E28AEull, v, 0, 2);          // SET_VEHICLE_INDIVIDUAL_DOORS_LOCKED: locked
    g.lockedCar = v;
    g.lockedAt = now;
    logf("passenger: the driver's door of vehicle %u locked here while we get in (it was %d)", netOfVehicle(v), g.doorWas);
}
void unlockDriverDoor(const char* why) {
    if (!g.lockedCar.valid()) return;
    if (ENTITY::DOES_ENTITY_EXIST(g.lockedCar)) vh::invoke<void>(0x6A33BF09560E28AEull, g.lockedCar, 0, g.doorWas < 0 ? 0 : g.doorWas);
    logf("passenger: the driver's door of vehicle %u back as it was (%s)", netOfVehicle(g.lockedCar), why);
    g.lockedCar = Vehicle{};
}

bool seatFree(Vehicle v, int seat) {
    return vh::invoke<BOOL>(0x355B131B1FAD3E4Eull, v, seat) && !pedInSeat(v, seat).valid();  // IS_VEHICLE_SEAT_FREE
}

// The seats the server says players sit in, for a car it knows.
const std::map<int8_t, uint16_t>* serverSeats(Vehicle v) {
    uint16_t net = netOfVehicle(v);
    if (!net) return nullptr;
    auto f = g_vehInfo.find(net);
    return f == g_vehInfo.end() ? nullptr : &f->second.seats;
}

// A free passenger seat of a car (0 the front one), or -3; why in `why` when none.
int freeSeat(Vehicle v, std::string& why) {
    int max = vh::invoke<int>(0xEA19D1F9563AA0E3ull, v);  // GET_VEHICLE_MAX_NUMBER_OF_PASSENGERS
    const auto* srv = serverSeats(v);
    auto takenBySrv = [&](int s) {
        if (!srv) return false;
        auto f = srv->find(static_cast<int8_t>(s));
        return f != srv->end() && f->second != static_cast<uint16_t>(g_myId);
    };
    if (g_cfg.passengerSeats == 1) {  // model: no more people than the model has seats
        int seats = vh::invoke<int>(0x00C5E83C65A878C9ull, modelOf(v));  // GET_VEHICLE_MODEL_NUMBER_OF_SEATS
        std::set<int> taken;
        for (int s = -1; s < 16; ++s)
            if (pedInSeat(v, s).valid() || takenBySrv(s)) taken.insert(s);
        if (srv)
            for (auto& [s, who] : *srv)
                if (who != static_cast<uint16_t>(g_myId)) taken.insert(s);
        if (seats > 0 && static_cast<int>(taken.size()) >= seats) {
            why = std::to_string(seats) + " seats, " + std::to_string(taken.size()) + " taken";
            return -3;
        }
        if (seats > 0 && max > seats - 1) max = seats - 1;
        if (seats <= 0 && (max <= 0 || max > 15)) max = 1;  // the model said nothing: the front one only
    }
    if (max <= 0 || max > 15) {
        why = "no passenger seat";
        return -3;
    }
    for (int s = 0; s < max; ++s)
        if (seatFree(v, s) && !takenBySrv(s)) return s;
    why = "its passenger seats are taken";
    return -3;
}

// The player the server says holds the wheel of a car, when it is not us (0: none).
uint16_t driverOther(Vehicle v) {
    const auto* srv = serverSeats(v);
    if (!srv) return 0;
    auto f = srv->find(static_cast<int8_t>(-1));
    if (f == srv->end() || f->second == static_cast<uint16_t>(g_myId)) return 0;
    return f->second;
}

// The seat we send in our VEHICLE node (sendStage2): while we ride by G, never the wheel another player holds.
int reportSeat(Vehicle v, int seat) {
    if (!g_cfg.passengerStay || seat != -1 || !g.car.valid() || v != g.car || g.seat < 0 || !driverOther(v)) return seat;
    if (!g.saidKept) {
        g.saidKept = true;
        logf("passenger: the game has us at the wheel #%u holds: seat %d sent, not the wheel", driverOther(v), g.seat);
    }
    return g.seat;
}

void setFlag(Ped me, bool on) {
    if (!g_cfg.passengerFlag || g.flagSet == on) return;
    PED::SET_PED_CONFIG_FLAG(me, g_cfg.passengerFlag, on ? TRUE : FALSE);
    g.flagSet = on;
}

// The game's task, in this build, of a passenger pulling the driver out from inside (the bench's trace, 12-15:
// 156 159 161 192 start together with IS_PED_JACKING 1.6 s after we sit, then the driver's copy is being jacked).
constexpr int kTaskJackFromSeat = 156;

// How the guard stops the pull, bits (the bench tries them; 3 by default): 1 put back in our seat with
// SET_PED_INTO_VEHICLE; 2 our tasks cleared at once first (1 alone left the pull running, 12-15 bench); 4 the
// driver's copy is given our relationship group while we ride; 8 it joins our ped group (a partner drives us);
// 16 our seat is set as our seat preference in that car (AITRANSPORT, guessed arguments).
// 32: the seat shuffle and enter controls disabled each frame; 64: the driving controls too (a passenger asking to
// drive may be what starts the pull).
constexpr int kGuardBack = 1, kGuardClear = 2, kGuardRel = 4, kGuardGroup = 8, kGuardPref = 16, kGuardNoShuffleKey = 32,
              kGuardNoDriveKeys = 64;
const char* kShuffleKeys[] = {"INPUT_VEH_SHUFFLE", "INPUT_ENTER"};
const char* kDriveKeys[] = {"INPUT_VEH_ACCELERATE", "INPUT_VEH_BRAKE", "INPUT_VEH_HANDBRAKE", "INPUT_VEH_MOVE_UD", "INPUT_VEH_MOVE_LR",
                            "INPUT_VEH_MOVE_UP_ONLY", "INPUT_VEH_MOVE_DOWN_ONLY", "INPUT_VEH_HORN"};
bool guardedDisableHash(Hash h) {
    __try {
        for (int group = 0; group < 3; ++group) PAD::DISABLE_CONTROL_ACTION(group, h, TRUE);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}
bool guardedDisableKey(const char* name) { return guardedDisableHash(static_cast<Hash>(joaatName(name))); }
int g_guardMode = kGuardBack | kGuardClear;

// The driver's copy we changed (kGuardRel, kGuardGroup), and its own group.
struct RelGive {
    Ped copy;
    Hash was = 0;
    bool grouped = false, pref = false;
} g_rel;

void relBack() {
    if (!g_rel.copy.valid() && !g_rel.pref) return;
    if (g_rel.copy.valid() && ENTITY::DOES_ENTITY_EXIST(g_rel.copy)) {
        if (g_guardMode & kGuardRel) PED::SET_PED_RELATIONSHIP_GROUP_HASH(g_rel.copy, g_rel.was);
        if (g_rel.grouped) vh::invoke<void>(0x04EB943D128BFF80ull, g_rel.copy);  // REMOVE_PED_FROM_GROUP
    }
    g_rel = RelGive{};
}

// passenger_stay, every frame while we sit in the car we got in by G (12-15 bench, 0 of 6 without it): 1.6 s after
// sitting down our ped starts pulling the driver's copy out from our seat to take the wheel; our code seats the
// copy back and that throws us out. As FiveM's servers did with a loop: the flag again each frame, and the moment the
// pull starts it is ended and we sit in our seat, the copy at the wheel.
void guard(Ped me, uint64_t now) {
    if (g_cfg.passengerFlag) PED::SET_PED_CONFIG_FLAG(me, g_cfg.passengerFlag, TRUE);
    if ((g_guardMode & (kGuardRel | kGuardGroup)) && !g_rel.copy.valid()) {
        Entity d = pedInSeat(g.car, -1);
        for (auto& [n, r] : g_remotes)
            if (d.valid() && r.kind == ENTITY_PLAYER && r.spawned && r.ped == d) {
                g_rel.copy = d;
                g_rel.was = vh::invoke<Hash>(0x9D26A0FB82422FB7ull, d);  // GET_PED_RELATIONSHIP_GROUP_HASH
                if (g_guardMode & kGuardRel) PED::SET_PED_RELATIONSHIP_GROUP_HASH(d, vh::invoke<Hash>(0x9D26A0FB82422FB7ull, me));
                if (g_guardMode & kGuardGroup) {
                    int grp = vh::invoke<int>(0x4B18598A0E9D1ECCull, me);  // GET_PED_GROUP_INDEX
                    vh::invoke<void>(0x9A24CE4A60CB7F01ull, d, grp);      // SET_PED_AS_GROUP_MEMBER
                    g_rel.grouped = true;
                }
                logf("passenger: the driver's copy (%s) while we ride:%s%s", r.name.c_str(),
                     (g_guardMode & kGuardRel) ? " in our relationship group" : "", (g_guardMode & kGuardGroup) ? " in our ped group" : "");
            }
    }
    if ((g_guardMode & kGuardPref) && !g_rel.pref) {
        g_rel.pref = true;
        vh::invoke<void>(0x8D7698A948F860B3ull, me, g.car, g.seat, 0, 1);  // _SET_PED_USE_TRANSPORT_SEAT_PREFERENCE
        logf("passenger: seat %d set as our seat preference in vehicle %u", g.seat, netOfVehicle(g.car));
    }
    if (g_guardMode & kGuardNoShuffleKey)
        for (const char* k : kShuffleKeys) guardedDisableKey(k);
    if (g_guardMode & kGuardNoDriveKeys)
        for (const char* k : kDriveKeys) guardedDisableKey(k);
    // IS_PED_JACKING alone: task 156 stays on after the pull is stopped (12-15 trace), so it is no sign of one.
    bool jacking = vh::invoke<bool>(0xE2049E25B51B006Eull, me);  // IS_PED_JACKING
    if (!jacking || !(g_guardMode & (kGuardBack | kGuardClear))) return;
    Entity at = pedInSeat(g.car, g.seat);
    if (at.valid() && at != me) return;  // our seat is someone else's now: stay() decides
    if (g_guardMode & kGuardClear) TASK::CLEAR_PED_TASKS_IMMEDIATELY(me, FALSE, FALSE);
    vh::invoke<void>(0x61E3F9C208A4F29Dull, me, g.car, g.seat);  // SET_PED_INTO_VEHICLE: the pull ends, we sit
    ++g.jackStops;
    if (g.jackStops <= 3 || g.jackStops % 20 == 0)
        logf("passenger: we started pulling the driver of vehicle %u out from seat %d: stopped, back in our seat (%d so far, guard %d)",
             netOfVehicle(g.car), g.seat, g.jackStops, g_guardMode);
    (void)now;
}

// passenger_stay: while we sit in the car we got in by G, in the seat we asked for.
void stay(Ped me, uint64_t now) {
    // enter_lock_door: the door back as it was once we sit, give up, or after 12 s.
    if (g.lockedCar.valid()) {
        if (!g.car.valid() || g.car != g.lockedCar) unlockDriverDoor("no longer getting in");
        else if (PED::IS_PED_IN_VEHICLE(me, g.car, FALSE, FALSE, FALSE)) unlockDriverDoor("we sit");
        else if (now - g.lockedAt > 12000) unlockDriverDoor("12 s passed");
    }
    if (!g.car.valid()) return;
    bool exists = ENTITY::DOES_ENTITY_EXIST(g.car);
    bool inIt = exists && PED::IS_PED_IN_VEHICLE(me, g.car, FALSE, FALSE, FALSE);
    if (!inIt) {
        // enter_no_jack: getting in past another player's copy at the wheel, our ped took the driver's door and pulled
        // it out; seated again, it threw us out (12-13 test of 0.2.8-beta.8, H4CKER's car). Caught as it starts: we sit
        // down in our seat at once.
        if (g_cfg.enterNoJack && !g.sat && exists && g.seat >= 0 && vh::invoke<bool>(0xE2049E25B51B006Eull, me)) {  // IS_PED_JACKING
            Entity victim = vh::invoke<Entity>(0x6042CBD2AB795862ull, me);  // GET_JACK_TARGET
            const char* whom = nullptr;
            for (auto& [net, r] : g_remotes)
                if (r.kind == ENTITY_PLAYER && r.spawned && r.ped == victim) whom = r.name.c_str();
            if (whom && seatFree(g.car, g.seat)) {
                TASK::CLEAR_PED_TASKS_IMMEDIATELY(me, FALSE, FALSE);
                vh::invoke<void>(0x61E3F9C208A4F29Dull, me, g.car, g.seat);  // SET_PED_INTO_VEHICLE
                // Its copy back at the wheel at once: an empty wheel is where the game moves us, and seating it there
                // later threw us out (12-13 test).
                if (!pedInSeat(g.car, -1).valid()) vh::invoke<void>(0x61E3F9C208A4F29Dull, victim, g.car, -1);
                logf("passenger: getting in, we were pulling %s out of the wheel: stopped, seated in seat %d, %s back at the wheel", whom,
                     g.seat, whom);
                return;
            }
        }
        // Not in it yet (still getting in, 12 s at most), or out of it: done.
        if (g.sat || !exists || now - g.since > 12000) {
            setFlag(me, false);
            if (g.putBack || g.jackStops)
                logf("passenger: out of the car; put back in our seat %d time(s), a pull of the driver stopped %d time(s)", g.putBack,
                     g.jackStops);
            g.jackStops = 0;
            relBack();
            g.car = Vehicle{};
            g.seat = -3;
            g.sat = false;
            g.putBack = 0;
            g.saidOurs = g.saidKept = false;
        }
        return;
    }
    if (!g.sat) {
        g.sat = true;
        logf("passenger: sitting in vehicle %u, seat %d", netOfVehicle(g.car), g.seat);
    }
    if (!g_cfg.passengerStay || g.seat < 0) return;
    guard(me, now);
    uint16_t driver = driverOther(g.car);
    if (pedInSeat(g.car, -1) == me && pedInSeat(g.car, g.seat) != me) {
        if (!driver) {
            // An empty car: the game seats a passenger at the wheel, and fighting it was a loop. We drive.
            logf("passenger: vehicle %u has no driver: the game put us at the wheel, we drive (%d put back before)", netOfVehicle(g.car),
                 g.putBack);
            g.seat = -1;
            return;
        }
        if (!seatFree(g.car, g.seat) || g.putBack >= 5) {
            logf("passenger: at #%u's wheel here and seat %d %s: we stay, sending seat %d", driver, g.seat,
                 g.putBack >= 5 ? "was given back 5 times" : "is taken now", g.seat);
            return;  // reportSeat still sends our seat, not the wheel
        }
        vh::invoke<void>(0x61E3F9C208A4F29Dull, me, g.car, g.seat);  // SET_PED_INTO_VEHICLE
        ++g.putBack;
        logf("passenger: the game moved us to #%u's wheel: back in seat %d (%d so far)", driver, g.seat, g.putBack);
    }
}

// As we get in by G: a driver the server knows, whose copy is not at the wheel here yet, is seated there now (its
// copy sat down 8.5 s late in the beta.4 test, and the game moved us to the empty wheel meanwhile).
void seatDriver(uint64_t now) {
    static uint64_t lastTry = 0;
    if (now - lastTry < 500) return;  // once in half a second at most
    if (!g_cfg.passengerStay || !g.car.valid() || g.seat < 0 || !ENTITY::DOES_ENTITY_EXIST(g.car)) return;
    uint16_t driver = driverOther(g.car);
    if (!driver) return;
    auto r = g_remotes.find(driver);
    if (r == g_remotes.end() || r->second.kind != ENTITY_PLAYER || !r->second.spawned || !ENTITY::DOES_ENTITY_EXIST(r->second.ped)) return;
    Ped copy = r->second.ped;
    if (pedInSeat(g.car, -1) == copy || pedInSeat(g.car, -1).valid()) return;
    lastTry = now;
    vh::invoke<void>(0x61E3F9C208A4F29Dull, copy, g.car, -1);  // SET_PED_INTO_VEHICLE
    ++g.driversSeated;
    logf("passenger: #%u (%s) holds the wheel of vehicle %u but its copy was not there yet: seated it (%d so far)", driver,
         r->second.name.c_str(), netOfVehicle(g.car), g.driversSeated);
}

// The walk (or warp) into seat `seat` of `v` (G, the bench), with the door lock and the bookkeeping of a getting in.
void issue(Ped me, Vehicle v, int seat, const EnterOpts& o, uint64_t now) {
    if (driverOther(v)) lockDriverDoor(v, now);
    else {  // a player's copy at the wheel the server has not told us of yet
        Entity d = pedInSeat(v, -1);
        for (auto& [n, r] : g_remotes)
            if (d.valid() && r.kind == ENTITY_PLAYER && r.spawned && r.ped == d) lockDriverDoor(v, now);
    }
    if (o.warp) vh::invoke<void>(0x61E3F9C208A4F29Dull, me, v, seat);  // SET_PED_INTO_VEHICLE
    else TASK::TASK_ENTER_VEHICLE(me, v, o.timeoutMs, seat, o.speed, o.flags);
    g.car = v;
    g.seat = seat;
    g.since = now;
    g.sat = false;
    g.putBack = 0;
}

// The driver's copy, when waitDriver holds the walk: seated (seatDriver), then we go; 2 s at most.
void pendingStep(Ped me, uint64_t now) {
    if (!g.pendCar.valid()) return;
    Vehicle v = g.pendCar;
    if (!ENTITY::DOES_ENTITY_EXIST(v) || PED::IS_PED_IN_ANY_VEHICLE(me, FALSE, FALSE, FALSE)) {
        logf("passenger: no longer waiting for the driver's copy (the car is gone, or we sit)");
        g.pendCar = Vehicle{};
        return;
    }
    bool seated = pedInSeat(v, -1).valid();
    if (!seated && now < g.pendUntil) return;
    logf("passenger: the driver's copy %s: walking to seat %d now", seated ? "sits at the wheel" : "is not seated after 2 s", g.pendSeat);
    g.pendCar = Vehicle{};
    issue(me, v, g.pendSeat, g.pendOpts, now);
}

// Into the nearest car's free passenger seat (G, and the dev bench by the same way): true when we go for one.
bool enterNearest(Ped me, uint64_t now, const EnterOpts& o) {
    // Where an entity keeps its position is looked for by NPC sharing and the world sweep; on a server with neither
    // (Riviera, 12-14: npc sharing off) nobody had, and every car read as far away: "no car" next to one.
    if (population::g.posAt == -1) population::findPos(me);
    if (population::g.posAt < 0) {
        logf("passenger: cannot tell where the cars are (an entity's position was not found)");
        kit::chatLine("seat", "cannot find the cars near you in this game build", kit::kSun);
        return false;
    }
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
    std::string why;
    for (auto& [d2, p] : close) {
        Entity ref;
        if (!clearworld::refOf(p, ref) || !ENTITY::DOES_ENTITY_EXIST(ref)) continue;
        Vehicle v = ref;
        sawCar = true;
        std::string no;
        int seat = freeSeat(v, no);
        uint16_t net = netOfVehicle(v);
        std::string name = net ? "vehicle " + std::to_string(net) : "a car of the game's";
        if (seat < 0) {
            logf("passenger: %s %.1f m away: %s", name.c_str(), std::sqrt(d2), no.c_str());
            if (why.empty()) why = no;
            continue;
        }
        setFlag(me, true);
        ++g.tries;
        logf("passenger: getting into seat %d of %s %.1f m away (model seats %d, max passengers %d; %d so far; %s)", seat, name.c_str(),
             std::sqrt(d2), vh::invoke<int>(0x00C5E83C65A878C9ull, modelOf(v)), vh::invoke<int>(0xEA19D1F9563AA0E3ull, v), g.tries,
             o.warp ? "warp" : ("walk, flags " + std::to_string(o.flags)).c_str());
        uint16_t driver = driverOther(v);
        if (o.waitDriver && driver && !pedInSeat(v, -1).valid()) {
            g.pendCar = v;
            g.pendSeat = seat;
            g.pendUntil = now + 2000;
            g.pendOpts = o;
            g.car = v;  // seatDriver seats its copy meanwhile
            g.seat = seat;
            g.since = now;
            g.sat = false;
            logf("passenger: #%u holds the wheel but its copy is not seated here: waiting for it", driver);
            return true;
        }
        issue(me, v, seat, o, now);
        return true;
    }
    logf("passenger: no car with a free passenger seat within %.0f m%s", kReachM, sawCar ? " (the near ones are full)" : "");
    kit::chatLine("seat", sawCar ? (why.empty() ? "no free passenger seat" : "no free seat: " + why).c_str() : "no car near", kit::kSun);
    return false;
}

void step(Ped me, uint64_t now) {
    if (!me.valid()) return;
    seatDriver(now);
    pendingStep(me, now);
    stay(me, now);
    if (!g_cfg.passengerKey) return;
    bool may = gameInFront() && !ui::g_typing && !ui::g_menuOpen && !ENTITY::IS_ENTITY_DEAD(me) &&
               !PED::IS_PED_IN_ANY_VEHICLE(me, FALSE, FALSE, FALSE);
    bool down = (GetAsyncKeyState(g_cfg.passengerKey) & 0x8000) != 0;
    bool pressed = may && down && !g.keyDown && now - g.pressedAt > 1000;  // one press, one try (beta.3: two in 0.2 s)
    g.keyDown = down;
    if (!pressed) return;
    g.pressedAt = now;
    enterNearest(me, now, EnterOpts{});
}

}  // namespace passenger
