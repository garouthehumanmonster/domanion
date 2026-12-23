# VS-11 — Vertical Slice Behavioral & State-Machine Tests (Ticket T1.2)

## Player-Visible Goal
Closes the "green-test illusion" gap by testing the actual unified `SimWorld::step_match_tick()` combat loop, deterministic in-place reset (proving zero leaked state across `Ctrl+F5` / rematch), and `AppUiState` screen/modal mutex invariants.

## Allowed Files
- `tests/test_vertical_slice.cpp` (new, <= 180 LOC: 3 targeted behavioral tests)
- `CMakeLists.txt` (add `tests/test_vertical_slice.cpp` to `RON_TEST_SOURCES`)

## Explicitly Frozen Non-Goals
- Zero changes to `src/` production code, `SimState` POD layout, or existing test assertions.

## Verification Steps
1. Run `python tools/gate_check.py` — verify all 12/12 stages PASS (`TEST_DEBUG` & `TEST_RELEASE` climb from `128 → 131` passed, parity stays `0xaab314453e2cc3fe`).
