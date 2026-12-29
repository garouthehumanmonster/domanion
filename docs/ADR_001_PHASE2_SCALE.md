# ADR 001: Phase 2 Scale Override (Model Roster & Replay Capacity)

- **Status:** Accepted
- **Date:** 2026-12-29
- **Scope:** `src/render/entity_types.hpp`, `src/render/gl_bindings.hpp`, `src/bridge/replay_save.hpp`
- **Engine Lock:** C++23 + OpenGL 4.6 Core AZDO (unchanged; `src/sim/` untouched)

## Context
Phase 2 expands the full 8-era unit, building, and wonder roster beyond the initial 128-model cap and enables full-length 4-player soak/match replay capture without silent command or checkpoint truncation.

## Decision
1. **Model & Indirect Bucket Cap:** Raise `MAX_MODELS` from `128` to `160` and `MAX_BUCKETS` (`RON_MAX_BUCKETS`) from `384` to `480` (`160 * 3` LOD levels).
   - Preserves `static_assert(MAX_BUCKETS <= 512u)` for single-workgroup Blelloch prefix scan in `entity_cull_scan.comp`.
   - Total GPU VRAM delta: **+2,560 bytes** (`entity_indirect` +1,920 B, `entity_counters` +384 B, `model_marks_ssbo` +256 B), keeping `VramLedger` far below the 2,304 MiB ceiling.
2. **Replay Log Capacity:** Raise `REPLAY_MAX_COMMANDS` from `16,384` to `131,072` (matching `CommandBus::MAX_REPLAY_COMMANDS`) and `REPLAY_MAX_HASHES` from `1,024` to `4,096`.
   - `sizeof(ReplayLog)` increases from `598,064 B` (~0.57 MiB) to `4,489,264 B` (~4.28 MiB).
   - Fits within `MatchMemory` (`MiB(512)` virtual / `MiB(16)` initial commit); standalone test arenas allocate `8 MiB`.

## Verification & Rollback
- **Verification:** `python tools/gate_check.py` passes `LINT`, `MANIFEST_SYNC`, `BINDINGS`, `TEST_DEBUG`, `TEST_RELEASE`, and `RENDER_TESTS`; `ReplayLog_SaturationAndTruncation` validates the exact truncation boundary without hashing 4,098 full `SimState` snapshots.
- **Rollback:** Revert the three constants (`160 -> 128`, `480 -> 384`, `131072 -> 16384`, `4096 -> 1024`) and restore test arena size to `4u << 20`.
