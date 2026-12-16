---
description: C++ client (vimp.asi) safety, ViceHook native verification, and feature-flag rules.
---

# VI:MP C++ Client (`client/`) Rules

- **Verify every GTA VI native before calling it:** check the exact name, hash, and parameter types in `C:\Projects\vicehook\sdk\inc\natives.h` (never guess hashes or signatures).
- **Guard game calls with SEH (`__try` / `__except`) in POD-only helpers:** MSVC fails with `C2712` if `__try` appears in a function that constructs C++ objects with destructors (`std::vector`, `std::string`, etc.). Keep every `__try` block in a small leaf helper taking POD/handle parameters.
- **Feature switches:** every new or risky in-game feature goes behind a client option (default `0` / off) in `g_cfg`, documented in `client/vimp.ini.example` and listed in `docs/SYNC-TEST-CHECKLIST.md`.
- **No loose `vimp.ini` keys:** every client option must also be settable in the launcher's Settings: a row in `GAME_SETTINGS` (`cli/src/window.rs`), a row in `GAME()` or `ADVANCED()` (`launcher/app.js`) and its `game.<key>` label in `launcher/locales/en.json`. See "Client options" in `AGENTS.md`. Remove a switch once its experiment is settled.
- **Observability:** each sync subsystem logs a single summary line every 60 seconds with its counters (sent, received, applied, errors) so in-game `vimp.log` reviews never rely on guesswork.
- **Never add game files, dumped game code, or Rockstar / Take-Two assets.**
