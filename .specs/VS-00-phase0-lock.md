# VS-00: Phase 0 — Architecture Guardrails & Repo Hygiene Lock (Ticket T0.1)

## Player-Visible Goal
None (engineering foundation). Establishes enforceable guardrails so all subsequent M0–M1 work shrinks god-files instead of growing them.

## Allowed Files
- `GEMINI.md` (add Section 6 guardrails)
- `tools/gate_check.py` (add `stage_file_ratchet()`)
- `.specs/VS-00-phase0-lock.md` (this micro-spec)
- `.gitignore` / root workspace cleanup (delete stray installers/media & redundant `build_dbg/`)

## Explicitly Frozen Non-Goals
- Zero changes to `src/sim/`, `src/render/`, `src/bridge/`, `src/app/`, `assets/`, or `tools/*_baker/`.
- Do NOT touch `build/` or `build-debug/` conventions expected by `tools/gate_check.py`.

## Verification Steps
1. Archive local dirty WIP (`git checkout -b archive/wip-2026-12 && git add -A && git commit -m "archive: save pre-reset WIP"`), then create `m0/t01-guardrails` from clean `24365ac`.
2. Delete stray root media/installers (`anki-26.11-win-x64.msi`, `m2-res_394p.mp4`, loose `.jpg`/`.ppm`/`.txt`) and `build_dbg/`.
3. Run `python tools/gate_check.py` — verify `LINT`, `FILE_RATCHET`, `MANIFEST_SYNC`, `BINDINGS`, builds, tests, and `xxh64` parity all PASS.
4. Negative check: temporarily append 1 blank line to `src/app/dominion_main.cpp`, confirm `FILE_RATCHET` FAILS, then revert.
