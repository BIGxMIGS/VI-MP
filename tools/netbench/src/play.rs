//! How a client draws a remote: the shared-clock timeline (vimp_proto::Timeline) played a delay behind, the delay
//! adaptive as client/jitter.h does it (lateness percentile plus the sender's interval and a margin, moved a little
//! each frame) or fixed. And what the bench counts.

use std::collections::VecDeque;

use vimp_proto::{Pose, Timeline};

// client/jitter.h's Params.
const MIN_MS: f32 = 120.0;
const MAX_MS: f32 = 400.0;
const MARGIN_MS: f32 = 10.0;
const PCT: f64 = 0.9;
const WINDOW: usize = 60;
const RISE: f32 = 0.15;
const FALL: f32 = 0.03;

pub struct Playback {
    fixed: Option<u32>,
    late: VecDeque<i32>,
    gaps: VecDeque<i32>,
    interval: f32,
    last_t: Option<u32>,
    delay: f32,
    at: u64,
    pub prev_drawn: Option<Pose>,
    pub prev_truth: Option<Pose>,
    pub born: u64,
}

impl Playback {
    pub fn new(fixed: Option<u32>, born: u64) -> Playback {
        Playback {
            fixed,
            late: VecDeque::new(),
            gaps: VecDeque::new(),
            interval: 50.0,
            last_t: None,
            delay: -1.0,
            at: 0,
            prev_drawn: None,
            prev_truth: None,
            born,
        }
    }

    fn target(&self) -> f32 {
        if self.late.len() < 5 {
            return MIN_MS;
        }
        let mut v: Vec<i32> = self.late.iter().copied().collect();
        v.sort_unstable();
        let p = v[((v.len() - 1) as f64 * PCT).round() as usize] as f32;
        (p + self.interval + MARGIN_MS).clamp(MIN_MS, MAX_MS)
    }

    /// One frame at shared-clock time `st` (bench time `now`): the pose drawn, the delay used and whether it is past
    /// the newest pose held (carried forward by its velocity).
    pub fn frame(&mut self, tl: &Timeline, st: u32, now: u64) -> Option<(Pose, f32, bool)> {
        let newest = tl.last_t()?;
        if self.last_t != Some(newest) {
            // A newer pose came: how late (the clock now minus its time), and the gap to the one before.
            let late = st.wrapping_sub(newest) as i32;
            self.late.push_back(late.clamp(-1000, 1000));
            if self.late.len() > WINDOW {
                self.late.pop_front();
            }
            if let Some(prev) = self.last_t {
                let gap = newest.wrapping_sub(prev) as i32;
                if gap > 0 && gap <= 2000 {
                    self.gaps.push_back(gap);
                    if self.gaps.len() > 15 {
                        self.gaps.pop_front();
                    }
                    if self.gaps.len() >= 5 {
                        let mut v: Vec<i32> = self.gaps.iter().copied().collect();
                        v.sort_unstable();
                        self.interval = v[v.len() / 2] as f32;
                    }
                }
            }
            self.last_t = Some(newest);
        }
        let delay = match self.fixed {
            Some(d) => d as f32,
            None => {
                let target = self.target();
                if self.delay < 0.0 {
                    self.delay = target;
                } else {
                    let dt = now.saturating_sub(self.at).min(100) as f32;
                    self.delay = if target > self.delay { (self.delay + dt * RISE).min(target) } else { (self.delay - dt * FALL).max(target) };
                }
                self.at = now;
                self.delay
            }
        };
        let show = st.wrapping_sub(delay.round() as u32);
        let past = (show.wrapping_sub(newest) as i32) > 0;
        Some((tl.at(show)?, delay, past))
    }
}

#[derive(Default)]
pub struct Stats {
    pub err: Vec<f32>,
    pub err_foot: Vec<f32>,
    pub err_car: Vec<f32>,
    pub lag_m: Vec<f32>,
    pub delay: Vec<f32>,
    pub frames: u64,
    pub past_newest: u64,
    pub jumps: u64,
    pub event_ms: Vec<f32>,
    pub up_bytes: Vec<u64>,
    pub down_bytes: Vec<u64>,
    pub up_dgrams: Vec<u64>,
    pub down_dgrams: Vec<u64>,
}

impl Stats {
    pub fn new(n: usize) -> Stats {
        Stats { up_bytes: vec![0; n], down_bytes: vec![0; n], up_dgrams: vec![0; n], down_dgrams: vec![0; n], ..Stats::default() }
    }
}
