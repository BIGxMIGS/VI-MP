//! Interest management helpers and script-visible entity summary (routing buckets, LOD).
//!
//! The server's authoritative entity list lives in [`crate::Core`]; this module holds shared
//! helpers and types scripts read through the runtime.

use std::collections::{BTreeMap, HashMap};

use vimp_proto::{ENTITY_PED, ENTITY_PLAYER, ENTITY_VEHICLE};

pub const DEFAULT_BUCKET: i32 = 0;

/// N5 / N10: Per-client priority accumulator scheduler for entity poses under a byte budget.
/// Near / fast / player entities accumulate priority every tick and get 20–60 Hz; far / stationary / parked
/// entities accumulate slower (~3–5 Hz). When N10 congestion control sees elevated loss or RTT, far entities
/// (> 50 m) are throttled further to protect near entities and reliable traffic.
#[derive(Debug, Default)]
pub struct PriorityScheduler {
    acc: HashMap<u16, f32>,
}

impl PriorityScheduler {
    /// Selects which entities from `candidates` (`(net, kind, dist_sq, speed, parked)`) should be sent this tick,
    /// respecting `budget_bytes` (0 = unlimited) and `congestion` (0.0 = healthy .. 1.0 = severe loss/RTT).
    pub fn pick(
        &mut self,
        candidates: &[(u16, u8, f32, f32, bool)],
        entry_bytes: usize,
        budget_bytes: usize,
        congestion: f32,
    ) -> Vec<u16> {
        let cong = congestion.clamp(0.0, 1.0);
        let mut scored: Vec<(f32, u16)> = Vec::with_capacity(candidates.len());
        for &(net, kind, dist_sq, speed, parked) in candidates {
            let base = if parked {
                0.20
            } else {
                match kind {
                    ENTITY_PLAYER => 1.0,
                    ENTITY_VEHICLE => 1.0,
                    ENTITY_PED => 0.55,
                    _ => 0.4,
                }
            };
            let dist_f = if dist_sq <= 35.0 * 35.0 {
                1.0
            } else if dist_sq <= 100.0 * 100.0 {
                0.55
            } else if dist_sq <= 200.0 * 200.0 {
                0.25
            } else {
                0.15
            };
            let speed_f = if speed > 8.0 {
                1.35
            } else if speed > 1.0 {
                1.0
            } else {
                0.5
            };
            // N10: under congestion, throttle far entities (> 50 m) first.
            let cong_f = if cong > 0.0 && dist_sq > 50.0 * 50.0 { 1.0 - 0.65 * cong } else { 1.0 };
            let delta = (base * dist_f * speed_f * cong_f).max(0.05);
            let e = self.acc.entry(net).or_insert(1.0);
            *e = (*e + delta).min(10.0);
            if *e >= 1.0 {
                scored.push((*e, net));
            }
        }
        // Keep accumulator bounded to currently visible entities.
        if self.acc.len() > candidates.len() + 64 {
            let live: std::collections::HashSet<u16> = candidates.iter().map(|c| c.0).collect();
            self.acc.retain(|k, _| live.contains(k));
        }
        scored.sort_by(|a, b| b.0.total_cmp(&a.0).then_with(|| a.1.cmp(&b.1)));
        let max_entries = if budget_bytes == 0 {
            usize::MAX
        } else {
            (budget_bytes / entry_bytes.max(1)).max(1)
        };
        let mut chosen = Vec::with_capacity(scored.len().min(max_entries));
        for (_, net) in scored.into_iter().take(max_entries) {
            if let Some(a) = self.acc.get_mut(&net) {
                *a = 0.0;
            }
            chosen.push(net);
        }
        chosen
    }

    pub fn forget(&mut self, net: u16) {
        self.acc.remove(&net);
    }
}

/// Snapshot of one networked entity for server Lua (`GetEntityCoords`, routing buckets...).
#[derive(Debug, Clone, Copy, PartialEq)]
pub struct EntityView {
    pub net: u16,
    pub kind: u8,
    pub owner: u16,
    pub bucket: i32,
    pub pos: Option<[f32; 3]>,
}

/// Whether a snapshot tick should carry this entity's poses (LOD by distance).
///
/// Near entities update every tick; far ones skip some ticks to match FiveM-style sync delay bands.
pub fn pose_lod_skip(tick: u64, net: u16, dist_sq: f32) -> bool {
    let interval = if dist_sq <= 35.0 * 35.0 {
        1
    } else if dist_sq <= 125.0 * 125.0 {
        1
    } else if dist_sq <= 250.0 * 250.0 {
        2
    } else if dist_sq <= 500.0 * 500.0 {
        4
    } else {
        8
    };
    if interval <= 1 {
        return false;
    }
    (tick.wrapping_add(net as u64)) % interval as u64 != 0
}

pub fn entity_type_label(kind: u8) -> &'static str {
    match kind {
        ENTITY_PLAYER => "ped",
        ENTITY_VEHICLE => "vehicle",
        _ => "object",
    }
}

/// Maps `vimp_world_mode` to replicated client convars (`players_only`, `empty_world`).
pub fn world_mode_convars(mode: &str) -> (&'static str, &'static str) {
    match mode.trim().to_ascii_lowercase().as_str() {
        "local" => ("0", "0"),
        _ => ("1", "1"), // `empty` and anything else: players only, empty world sphere
    }
}

#[derive(Debug, Default)]
pub struct ScriptEntities(BTreeMap<u16, EntityView>);

impl ScriptEntities {
    pub fn replace(&mut self, rows: impl IntoIterator<Item = EntityView>) {
        self.0.clear();
        for r in rows {
            self.0.insert(r.net, r);
        }
    }

    pub fn get(&self, net: u16) -> Option<&EntityView> {
        self.0.get(&net)
    }

    pub fn nets(&self) -> impl Iterator<Item = u16> + '_ {
        self.0.keys().copied()
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn lod_near_is_every_tick() {
        assert!(!pose_lod_skip(0, 1, 10.0 * 10.0));
        assert!(!pose_lod_skip(99, 5, 20.0 * 20.0));
    }

    #[test]
    fn lod_far_skips_some_ticks() {
        let d = 600.0 * 600.0;
        let mut skipped = 0;
        for t in 0..32 {
            if pose_lod_skip(t, 3, d) {
                skipped += 1;
            }
        }
        assert!(skipped >= 20, "far LOD should skip most ticks, got {skipped}/32");
    }

    #[test]
    fn world_mode_maps() {
        assert_eq!(world_mode_convars("empty"), ("1", "1"));
        assert_eq!(world_mode_convars("local"), ("0", "0"));
    }
}