# Sync Plan In-Game Test Checklist (S35)

Every new feature in Phases 0–6 ships **OFF by default** in `server.cfg` and `vimp.ini` until tested in-game and verified via its 60-second `vimp.log` counter line. Once a feature passes its two-player test with zero errors, flip its default to `1` / `on` in the next beta.

## Phase 0 — Network Transport & Scheduling (N1–N12)

| Id | Server `server.cfg` convar | Default | How to test | Pass criteria |
| --- | --- | --- | --- | --- |
| N1 | `set vimp_net_batch on` | `off` | Join with 2+ players, inspect `net:` / `vimp-netbench` | Multi-item `REL_BATCH` & piggybacked ACKs; zero stalls |
| N2 | `set vimp_net_rto on` + `set vimp_net_fast_retransmit on` | `off` | Test over lossy internet / `vimp-netbench --profile bad` | Lower event p99 and join time; zero stuck items |
| N3 | `set vimp_net_quant on` | `off` | 2+ players driving & walking | ~29% lower `down_kbps`, no position jitter |
| N4 | `set vimp_net_delta on` | `off` | Many stationary entities | Lower `down_kbps` when standing still, zero drift |
| N5 | `set vimp_priority_sync on` + `set vimp_net_budget_kbps 256` | `off` / `0` | 32–64 bots + NPCs | Bandwidth stays near budget; near players stay smooth |
| N10 | `set vimp_congestion_control on` | `off` | High-loss client | Far entities throttle cleanly, near entities unaffected |
| N11 | `set vimp_max_dgram_bytes 1200` | `1200` | Default MTU | No fragmentation |
| N12 | `set vimp_session_token on` | `off` | Normal play + spoofed UDP packet | `spoof_dropped` increments on forged packet; normal play unaffected |

## Phase 1 — Cheap & Visible (S1–S8)

| Id | Client `vimp.ini` / Server `server.cfg` | Default | 60 s log prefix | In-game test |
| --- | --- | --- | --- | --- |
| S1 | `npc_outfit_ref=1` | `0` | `npcs:` | Already in develop; verify NPC copies match original clothes |
| S2/S3 | `world_sync=1` / `vimp_world on` | `1` / `on` | `world:` | Already in develop; verify `worldtime` and `worldweather` sync |
| S4 | `object_sync=1` / `set vimp_object_sync on` | `0` / `off` | `objects:` | Break a street object; second player joins late and sees it broken |
| S5 | `ped_activity_sync=1` | `0` | `activity:` | Trigger a scenario on ped/player; remote copy replays it |
| S6 | `veh_horn=1`, `veh_indicators=1`, `veh_engine=1`, `veh_siren=1` | `0` | `veh polish:` | Honk, toggle indicators, engine, siren audio on remote car copy |
| S7 | `veh_radio=1` | `0` | `veh polish:` | Switch radio station as driver; verify station synced |
| S8 | `veh_locks=1` | `0` | `veh polish:` | Lock/unlock doors, open hood/trunk; verify copy matches |

## Phase 2 — NPC Behavior & Handover (S9–S12)

| Id | Client `vimp.ini` / Server `server.cfg` | Default | 60 s log prefix | In-game test |
| --- | --- | --- | --- | --- |
| S9 | `npc_reactions=1` | `0` | `npcs:` | Knock down or scare a shared NPC; remote copy reacts |
| S10 | `npc_handover=1` / `set vimp_npc_handover on` | `0` / `off` | `npcs:` | Owner walks away or disconnects; nearby player takes over NPC without respawn |
| S11 | `npc_dedup=1` | `0` | `npcs:` | Two players walk into same crowd; verify no double-spawned identical peds |
| S12 | `npc_in_vehicles=1` | `0` | `npcs:` | NPC seated in shared vehicle appears seated in remote copy |

## Phase 3 — Shared Traffic (S13–S16)

| Id | Client `vimp.ini` / Server `server.cfg` | Default | 60 s log prefix | In-game test |
| --- | --- | --- | --- | --- |
| S13 | `traffic_sync=1` / `set vimp_traffic_sync on` | `0` / `off` | `traffic:` | Driven ambient traffic shared up to `traffic_max` (12) |
| S14/S15 | `parked_sync=1` / `set vimp_parked_sync on` | `0` / `off` | `traffic:` | Parked cars shared up to `parked_max` (16); entering one matches existing entity |
| S16 | `traffic_handover=1` / `set vimp_traffic_handover on` | `0` / `off` | `traffic:` | Owner drives away; nearby player takes over traffic vehicle |

## Phase 4 — Police & Crime (S17–S21)

| Id | Client `vimp.ini` / Server `server.cfg` | Default | 60 s log prefix | In-game test |
| --- | --- | --- | --- | --- |
| S17 | `wanted_sync=1` / `set vimp_crime_sync on` | `0` / `off` | `crime:` | Gain wanted stars; verify `NODE_WANTED` synced |
| S18/S19 | `npc_combat_sync=1` | `0` | `npcs:` | Armed/police NPCs show weapon and shots |
| S20/S21 | `robbery_sync=1`, `alarm_sync=1` / `set vimp_crime_sync on` | `0` / `off` | `crime:` | Trigger car alarm / robbery / register loot; late joiner sees state, double-loot blocked |

## Phase 5 — Player & Vehicle Polish (S22–S31)

| Id | Client `vimp.ini` | Default | 60 s log prefix | In-game test |
| --- | --- | --- | --- | --- |
| S22 | `reload_sync=1` | `0` | `polish:` | Reload weapon; remote copy plays reload |
| S23 | `driveby_sync=1` | `0` | `polish:` | Shoot from vehicle; copy aims and fires |
| S24–S26 | `veh_bikes=1`, `veh_boats=1`, `veh_aircraft=1` | `0` | `polish:` | Ride bike, boat, heli/plane with 2 players |
| S27 | `veh_damage_sync=1` | `0` | `polish:` | Crash car; deformation/detached parts synced |
| S28 | `ped_props_sync=1` | `0` | `polish:` | Held props / hair / overlays synced |
| S29 | `injured_walk_sync=1` | `0` | `polish:` | Drop below 60 HP; injured gait synced |
| S30 | `projectile_sync=1` (+ `explosion_sync=1`) | `0` | `polish:` / `boom:` | Throw grenade; projectile and explosion seen by both |
| S31 | `parachute_sync=1` | `0` | `polish:` | Jump and open parachute; remote copy skydives and opens chute |

## Phase 6 — Stability & Diagnostics (S32–S34)

- **S32**: `cargo test -p vimp-server --test sim soak_one_hour_keeps_counters_bounded` passes (1 simulated hour, bounded queues & tables).
- **S33**: 32- and 64-player runs verified in `docs/NETBENCH-PHASE0.md`.
- **S34**: Set `sync_scoreboard=1` (`scoreboard_key=F4`) in `vimp.ini` and press **F4** in game to log a live `scoreboard(F4):` summary of RTT, remotes, vehicles, NPCs, traffic, objects, and crime state.
