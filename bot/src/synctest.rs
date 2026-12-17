//! `--synctest`: a row of bots side by side, each doing one thing over and over on its own lane, for a player to
//! watch how other players look in their game (the `synctest` resource, server-data/resources/synctest, takes the
//! player to an open place and sends `synctest:go`).
//!
//! The lanes run straight ahead of the player, from `START_M` in front of them to `length` metres farther, `gap`
//! metres apart, left to right in the order of `LANES`. Each bot is named after its lane (`sync-walk`...), so the
//! name tags say which is which. The people's lanes come first, the two car lanes last, a little farther apart:
//!
//!   walk      walks to the far end, stops, turns and walks back
//!   run       the same, running
//!   sprint    the same, sprinting
//!   jump      stands at the near end facing the player and jumps every few seconds
//!   runjump   runs to the far end and back, jumping on the way
//!   crouch    walks crouched (the duck flag and bit)
//!   aim       walks to the far end and back holding a pistol up at the player
//!   shoot     stands at the near end and shoots bursts down its lane (0-damage shots at a point at the far end)
//!   melee     stands at the near end and fights sync-shoot, its neighbour, for a few seconds, then stops, again and
//!             again (a fight with no one is not played on the copies: the game's fighting needs someone to fight)
//!   car       sits in its car and drives it to the far end, stops, and backs it up to the near end
//!   carride   walks to its car, gets in, drives to the far end, backs up, gets out and walks off, again and again
//!
//! `synctest:go` [player, x, y, z, heading (degrees), length, gap] places the lanes in front of a player standing at
//! x, y, z facing that way and starts them over; `synctest:stop` stops every bot where it is. All of it is what a
//! player's game sends: poses at 20 a second with the gait flags, the MOTION node, EVENT_JUMP, the WEAPON node with
//! the point aimed at, EVENT_SHOOT, EVENT_MELEE, a car of its own (CLAIM), EVENT_ENTER_VEHICLE /
//! EVENT_LEAVE_VEHICLE, the VEHICLE node and the car's CONTROLS.

use vimp_proto::client::Client;
use vimp_proto::{
    appearance, controls, melee, motion, shot, vehicle, weapon, Pose, ENTITY_VEHICLE, EVENT_ENTER_VEHICLE,
    EVENT_JUMP, EVENT_LEAVE_VEHICLE, EVENT_MELEE, EVENT_SHOOT, F_DUCK, F_JUMP, F_VEHICLE, MB_DUCK, MB_ENTERING,
    MOTION_IDLE, MOTION_JUMP, MOTION_RUN, MOTION_SPRINT, MOTION_VEHICLE, MOTION_WALK, NODE_APPEARANCE, NODE_CONTROLS,
    NODE_MOTION, NODE_VEHICLE, NODE_WEAPON,
};

#[derive(Clone, Copy, PartialEq, Eq, Debug)]
pub enum Kind {
    Walk,
    Run,
    Sprint,
    Jump,
    RunJump,
    Crouch,
    Aim,
    Shoot,
    Melee,
    Car,
    CarRide,
}

/// Left to right, as the player sees them.
pub const LANES: [Kind; 11] = [
    Kind::Walk,
    Kind::Run,
    Kind::Sprint,
    Kind::Jump,
    Kind::RunJump,
    Kind::Crouch,
    Kind::Aim,
    Kind::Shoot,
    Kind::Melee,
    Kind::Car,
    Kind::CarRide,
];

impl Kind {
    pub fn name(self) -> &'static str {
        match self {
            Kind::Walk => "walk",
            Kind::Run => "run",
            Kind::Sprint => "sprint",
            Kind::Jump => "jump",
            Kind::RunJump => "runjump",
            Kind::Crouch => "crouch",
            Kind::Aim => "aim",
            Kind::Shoot => "shoot",
            Kind::Melee => "melee",
            Kind::Car => "car",
            Kind::CarRide => "carride",
        }
    }
    fn has_car(self) -> bool {
        matches!(self, Kind::Car | Kind::CarRide)
    }
    /// Its speed on foot along the lane (0: it stands).
    fn speed(self) -> f32 {
        match self {
            Kind::Walk | Kind::Aim => WALK_SPEED,
            Kind::Crouch => CROUCH_SPEED,
            Kind::Run | Kind::RunJump => RUN_SPEED,
            Kind::Sprint => SPRINT_SPEED,
            _ => 0.0,
        }
    }
    /// The gait bits of the pose flags and the MOTION state while it moves on foot.
    fn gait(self) -> (u8, u8) {
        match self {
            Kind::Run | Kind::RunJump => (2, MOTION_RUN),
            Kind::Sprint => (3, MOTION_SPRINT),
            _ => (1, MOTION_WALK),
        }
    }
}

/// The bot's name for lane `k` (with the prefix the resource looks for).
pub fn bot_name(k: Kind) -> String {
    format!("{PREFIX}{}", k.name())
}
pub const PREFIX: &str = "sync-";

/// How far in front of the player the lanes start, and their length and spacing unless `synctest:go` says.
pub const START_M: f32 = 8.0;
pub const LENGTH_M: f32 = 25.0;
pub const GAP_M: f32 = 3.0;
/// The car lanes are this much farther apart than the people's (a car is about 2 m wide).
const CAR_GAP_EXTRA: f32 = 3.0;

const WALK_SPEED: f32 = 1.4;
const CROUCH_SPEED: f32 = 1.0;
const RUN_SPEED: f32 = 4.0;
const SPRINT_SPEED: f32 = 6.5;
/// On foot, m/s per second: a player in the game takes about a second and a half to reach a sprint from standing,
/// and stops in about a second. Not at once: a copy cannot start or stop at once either, and fell 8 m behind.
const FOOT_ACCEL: f32 = 4.5;
const FOOT_BRAKE: f32 = 6.5;
/// Never slower than this while going (so it always gets there).
const MIN_FOOT_SPEED: f32 = 0.4;
/// Standing at each end before going back.
const PAUSE_MS: u64 = 2_000;
/// The end of a pause in which it already faces its way (a player turns before setting off).
const TURN_MS: u64 = 700;
const JUMP_MS: u64 = 700;
const JUMP_HEIGHT: f32 = 0.55;
const JUMP_EVERY_MS: u64 = 3_000;
const RUNJUMP_EVERY_MS: u64 = 2_500;
/// runjump: its first jump this long after it sets off (it is at its running speed by then).
const RUNJUMP_FIRST_MS: u64 = 1_200;
const PISTOL: u64 = 0x362C_337E;
/// While aiming, the WEAPON node goes 5 times a second, as a player's client sends it.
const AIM_RESEND_MS: u64 = 200;
const BURST_GAP_MS: u64 = 250;
const BURST_EVERY_MS: u64 = 2_000;
const MELEE_ON_MS: u64 = 4_000;
const MELEE_OFF_MS: u64 = 3_000;
/// Cars: forward top speed, backing up, and how hard they speed up and brake (m/s, m/s2).
const CAR_TOP: f32 = 10.0;
const CAR_BACK_TOP: f32 = 4.0;
const CAR_ACCEL: f32 = 3.5;
const CAR_BRAKE: f32 = 6.0;
/// A ped's position is about a metre above the ground, a car's about 0.8 m.
const CAR_BELOW_PED: f32 = 0.2;
const GET_IN_MS: u64 = 3_000;
const SETTLE_MS: u64 = 1_500;
const GET_OUT_MS: u64 = 1_500;
/// carride: where it waits between rides, this far to the left of its car's door.
const RIDE_AWAY_M: f32 = 4.0;
/// The bots' number for their car (CLAIM's `local`).
const CAR_LOCAL: u16 = 1;

/// GTA heading (radians, 0 = north (+y), counter-clockwise) of a direction.
fn heading_of(dx: f32, dy: f32) -> f32 {
    (-dx).atan2(dy)
}

/// Where the lanes are: the player's spot, the way they face and the lanes' size.
#[derive(Clone, Copy, Debug, PartialEq)]
pub struct Field {
    pub origin: [f32; 3],
    /// Ahead of the player and to their right (unit vectors on the ground).
    pub fwd: [f32; 2],
    pub right: [f32; 2],
    pub length: f32,
    pub gap: f32,
}

impl Field {
    /// A player at `origin` facing `heading` (radians; more than a turn is taken as degrees).
    pub fn new(origin: [f32; 3], heading: f32, length: f32, gap: f32) -> Field {
        let h = if heading.abs() > std::f32::consts::TAU + 0.1 { heading.to_radians() } else { heading };
        let fwd = [-h.sin(), h.cos()];
        Field {
            origin,
            fwd,
            right: [fwd[1], -fwd[0]],
            length: if length >= 5.0 { length } else { LENGTH_M },
            gap: if gap >= 1.5 { gap } else { GAP_M },
        }
    }

    /// How far to the player's right lane `i` runs (negative: to the left). The people's lanes are centred on the
    /// player; the car lanes come after them on the right.
    pub fn lane_x(&self, i: usize) -> f32 {
        let people = LANES.iter().filter(|k| !k.has_car()).count();
        let mid = (people as f32 - 1.0) / 2.0;
        if i < people {
            (i as f32 - mid) * self.gap
        } else {
            let last = (people as f32 - 1.0 - mid) * self.gap;
            last + (i - people + 1) as f32 * (self.gap + CAR_GAP_EXTRA)
        }
    }

    /// The point `along` metres down lane `i` (0: its near end), at the player's height.
    pub fn at(&self, i: usize, along: f32) -> [f32; 3] {
        let x = self.lane_x(i);
        let d = START_M + along;
        [
            self.origin[0] + self.fwd[0] * d + self.right[0] * x,
            self.origin[1] + self.fwd[1] * d + self.right[1] * x,
            self.origin[2],
        ]
    }
}

#[derive(Clone, Copy, PartialEq, Debug)]
enum Step {
    /// Not placed yet, or stopped by `synctest:stop`.
    Idle,
    /// On foot: standing until `until`, then off to the far end (`to_far`) or back.
    Pause { until: u64, to_far: bool },
    /// On foot: going down the lane to `to` (metres along).
    Go { to: f32 },
    /// Standing in place doing its thing (jump, shoot, melee).
    Stand,
    /// carride: walking to the car's door, or away from it to wait.
    ToDoor,
    Away { until: u64 },
    GetIn { until: u64 },
    /// In the seat, engine on, until `until`; then it drives to `to` (metres along).
    Sit { until: u64, to: f32 },
    Drive { to: f32 },
    GetOut { until: u64 },
}

struct Car {
    net: Option<u16>,
    model_set: bool,
    /// Metres along its lane, and its speed (negative: backing up).
    along: f32,
    speed: f32,
    seated: bool,
}

pub struct Lane {
    pub kind: Kind,
    index: usize,
    field: Option<Field>,
    step: Step,
    /// On foot: metres along the lane, and sideways from it (carride's walk to its door and away).
    along: f32,
    side: f32,
    heading: f32,
    /// On foot: how fast it goes now (it speeds up and slows down as a player does, not from 0 to a sprint at once).
    foot_speed: f32,
    last: Option<u64>,
    jump_at: u64,
    next_jump: u64,
    next_shot: u64,
    shots: u32,
    melee_on: bool,
    melee_at: u64,
    /// melee: the net id of the one it fights (sync-shoot), set by main.rs once it sees it; 0 until then.
    pub partner: u16,
    weapon_sent: (u64, bool),
    weapon_at: u64,
    motion_sent: (u8, u8, u16),
    car: Car,
    car_model: u64,
    claimed: bool,
}

impl Lane {
    pub fn new(index: usize, car_model: u64) -> Lane {
        Lane {
            kind: LANES[index % LANES.len()],
            index: index % LANES.len(),
            field: None,
            step: Step::Idle,
            along: 0.0,
            side: 0.0,
            heading: 0.0,
            foot_speed: 0.0,
            last: None,
            jump_at: 0,
            next_jump: 0,
            next_shot: 0,
            shots: 0,
            melee_on: false,
            melee_at: 0,
            partner: 0,
            weapon_sent: (u64::MAX, false),
            weapon_at: 0,
            motion_sent: (255, 0, 0),
            car: Car { net: None, model_set: false, along: 0.0, speed: 0.0, seated: false },
            car_model,
            claimed: false,
        }
    }

    pub fn placed(&self) -> bool {
        self.field.is_some()
    }


    fn say(&self, what: &str) {
        println!("synctest: {} {what}", self.kind.name());
    }

    /// Lets its car go (GONE): the server removes it for everyone. A new one is claimed at the next step.
    pub fn release_car(&mut self, cl: &mut Client) {
        if self.claimed {
            cl.release(CAR_LOCAL);
            self.claimed = false;
            self.car.net = None;
            self.car.model_set = false;
        }
    }

    /// `synctest:go`: the lanes in front of a player at `origin` facing `heading`; this lane starts over. A car lane
    /// lets its old car go and takes a new one (the resource hides every car on the lanes first, its own too).
    pub fn go(&mut self, cl: &mut Client, id: u16, field: Field, now: u64) {
        if self.car.seated {
            self.leave_car(cl, id, now);
        }
        self.release_car(cl);
        self.field = Some(field);
        self.along = 0.0;
        self.side = 0.0;
        self.car.along = 0.0;
        self.car.speed = 0.0;
        self.heading = heading_of(field.fwd[0], field.fwd[1]);
        self.foot_speed = 0.0;
        self.jump_at = 0;
        self.melee_on = false;
        let k = self.kind;
        self.step = match k {
            Kind::Jump | Kind::Shoot | Kind::Melee => {
                if k != Kind::Shoot {
                    // Facing the player.
                    self.heading = heading_of(-field.fwd[0], -field.fwd[1]);
                }
                self.next_jump = now + 1_000;
                self.next_shot = now + 1_000;
                self.melee_at = now + 1_000;
                Step::Stand
            }
            Kind::Car => Step::ToDoor,
            Kind::CarRide => {
                self.side = -RIDE_AWAY_M;
                Step::Away { until: now + PAUSE_MS }
            }
            _ => {
                self.next_jump = now + RUNJUMP_EVERY_MS;
                Step::Pause { until: now + PAUSE_MS, to_far: true }
            }
        };
        if k == Kind::Car {
            // It starts at its door, so it gets in at once.
            self.side = -1.4;
        }
        self.say(&format!("go: lane {} of {}, {:.1} m to the right", self.index + 1, LANES.len(), field.lane_x(self.index)));
    }

    /// `synctest:stop`: stands (or sits) where it is.
    pub fn stop(&mut self, cl: &mut Client, id: u16, now: u64) {
        if self.melee_on {
            self.melee_on = false;
            cl.event(id, EVENT_MELEE, melee(0, 0, 0, self.pos()), now);
        }
        self.car.speed = 0.0;
        self.step = Step::Idle;
        self.say("stopped");
    }

    fn pos(&self) -> [f32; 3] {
        let Some(f) = self.field else { return [0.0; 3] };
        let mut p = f.at(self.index, self.along);
        p[0] += f.right[0] * self.side;
        p[1] += f.right[1] * self.side;
        p
    }

    fn car_pos(&self) -> [f32; 3] {
        let Some(f) = self.field else { return [0.0; 3] };
        let mut p = f.at(self.index, self.car.along);
        p[2] -= CAR_BELOW_PED;
        p
    }

    fn set_motion(&mut self, cl: &mut Client, id: u16, state: u8, bits: u8, car: u16) {
        if self.motion_sent != (state, bits, car) {
            let seat = if car != 0 { -1 } else { 0 };
            cl.set_node(id, NODE_MOTION, motion(state, bits, car, seat));
            self.motion_sent = (state, bits, car);
        }
    }

    fn leave_car(&mut self, cl: &mut Client, id: u16, now: u64) {
        let car = self.car.net.unwrap_or(0);
        cl.event(id, EVENT_LEAVE_VEHICLE, car.to_le_bytes().to_vec(), now);
        cl.set_node(id, NODE_VEHICLE, vehicle(0, 0));
        if car != 0 {
            cl.set_node(car, NODE_CONTROLS, controls(0.0, 0.0, 0.0, 1.0));
        }
        self.car.seated = false;
        self.car.speed = 0.0;
        // At the driver's door: the car's left.
        self.along = self.car.along;
        self.side = -1.4;
    }

    /// The car moves toward `to` (metres along), speeding up and braking in time; true once it stands there.
    fn drive(&mut self, to: f32, dt: f32) -> (f32, f32, bool) {
        let c = &mut self.car;
        let left = to - c.along;
        let dir = left.signum();
        let top = if dir > 0.0 { CAR_TOP } else { CAR_BACK_TOP };
        let v = c.speed.abs();
        let stop_in = v * v / (2.0 * CAR_BRAKE);
        let (throttle, brake);
        let nv = if left.abs() <= stop_in + v * dt {
            // Stopping: the brake going forward, the throttle backing up (the brake there would back it up more).
            (throttle, brake) = if dir > 0.0 { (0.0, 1.0) } else { (1.0, 0.0) };
            (v - CAR_BRAKE * dt).max(0.0)
        } else {
            // Backing up is the brake held, as in the game.
            (throttle, brake) = if dir > 0.0 { (1.0, 0.0) } else { (0.0, 1.0) };
            (v + CAR_ACCEL * dt).min(top)
        };
        c.speed = nv * dir;
        let mv = c.speed * dt;
        if mv.abs() >= left.abs() || (nv == 0.0 && left.abs() < 0.5) {
            c.along = to;
            c.speed = 0.0;
            return (0.0, 0.0, true);
        }
        c.along += mv;
        (throttle, brake, false)
    }

    /// One send (20 a second).
    pub fn step(&mut self, cl: &mut Client, id: u16, now: u64) {
        let Some(f) = self.field else { return };
        let dt = self.last.map_or(0.05, |l| (now.saturating_sub(l) as f32 / 1000.0).min(0.2));
        self.last = Some(now);
        let k = self.kind;

        if k.has_car() {
            if !self.claimed {
                self.claimed = true;
                cl.claim(CAR_LOCAL, ENTITY_VEHICLE);
            }
            if self.car.net.is_none() {
                self.car.net = cl.mine.get(&CAR_LOCAL).copied();
            }
            if let (Some(net), false) = (self.car.net, self.car.model_set) {
                cl.set_node(net, NODE_APPEARANCE, appearance(self.car_model, 0));
                self.car.model_set = true;
            }
        }
        let car = self.car.net.unwrap_or(0);
        let lane_h = heading_of(f.fwd[0], f.fwd[1]);
        let mut vel = [0.0f32; 3];
        let mut flags = 0u8;
        let (mut mstate, mut mbits, mut mcar) = (MOTION_IDLE, 0u8, 0u16);
        let mut controls_now: Option<(f32, f32, f32)> = None;
        let mut aim_at: Option<[f32; 3]> = None;
        let mut armed = false;

        match self.step {
            Step::Idle => {
                if self.car.seated {
                    flags = F_VEHICLE;
                    (mstate, mcar) = (MOTION_VEHICLE, car);
                    controls_now = Some((0.0, 0.0, 1.0));
                }
            }
            Step::Pause { until, to_far } => {
                if now + TURN_MS >= until {
                    self.heading = if to_far { lane_h } else { heading_of(-f.fwd[0], -f.fwd[1]) };
                }
                if now >= until {
                    // runjump: its first jump once it runs (the clock ran on through the pause: it jumped from a
                    // standstill on the first step of every leg, a standing jump the copy played as a running one).
                    self.next_jump = now + RUNJUMP_FIRST_MS;
                    self.step = Step::Go { to: if to_far { f.length } else { 0.0 } };
                    self.say(if to_far { "off to the far end" } else { "back to the near end" });
                }
            }
            Step::Go { to } => {
                let dir = (to - self.along).signum();
                let left = (to - self.along).abs();
                // Up to its speed at FOOT_ACCEL, and down to a stop at FOOT_BRAKE by the end of the lane.
                let stop_in = self.foot_speed * self.foot_speed / (2.0 * FOOT_BRAKE);
                self.foot_speed = if left <= stop_in + self.foot_speed * dt {
                    (self.foot_speed - FOOT_BRAKE * dt).max(MIN_FOOT_SPEED)
                } else {
                    (self.foot_speed + FOOT_ACCEL * dt).min(k.speed())
                };
                let speed = self.foot_speed.max(MIN_FOOT_SPEED);
                self.along += dir * speed * dt;
                let (g, m) = k.gait();
                flags = g;
                mstate = m;
                vel = [f.fwd[0] * dir * speed, f.fwd[1] * dir * speed, 0.0];
                self.heading = heading_of(vel[0], vel[1]);
                if (to - self.along) * dir <= 0.0 {
                    self.along = to;
                    self.foot_speed = 0.0;
                    vel = [0.0; 3];
                    (flags, mstate) = (0, MOTION_IDLE);
                    self.step = Step::Pause { until: now + PAUSE_MS, to_far: to <= 0.0 };
                }
                // runjump: only at its running speed, and early enough to land before it starts to brake (a jump 3 m
                // from the end came down after it had stopped: the copy's running jump carried it past the end).
                let land_in = self.foot_speed * JUMP_MS as f32 / 1000.0 + self.foot_speed * self.foot_speed / (2.0 * FOOT_BRAKE);
                if k == Kind::RunJump
                    && now >= self.next_jump
                    && self.jump_at == 0
                    && self.foot_speed >= 0.9 * k.speed()
                    && (to - self.along).abs() > land_in + 1.0
                {
                    self.next_jump = now + RUNJUMP_EVERY_MS;
                    self.jump_at = now;
                    cl.event(id, EVENT_JUMP, vec![], now);
                }
            }
            Step::Stand => match k {
                Kind::Jump => {
                    if now >= self.next_jump {
                        self.next_jump = now + JUMP_EVERY_MS;
                        self.jump_at = now;
                        cl.event(id, EVENT_JUMP, vec![], now);
                    }
                }
                Kind::Shoot => {
                    armed = true;
                    let target = f.at(self.index, f.length);
                    let target = [target[0], target[1], target[2] + 0.3];
                    aim_at = Some(target);
                    if now >= self.next_shot {
                        cl.event(id, EVENT_SHOOT, shot(target), now);
                        self.shots += 1;
                        self.next_shot = now + if self.shots.is_multiple_of(3) { BURST_EVERY_MS } else { BURST_GAP_MS };
                    }
                }
                Kind::Melee => {
                    if now >= self.melee_at {
                        self.melee_on = !self.melee_on;
                        self.melee_at = now + if self.melee_on { MELEE_ON_MS } else { MELEE_OFF_MS };
                        let p = self.pos();
                        let ahead = [p[0] - f.fwd[0], p[1] - f.fwd[1], p[2]];
                        cl.event(id, EVENT_MELEE, melee(self.melee_on as u8, self.partner, 0, ahead), now);
                    }
                }
                _ => {}
            },
            Step::ToDoor => {
                // To the driver's door (the car's left), then in.
                let want = (self.car.along, -1.4);
                let (dx, ds) = (want.0 - self.along, want.1 - self.side);
                let d = (dx * dx + ds * ds).sqrt();
                let step = WALK_SPEED * dt;
                if d <= step.max(0.05) {
                    (self.along, self.side) = want;
                    self.heading = lane_h;
                    if car != 0 {
                        cl.event(id, EVENT_ENTER_VEHICLE, vehicle(car, -1), now);
                        self.step = Step::GetIn { until: now + GET_IN_MS };
                        self.say("getting in");
                    }
                } else {
                    self.along += dx / d * step;
                    self.side += ds / d * step;
                    let v = [f.fwd[0] * dx / d + f.right[0] * ds / d, f.fwd[1] * dx / d + f.right[1] * ds / d];
                    vel = [v[0] * WALK_SPEED, v[1] * WALK_SPEED, 0.0];
                    self.heading = heading_of(v[0], v[1]);
                    flags = 1;
                    mstate = MOTION_WALK;
                }
            }
            Step::Away { until } => {
                // carride: walking off to the side after getting out, then waiting there.
                if self.side > -RIDE_AWAY_M {
                    self.side = (self.side - WALK_SPEED * dt).max(-RIDE_AWAY_M);
                    vel = [-f.right[0] * WALK_SPEED, -f.right[1] * WALK_SPEED, 0.0];
                    self.heading = heading_of(vel[0], vel[1]);
                    flags = 1;
                    mstate = MOTION_WALK;
                } else {
                    self.heading = heading_of(f.right[0], f.right[1]); // facing its car
                    if now >= until {
                        self.step = Step::ToDoor;
                        self.say("to the car");
                    }
                }
            }
            Step::GetIn { until } => {
                (mstate, mbits, mcar) = (MOTION_IDLE, MB_ENTERING, car);
                if now >= until {
                    cl.set_node(id, NODE_VEHICLE, vehicle(car, -1));
                    self.car.seated = true;
                    self.step = Step::Sit { until: now + SETTLE_MS, to: f.length };
                    self.say("in the car");
                }
            }
            Step::Sit { until, to } => {
                flags = F_VEHICLE;
                (mstate, mcar) = (MOTION_VEHICLE, car);
                controls_now = Some((0.0, 0.0, 1.0));
                if now >= until {
                    self.step = Step::Drive { to };
                    self.say(if to > 0.0 { "driving to the far end" } else { "backing up" });
                }
            }
            Step::Drive { to } => {
                flags = F_VEHICLE;
                (mstate, mcar) = (MOTION_VEHICLE, car);
                let (t, b, there) = self.drive(to, dt);
                controls_now = Some((t, b, 0.0));
                if there {
                    if to > 0.0 {
                        self.step = Step::Sit { until: now + PAUSE_MS, to: 0.0 };
                    } else if k == Kind::CarRide {
                        self.leave_car(cl, id, now);
                        self.step = Step::GetOut { until: now + GET_OUT_MS };
                        self.say("getting out");
                    } else {
                        self.step = Step::Sit { until: now + PAUSE_MS, to: f.length };
                    }
                }
            }
            Step::GetOut { until } => {
                self.heading = lane_h;
                if now >= until {
                    self.step = Step::Away { until: now + 2 * PAUSE_MS };
                }
            }
        }

        // The weapon: a pistol for aim (up at the player's chest the whole time) and shoot (up at its target).
        if k == Kind::Aim && self.step != Step::Idle {
            armed = true;
            aim_at = Some([f.origin[0], f.origin[1], f.origin[2] + 0.5]);
        }
        let want = (if armed { PISTOL } else { 0 }, aim_at.is_some());
        if want != self.weapon_sent || (aim_at.is_some() && now.saturating_sub(self.weapon_at) >= AIM_RESEND_MS) {
            let mut w = weapon(want.0, want.1);
            if let Some(a) = aim_at {
                // A millimetre up and down each time: a node goes only when its bytes change.
                let wiggle = if (now / AIM_RESEND_MS).is_multiple_of(2) { 0.0 } else { 0.001 };
                for v in [a[0], a[1], a[2] + wiggle] {
                    w.extend_from_slice(&v.to_le_bytes());
                }
            }
            cl.set_node(id, NODE_WEAPON, w);
            self.weapon_sent = want;
            self.weapon_at = now;
        }

        if k == Kind::Crouch && flags & 3 != 0 {
            flags |= F_DUCK;
            mbits |= MB_DUCK;
        }
        let mut pos = if self.car.seated { let mut p = self.car_pos(); p[2] += CAR_BELOW_PED; p } else { self.pos() };
        if self.car.seated {
            self.heading = lane_h;
            vel = [f.fwd[0] * self.car.speed, f.fwd[1] * self.car.speed, 0.0];
        }
        if self.jump_at > 0 {
            let x = now.saturating_sub(self.jump_at) as f32 / JUMP_MS as f32;
            if x < 1.0 {
                pos[2] += 4.0 * JUMP_HEIGHT * x * (1.0 - x);
                vel[2] = 4.0 * JUMP_HEIGHT * (1.0 - 2.0 * x) / (JUMP_MS as f32 / 1000.0);
                flags |= F_JUMP;
                mstate = MOTION_JUMP;
            } else {
                self.jump_at = 0;
            }
        }
        self.set_motion(cl, id, mstate, mbits, mcar);
        cl.send_move(id, Pose { pos, heading: self.heading, vel, flags, rot: [0.0; 2], spin: None }, now);

        if let Some(net) = self.car.net {
            if let Some((t, b, hb)) = controls_now {
                // Said again every second, as a player's game does (a copy uses them for 2 s after the last): a node
                // goes only when its bytes change, so every other second the handbrake is one step (1/255) off.
                let nudge = if (now / 1000) % 2 == 1 { if hb >= 0.5 { -1.0 / 255.0 } else { 1.0 / 255.0 } } else { 0.0 };
                cl.set_node(net, NODE_CONTROLS, controls(0.0, t, b, hb + nudge));
            }
            let v = [f.fwd[0] * self.car.speed, f.fwd[1] * self.car.speed, 0.0];
            let pose = Pose { pos: self.car_pos(), heading: lane_h, vel: v, flags: 0, rot: [0.0; 2], spin: None };
            cl.send_vehicle_move(net, pose, now);
        }
    }
}

/// `synctest:go`'s numbers: [player, x, y, z, heading (degrees), length, gap] -> the field (None without a place).
pub fn field_from(nums: &[f64]) -> Option<Field> {
    if nums.len() < 4 {
        return None;
    }
    let heading = nums.get(4).copied().unwrap_or(0.0) as f32;
    let length = nums.get(5).copied().unwrap_or(0.0) as f32;
    let gap = nums.get(6).copied().unwrap_or(0.0) as f32;
    Some(Field::new([nums[1] as f32, nums[2] as f32, nums[3] as f32], heading.to_radians(), length, gap))
}

#[cfg(test)]
mod tests {
    use super::*;

    fn field() -> Field {
        Field::new([100.0, -50.0, 7.0], 0.0, LENGTH_M, GAP_M)
    }

    /// Every lane runs ahead of the player (north for heading 0), side by side, none on another.
    #[test]
    fn lanes_are_side_by_side_in_front() {
        let f = field();
        let mut xs: Vec<f32> = (0..LANES.len()).map(|i| f.lane_x(i)).collect();
        for w in xs.windows(2) {
            assert!(w[1] - w[0] >= GAP_M - 1e-4, "lanes {:?} too close", w);
        }
        xs.sort_by(f32::total_cmp);
        let near = f.at(0, 0.0);
        assert!((near[1] - (-50.0 + START_M)).abs() < 1e-3, "the near end is {START_M} m ahead");
        // Heading 0 faces north: the right is east (+x).
        assert!(f.at(LANES.len() - 1, 0.0)[0] > 100.0);
        assert!(f.at(0, 0.0)[0] < 100.0);
    }

    /// runjump jumps only while it runs at its speed, never on the first step of a leg, and is down again before it
    /// brakes for the end of its lane.
    #[test]
    fn runjump_jumps_only_while_running() {
        let f = field();
        let mut cl = Client::new("t");
        let i = LANES.iter().position(|k| *k == Kind::RunJump).unwrap();
        let mut l = Lane::new(i, 1);
        l.go(&mut cl, 1, f, 0);
        let mut jumps = 0;
        let mut was = 0;
        for s in 1..=3_000u64 {
            l.step(&mut cl, 1, s * 50);
            if l.jump_at > 0 {
                if l.jump_at != was {
                    jumps += 1;
                    was = l.jump_at;
                }
                assert!(matches!(l.step, Step::Go { .. }), "step {s}: in the air while it stands");
                assert!(l.foot_speed >= 0.9 * RUN_SPEED, "step {s}: in the air at {:.2} m/s", l.foot_speed);
            }
        }
        assert!(jumps >= 10, "only {jumps} jumps");
    }

    /// Each lane runs a while, its bot never jumps along the ground faster than it can move (getting in and out of a
    /// car aside), and every lane but the standing ones gets to its far end.
    #[test]
    fn every_lane_runs_and_moves_smoothly() {
        let f = field();
        let mut cl = Client::new("t");
        for i in 0..LANES.len() {
            let mut l = Lane::new(i, 1);
            l.car.net = Some(500);
            l.go(&mut cl, 1, f, 0);
            let mut prev = l.pos();
            let mut far = 0.0f32;
            let mut seated = l.car.seated;
            for s in 1..=3_000u64 {
                l.step(&mut cl, 1, s * 50);
                let p = if l.car.seated { l.car_pos() } else { l.pos() };
                let d = ((p[0] - prev[0]).powi(2) + (p[1] - prev[1]).powi(2)).sqrt();
                let swap = seated != l.car.seated;
                assert!(swap || d <= CAR_TOP * 0.05 + 0.05, "{:?} step {s}: moved {d:.2} m", l.kind);
                seated = l.car.seated;
                prev = p;
                far = far.max(l.along).max(l.car.along);
            }
            let standing = matches!(l.kind, Kind::Jump | Kind::Shoot | Kind::Melee);
            assert!(standing || far >= f.length - 0.01, "{:?} only got {far:.1} m along", l.kind);
            assert!(!standing || far == 0.0, "{:?} moved off its spot", l.kind);
        }
    }

    /// On foot it speeds up and slows down as a player does: no step changes its speed by more than a braking step,
    /// and the sprinter still reaches its sprint.
    #[test]
    fn people_speed_up_and_slow_down() {
        let f = field();
        let mut cl = Client::new("t");
        for k in [Kind::Walk, Kind::Run, Kind::Sprint, Kind::Crouch] {
            let mut l = Lane::new(LANES.iter().position(|x| *x == k).unwrap(), 1);
            l.go(&mut cl, 1, f, 0);
            let (mut prev, mut v0, mut top) = (l.along, 0.0f32, 0.0f32);
            for s in 1..=1_200u64 {
                l.step(&mut cl, 1, s * 50);
                let v = (l.along - prev).abs() / 0.05;
                assert!((v - v0).abs() <= 1.0, "{k:?} step {s}: {v0:.2} -> {v:.2} m/s");
                top = top.max(v);
                (prev, v0) = (l.along, v);
            }
            assert!(top >= k.speed() - 0.01, "{k:?} only reached {top:.2} m/s");
        }
    }

    /// The cars go to the far end and come back backing up (facing the same way all along).
    #[test]
    fn the_car_backs_up() {
        let f = field();
        let mut cl = Client::new("t");
        let mut l = Lane::new(LANES.iter().position(|k| *k == Kind::Car).unwrap(), 1);
        l.car.net = Some(7);
        l.go(&mut cl, 1, f, 0);
        let (mut saw_back, mut top) = (false, 0.0f32);
        for s in 1..=2_000u64 {
            l.step(&mut cl, 1, s * 50);
            saw_back |= l.car.speed < -1.0;
            top = top.max(l.car.speed);
            assert!(l.car.speed >= -CAR_BACK_TOP - 1e-3 && l.car.speed <= CAR_TOP + 1e-3);
            assert!(l.car.along >= -0.01 && l.car.along <= f.length + 0.01, "car at {:.2}", l.car.along);
        }
        assert!(saw_back && top > 5.0, "backing up {saw_back}, top {top:.1} m/s");
    }

    #[test]
    fn go_arguments() {
        let f = field_from(&[3.0, 1.0, 2.0, 3.0, 90.0, 30.0, 4.0]).unwrap();
        assert_eq!(f.length, 30.0);
        assert_eq!(f.gap, 4.0);
        // 90 degrees: facing west.
        assert!((f.fwd[0] + 1.0).abs() < 1e-4 && f.fwd[1].abs() < 1e-4);
        let d = field_from(&[3.0, 1.0, 2.0, 3.0]).unwrap();
        assert_eq!((d.length, d.gap), (LENGTH_M, GAP_M));
        assert!(field_from(&[3.0]).is_none());
    }

    #[test]
    fn names() {
        assert_eq!(bot_name(Kind::RunJump), "sync-runjump");
        assert_eq!(LANES.len(), 11);
    }
}
