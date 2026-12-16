---
name: vimp-add-sync-feature
description: >-
  End-to-end runbook for implementing a new VI:MP synchronization feature across proto, server,
  C++ client, vimp.ini, server.cfg, tests, and protocol documentation. Use when adding any new
  synced entity state, world state, event, or vehicle/NPC/player behavior.
---

# Adding a VI:MP Sync Feature

Follow these steps in order:

1. **Wire format (`proto/src/lib.rs`, `proto/src/blob.rs`, `client/wire.h`):**
   - Prefer a new `NODE_*`, `EVENT_*`, or `KIND_*` blob (or optional trailing bits/fields) so 0.2.x/0.3.0 peers stay compatible.
   - Add a `KIND_HELLO_<FEATURE>` capability handshake if the server needs to send new messages or keep state for capable clients.
   - Add Rust round-trip unit tests in `proto/src/lib.rs` or `proto/src/blob.rs`.
2. **Server logic (`server/src/`):**
   - Gate behind a `Config` boolean (default `false`) and parse its `vimp_*` convar in `server/src/main.rs`.
   - Enforce reach limits, rate limits (`combat::Bucket`), and bounded map sizes to prevent memory growth.
   - Add unit tests in the module and an end-to-end simulation test in `server/tests/sim.rs`.
3. **Client logic (`client/`):**
   - Verify every GTA VI native hash and signature in `C:\Projects\vicehook\sdk\inc\natives.h`.
   - Wrap all native calls in POD-only `__try`/`__except` SEH helpers.
   - Gate behind a `g_cfg.*` flag (default `false`) loaded in `client/vimp.cpp` and documented in `client/vimp.ini.example`.
   - Make that flag settable in the launcher (no loose `vimp.ini` keys): `GAME_SETTINGS` in `cli/src/window.rs`, `ADVANCED()` in `launcher/app.js`, and its `game.<key>` label in `launcher/locales/en.json`.
   - Emit a 60-second summary line to `vimp.log` with counters (sent, received, applied, errors).
4. **Docs & verification:**
   - Document the wire format in `docs/PROTOCOL.md` and add the in-game test steps to `docs/SYNC-TEST-CHECKLIST.md`.
   - Run `cargo test -p vimp-proto -p vimp-server -p vimp-netbench` and `cmake --build build\client --config Release --target vimp`.
