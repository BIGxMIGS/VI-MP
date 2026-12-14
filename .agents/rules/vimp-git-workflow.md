---
description: Git branching, release safety, and repository invariants for VI:MP.
---

# VI:MP Git & Repository Invariants

- **Branching:** always branch from `develop` (`publico/develop`), never from `main` and never commit directly to `main`.
- **Language:** all code, comments, commit messages, docs, and release notes are in **English**.
- **Protected invariants (never break):**
  - `cli/src/update.rs` trusted repo list (`REPO`, `REPO_OLD`, `REPO_MOVED`, `REPO_FINAL`) — never remove entries or recreate `bcortezf/VI-MP`.
  - `AppId` in `packaging/installer.iss` (and `cli/src/link.rs`) — never change it.
  - Never commit secrets, tokens, or Cloudflare IDs.
  - Credit any ported GPL-3.0-or-later code in `THIRD_PARTY.md` in the same commit.
- **Releases:** do not bump versions in `Cargo.toml` unless explicitly asked to cut a release.
