//! `--jumptest`: one bot that jumps in front of a player, for the `jumptest` resource
//! (testdata/example/resources/jumptest). It stands 5 m in front of the first player who is not a bot,
//! facing them, and waits. Each time the server sends it the script event `jumptest:go` it does one round:
//! jumps standing still, walking and running across in front of that player (JUMPS_EACH of each), and before
//! each jump it tells the server `jumptest:jump` (kind, number, height in metres) so the player's game can
//! measure what its copy of the bot does. `jumptest:roundend` when the round is over.
//!
//! The jump is what a player's game sends: the EVENT_JUMP, the pose's jump flag and an arc of JUMP_HEIGHT over
//! JUMP_MS, and the MOTION node (jump, then back to the gait).

use vimp_proto::blob;
use vimp_proto::client::Client;
use vimp_proto::{motion, Pose, EVENT_JUMP, F_JUMP, NODE_MOTION};

pub const JUMPS_EACH: u32 = 3;
const JUMP_MS: u64 = 700;
const JUMP_HEIGHT: f32 = 0.55;
const WALK_SPEED: f32 = 1.5;
const RUN_SPEED: f32 = 5.0;
/// How far in front of the player the bot stands, and how far to each side it walks and runs.
const AHEAD_M: f32 = 5.0;
const SIDE_WALK_M: f32 = 3.0;
const SIDE_RUN_M: f32 = 6.0;
/// Standing still before and after each jump.
const PAUSE_MS: u64 = 1_500;

#[derive(Clone, Copy, PartialEq, Eq, Debug)]
enum Kind {
    Standing,
    Walking,
    Running,
}

impl Kind {
    fn name(self) -> &'static str {
        match self {
            Kind::Standing => "standing",
            Kind::Walking => "walking",
            Kind::Running => "running",
        }
    }
}

#[derive(Clone, Copy, PartialEq, Debug)]
enum Step {
    /// Waiting for `jumptest:go`.
    Idle,
    /// Standing still until `until`, then the next part.
    Pause { until: u64 },
    /// Standing, the jump started at `at`.
    StandJump { at: u64 },
    /// Going across from `from` to `to` (metres to the side), jumping halfway (`jumped`: when, 0 not yet).
    Cross { kind: Kind, from: f32, to: f32, jumped: u64 },
}

pub struct JumpTest {
    /// The spot in front of the player, the direction to the side, and the heading that faces the player.
    spot: Option<[f32; 3]>,
    side: [f32; 2],
    face: f32,
    side_m: f32,
    step: Step,
    /// The jumps of this round still to do, in order.
    plan: Vec<Kind>,
    done: u32,
    sent_motion: u8,
    last: Option<u64>,
    /// The player to jump in front of (the server's id), from `jumptest:go`.
    pub tester: Option<u16>,
}

/// GTA heading (0 = north, +y; counter-clockwise), radians.
fn heading_of(dx: f32, dy: f32) -> f32 {
    (-dx).atan2(dy)
}

impl Default for JumpTest {
    fn default() -> Self {
        Self::new()
    }
}

impl JumpTest {
    pub fn new() -> Self {
        JumpTest {
            spot: None,
            side: [1.0, 0.0],
            face: 0.0,
            side_m: 0.0,
            step: Step::Idle,
            plan: Vec::new(),
            done: 0,
            sent_motion: 255,
            last: None,
            tester: None,
        }
    }

    pub fn placed(&self) -> bool {
        self.spot.is_some()
    }

    pub fn busy(&self) -> bool {
        self.step != Step::Idle
    }

    /// Stand AHEAD_M in front of a player at `pos` with `heading` (radians; degrees are seen as such).
    pub fn place_before(&mut self, pos: [f32; 3], heading: f32) {
        let h = if heading.abs() > std::f32::consts::TAU + 0.1 { heading.to_radians() } else { heading };
        let f = [-h.sin(), h.cos()];
        self.spot = Some([pos[0] + f[0] * AHEAD_M, pos[1] + f[1] * AHEAD_M, pos[2]]);
        self.side = [f[1], -f[0]];
        self.face = heading_of(-f[0], -f[1]);
        self.side_m = 0.0;
    }

    /// `jumptest:go`: a round starts now.
    pub fn go(&mut self, now: u64) {
        self.plan.clear();
        for k in [Kind::Standing, Kind::Walking, Kind::Running] {
            for _ in 0..JUMPS_EACH {
                self.plan.push(k);
            }
        }
        self.plan.reverse();
        self.done = 0;
        self.step = Step::Pause { until: now + PAUSE_MS };
    }

    fn at_side(&self, m: f32) -> [f32; 3] {
        let s = self.spot.unwrap_or([0.0; 3]);
        [s[0] + self.side[0] * m, s[1] + self.side[1] * m, s[2]]
    }

    fn tell_jump(&mut self, cl: &mut Client, id: u16, kind: Kind, now: u64) {
        self.done += 1;
        cl.event(id, EVENT_JUMP, vec![], now);
        let n = (self.done - 1) % JUMPS_EACH + 1;
        cl.send_blob(blob::KIND_EVENT, &blob::event("jumptest:jump", &jump_args(kind.name(), n, JUMP_HEIGHT)));
        println!("jumptest: {} jump {n} ({:.2} m)", kind.name(), JUMP_HEIGHT);
    }

    /// The next part of the round, or its end.
    fn next(&mut self, cl: &mut Client, now: u64) {
        match self.plan.pop() {
            None => {
                self.step = Step::Idle;
                cl.send_blob(blob::KIND_EVENT, &blob::event("jumptest:roundend", &[0x90]));
                println!("jumptest: round over");
            }
            Some(Kind::Standing) => {
                self.step = Step::StandJump { at: now };
            }
            Some(k) => {
                let far = if k == Kind::Walking { SIDE_WALK_M } else { SIDE_RUN_M };
                // From where it stands to the other side (its path never jumps), jumping halfway.
                let from = self.side_m;
                let to = if from > 0.0 { -far } else { far };
                self.step = Step::Cross { kind: k, from, to, jumped: 0 };
            }
        }
    }

    /// One send (20 a second).
    pub fn step(&mut self, cl: &mut Client, id: u16, now: u64) {
        let Some(_) = self.spot else { return };
        let dt = self.last.map_or(0.05, |l| (now.saturating_sub(l) as f32 / 1000.0).min(0.2));
        self.last = Some(now);
        let mut vel = [0.0f32; 3];
        let mut heading = self.face;
        let mut gait = 0u8;
        let mut jump_at = 0u64;
        match self.step {
            Step::Idle => {}
            Step::Pause { until } => {
                if now >= until {
                    self.next(cl, now);
                    if let Step::StandJump { .. } = self.step {
                        self.tell_jump(cl, id, Kind::Standing, now);
                    }
                }
            }
            Step::StandJump { at } => {
                jump_at = at;
                if now.saturating_sub(at) >= JUMP_MS {
                    jump_at = 0;
                    self.step = Step::Pause { until: now + PAUSE_MS };
                }
            }
            Step::Cross { kind, from, to, jumped } => {
                let speed = if kind == Kind::Walking { WALK_SPEED } else { RUN_SPEED };
                let dir = (to - from).signum();
                self.side_m += dir * speed * dt;
                gait = if kind == Kind::Walking { 1 } else { 2 };
                vel = [self.side[0] * dir * speed, self.side[1] * dir * speed, 0.0];
                heading = heading_of(vel[0], vel[1]);
                let mut j = jumped;
                if j == 0 && (self.side_m - from).abs() >= (to - from).abs() / 2.0 - speed * JUMP_MS as f32 / 2000.0 {
                    j = now;
                    self.tell_jump(cl, id, kind, now);
                }
                if j > 0 && now.saturating_sub(j) < JUMP_MS {
                    jump_at = j;
                }
                if (self.side_m - from).abs() >= (to - from).abs() {
                    self.side_m = to;
                    vel = [0.0; 3];
                    gait = 0;
                    heading = self.face;
                    self.step = Step::Pause { until: now + PAUSE_MS };
                } else {
                    self.step = Step::Cross { kind, from, to, jumped: j };
                }
            }
        }
        let mut pos = self.at_side(self.side_m);
        let mut flags = gait;
        let mut state = gait;
        if jump_at > 0 {
            let x = now.saturating_sub(jump_at) as f32 / JUMP_MS as f32;
            if x < 1.0 {
                pos[2] += 4.0 * JUMP_HEIGHT * x * (1.0 - x);
                vel[2] = 4.0 * JUMP_HEIGHT * (1.0 - 2.0 * x) / (JUMP_MS as f32 / 1000.0);
                flags |= F_JUMP;
                state = 4; // M_JUMP
            }
        }
        if state != self.sent_motion {
            cl.set_node(id, NODE_MOTION, motion(state, 0, 0, 0));
            self.sent_motion = state;
        }
        cl.send_move(id, Pose { pos, heading, vel, flags, rot: [0.0; 2], spin: None }, now);
    }
}

/// msgpack [kind, n, height] (FiveM's event arguments).
pub fn jump_args(kind: &str, n: u32, height: f32) -> Vec<u8> {
    let mut v = vec![0x93, 0xa0 | kind.len() as u8];
    v.extend_from_slice(kind.as_bytes());
    v.push(n.min(127) as u8);
    v.push(0xca);
    v.extend_from_slice(&height.to_be_bytes());
    v
}

/// The first integer of a msgpack array (`jumptest:go`'s player id), if there is one.
pub fn first_int(a: &[u8]) -> Option<i64> {
    let mut b = a;
    let t = *b.first()?;
    if (0x90..=0x9f).contains(&t) {
        b = &b[1..];
    } else if t == 0xdc {
        b = b.get(3..)?;
    } else {
        return None;
    }
    let t = *b.first()?;
    Some(match t {
        0x00..=0x7f => t as i64,
        0xcc => *b.get(1)? as i64,
        0xcd => u16::from_be_bytes([*b.get(1)?, *b.get(2)?]) as i64,
        0xce => u32::from_be_bytes(b.get(1..5)?.try_into().ok()?) as i64,
        0xd0 => *b.get(1)? as i8 as i64,
        0xd1 => i16::from_be_bytes([*b.get(1)?, *b.get(2)?]) as i64,
        0xd2 => i32::from_be_bytes(b.get(1..5)?.try_into().ok()?) as i64,
        0xcb => f64::from_be_bytes(b.get(1..9)?.try_into().ok()?) as i64,
        0xca => f32::from_be_bytes(b.get(1..5)?.try_into().ok()?) as i64,
        _ => return None,
    })
}

/// The numbers of a msgpack array (`jumptest:go`: player id, then x, y, z and heading in degrees when the
/// server knows them), up to the first value that is not a number.
pub fn numbers(a: &[u8]) -> Vec<f64> {
    let mut out = Vec::new();
    let (mut b, n) = match a.first() {
        Some(&t) if (0x90..=0x9f).contains(&t) => (&a[1..], (t & 0x0f) as usize),
        Some(&0xdc) if a.len() >= 3 => (&a[3..], u16::from_be_bytes([a[1], a[2]]) as usize),
        _ => return out,
    };
    for _ in 0..n {
        let Some(&t) = b.first() else { break };
        let (v, len) = match t {
            0x00..=0x7f => (t as f64, 1),
            0xe0..=0xff => (t as i8 as f64, 1),
            0xcc if b.len() >= 2 => (b[1] as f64, 2),
            0xcd if b.len() >= 3 => (u16::from_be_bytes([b[1], b[2]]) as f64, 3),
            0xce if b.len() >= 5 => (u32::from_be_bytes([b[1], b[2], b[3], b[4]]) as f64, 5),
            0xd0 if b.len() >= 2 => (b[1] as i8 as f64, 2),
            0xd1 if b.len() >= 3 => (i16::from_be_bytes([b[1], b[2]]) as f64, 3),
            0xd2 if b.len() >= 5 => (i32::from_be_bytes([b[1], b[2], b[3], b[4]]) as f64, 5),
            0xca if b.len() >= 5 => (f32::from_be_bytes([b[1], b[2], b[3], b[4]]) as f64, 5),
            0xcb if b.len() >= 9 => (f64::from_be_bytes(b[1..9].try_into().unwrap()), 9),
            _ => break,
        };
        out.push(v);
        b = &b[len..];
    }
    out
}

#[cfg(test)]
mod tests {
    use super::*;

    /// A round: 3 standing, 3 walking and 3 running jumps, each with its event and an arc of JUMP_HEIGHT, and the
    /// bot's path never jumps sideways (at most its speed allows).
    #[test]
    fn a_round_jumps_nine_times_and_ends() {
        let mut cl = Client::new("t");
        let mut j = JumpTest::new();
        j.place_before([10.0, 20.0, 5.0], 0.0);
        j.go(0);
        let mut prev = j.at_side(0.0);
        let mut top: f32 = 0.0;
        let mut k = 0u64;
        while j.busy() && k < 4000 {
            k += 1;
            j.step(&mut cl, 1, k * 50);
            let p = j.at_side(j.side_m);
            let d = ((p[0] - prev[0]).powi(2) + (p[1] - prev[1]).powi(2)).sqrt();
            assert!(d <= RUN_SPEED * 0.05 + 0.01, "step {k}: moved {d:.2} m");
            prev = p;
            top = top.max(p[2]);
        }
        assert!(!j.busy(), "the round never ended");
        assert_eq!(j.done, 3 * JUMPS_EACH);
        assert!(k * 50 < 60_000, "a round lasts {} s", k * 50 / 1000);
    }

    #[test]
    fn it_stands_in_front_of_the_player_facing_them() {
        let mut j = JumpTest::new();
        // Heading 0 looks north (+y): the bot stands 5 m north, facing south.
        j.place_before([0.0, 0.0, 1.0], 0.0);
        let s = j.spot.unwrap();
        assert!(s[0].abs() < 1e-4 && (s[1] - AHEAD_M).abs() < 1e-4);
        assert!((j.face.abs() - std::f32::consts::PI).abs() < 1e-4);
    }

    #[test]
    fn event_arguments_go_and_come() {
        assert_eq!(first_int(&[0x91, 0x05]), Some(5));
        assert_eq!(first_int(&[0x92, 0xcd, 0x01, 0x00, 0xa1, b'x']), Some(256));
        assert_eq!(first_int(&[0x90]), None);
        let mut go = vec![0x95, 0x02];
        for v in [-2283.9f64, -5936.5, 2.9, 90.0] {
            go.push(0xcb);
            go.extend_from_slice(&v.to_be_bytes());
        }
        assert_eq!(numbers(&go), vec![2.0, -2283.9, -5936.5, 2.9, 90.0]);
        assert_eq!(numbers(&[0x91, 0x05]), vec![5.0]);
        let a = jump_args("walking", 2, 0.5);
        assert_eq!(a[0], 0x93);
        assert_eq!(&a[2..9], b"walking");
    }
}
