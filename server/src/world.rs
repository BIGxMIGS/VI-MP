//! What every game should show the same that is not anyone's entity: the clock and the weather (vimp_world), and the
//! explosions players' games report (EVENT_EXPLOSION), checked and told once.
//!
//! The clock: the server keeps the time of day (`vimp_time`, 12:00 by default) running at the game's own pace (a game
//! minute every 2 real seconds, `vimp_time_scale`; 0: it stands still) and the weather (`vimp_weather`, an id such
//! as am_sunny; empty: each game keeps its own). Games that said KIND_HELLO_WORLD are sent KIND_WORLD at once, every
//! WORLD_EVERY_MS and on each change; they set their clock when it is a minute off and their weather when it
//! differs. A resource that sets the time or weather itself (vimp-timeweather, the trainer) wins in the games: they
//! stop applying this while one does.

use vimp_proto::blob;

/// How often games are told the world again (they also correct a clock that drifted).
pub const WORLD_EVERY_MS: u64 = 30_000;
/// The game's own pace: a game minute lasts 2 real seconds.
pub const DEFAULT_MS_PER_MINUTE: u16 = 2_000;

/// An explosion reported within this of one told less than EXPLOSION_SAME_MS ago is the same one (two games that
/// both had it, or a report that came twice).
pub const EXPLOSION_SAME_M: f32 = 4.0;
pub const EXPLOSION_SAME_MS: u64 = 1_500;
/// The farthest from its reporter an explosion is taken (its game cannot see farther anyway).
pub const EXPLOSION_REACH_M: f32 = 400.0;
/// A player's explosions a second, and the burst (a car bomb chain, a minigun of grenades).
pub const EXPLOSION_RATE: f64 = 8.0;
pub const EXPLOSION_BURST: f64 = 16.0;

#[derive(Debug, Clone)]
pub struct Clock {
    /// Minutes of the day at the server's clock 0, and the real milliseconds a game minute lasts (0: stands still).
    start_minutes: f64,
    ms_per_minute: u16,
    /// joaat of the weather's id (0: each game keeps its own).
    pub weather: u32,
    pub weather_name: String,
}

impl Default for Clock {
    fn default() -> Self {
        Clock { start_minutes: 12.0 * 60.0, ms_per_minute: DEFAULT_MS_PER_MINUTE, weather: 0, weather_name: String::new() }
    }
}

impl Clock {
    /// "HH:MM" (or "HH"), else None.
    pub fn parse_time(s: &str) -> Option<(u8, u8)> {
        let mut it = s.trim().splitn(2, ':');
        let h: u8 = it.next()?.trim().parse().ok()?;
        let m: u8 = match it.next() {
            Some(m) => m.trim().parse().ok()?,
            None => 0,
        };
        (h < 24 && m < 60).then_some((h, m))
    }

    /// Sets the time of day it is at `now` (the server's clock, ms).
    pub fn set_time(&mut self, now: u64, hour: u8, minute: u8) {
        let elapsed = self.elapsed_minutes(now);
        self.start_minutes = (f64::from(hour) * 60.0 + f64::from(minute) - elapsed).rem_euclid(24.0 * 60.0);
    }

    /// The pace from `now` on, keeping the time of day it is.
    pub fn set_scale(&mut self, now: u64, ms_per_minute: u16) {
        let (h, m, _) = self.time(now);
        self.ms_per_minute = ms_per_minute;
        self.set_time(now, h, m);
    }

    pub fn set_weather(&mut self, name: &str) {
        let name = name.trim().to_ascii_lowercase();
        self.weather = if name.is_empty() { 0 } else { crate::script::joaat(&name) };
        self.weather_name = name;
    }

    fn elapsed_minutes(&self, now: u64) -> f64 {
        if self.ms_per_minute == 0 { 0.0 } else { now as f64 / f64::from(self.ms_per_minute) }
    }

    /// Hour, minute and second of the day at `now`.
    pub fn time(&self, now: u64) -> (u8, u8, u8) {
        let m = (self.start_minutes + self.elapsed_minutes(now)).rem_euclid(24.0 * 60.0);
        let whole = m.floor();
        ((whole / 60.0) as u8 % 24, (whole % 60.0) as u8, ((m - whole) * 60.0) as u8 % 60)
    }

    pub fn message(&self, now: u64) -> blob::World {
        let (hour, minute, second) = self.time(now);
        blob::World {
            hour,
            minute,
            second,
            frozen: self.ms_per_minute == 0,
            ms_per_minute: self.ms_per_minute,
            weather: self.weather,
        }
    }
}

/// The explosions told lately, to tell each only once.
#[derive(Debug, Default)]
pub struct Explosions {
    recent: Vec<(u64, [f32; 3])>,
    pub told: u64,
    pub same: u64,
    pub refused: u64,
}

impl Explosions {
    /// Whether an explosion at `at`, reported by a player at `from`, is to be told: a real place near its reporter
    /// and not one told already. Counts what it decides.
    pub fn take(&mut self, now: u64, at: [f32; 3], from: Option<[f32; 3]>) -> bool {
        if !at.iter().all(|v| v.is_finite()) || from.is_some_and(|f| dist2(f, at) > EXPLOSION_REACH_M * EXPLOSION_REACH_M) {
            self.refused += 1;
            return false;
        }
        self.recent.retain(|(t, _)| now.saturating_sub(*t) < EXPLOSION_SAME_MS);
        if self.recent.iter().any(|(_, p)| dist2(*p, at) < EXPLOSION_SAME_M * EXPLOSION_SAME_M) {
            self.same += 1;
            return false;
        }
        self.recent.push((now, at));
        self.told += 1;
        true
    }
}

fn dist2(a: [f32; 3], b: [f32; 3]) -> f32 {
    (a[0] - b[0]).powi(2) + (a[1] - b[1]).powi(2) + (a[2] - b[2]).powi(2)
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn the_clock_runs_at_the_games_pace_and_can_be_set() {
        let mut c = Clock::default();
        assert_eq!(c.time(0), (12, 0, 0));
        assert_eq!(c.time(2_000), (12, 1, 0));
        assert_eq!(c.time(1_000), (12, 0, 30));
        assert_eq!(c.time(24 * 60 * 2_000), (12, 0, 0), "a whole day later");
        c.set_time(10_000, 23, 59);
        assert_eq!(c.time(10_000), (23, 59, 0));
        assert_eq!(c.time(12_000), (0, 0, 0), "past midnight");
        c.set_scale(12_000, 0);
        assert_eq!(c.time(500_000), (0, 0, 0), "stands still");
        assert!(c.message(500_000).frozen);
        assert_eq!(Clock::parse_time("7:05"), Some((7, 5)));
        assert_eq!(Clock::parse_time("18"), Some((18, 0)));
        assert_eq!(Clock::parse_time("24:00"), None);
        assert_eq!(Clock::parse_time("noon"), None);
        c.set_weather("AM_Sunny");
        assert_eq!(c.weather, crate::script::joaat("am_sunny"));
        c.set_weather("");
        assert_eq!(c.weather, 0);
        let m = Clock::default().message(2_000);
        assert_eq!(blob::read_world(&blob::world(&m)), Some(m));
    }

    #[test]
    fn an_explosion_is_told_once_and_only_near_its_reporter() {
        let mut e = Explosions::default();
        let me = Some([0.0, 0.0, 0.0]);
        assert!(e.take(0, [10.0, 0.0, 0.0], me));
        assert!(!e.take(100, [11.0, 1.0, 0.0], Some([20.0, 0.0, 0.0])), "another game had the same one");
        assert!(e.take(100, [30.0, 0.0, 0.0], me), "another place");
        assert!(e.take(2_000, [10.0, 0.0, 0.0], me), "the same place, later: a new one");
        assert!(!e.take(2_000, [1000.0, 0.0, 0.0], me), "too far from its reporter");
        assert!(!e.take(2_000, [f32::NAN, 0.0, 0.0], me));
        assert_eq!((e.told, e.same, e.refused), (3, 1, 2));
    }
}
