---
description: "Task list for Doorway People Counter — C Port"
---

# Tasks: Doorway People Counter — C Port

**Input**: Design documents from `specs/001-c-port-counter/`
**Prerequisites**: plan.md ✅ spec.md ✅ research.md ✅ data-model.md ✅ contracts/api.md ✅

**TDD Note**: Per Constitution II, test tasks for pure-C modules MUST be written
and confirmed failing BEFORE their implementation tasks.

**Execution**: ALL tasks MUST be executed via `superpowers:subagent-driven-development`
(Constitution VI). Tasks marked `[P]` may be dispatched as parallel subagents.

## Format: `[ID] [P?] [Story?] Description`

- **[P]**: Can run in parallel (different files, no dependencies)
- **[Story]**: US1=Calibration, US2=LiveCounting, US3=History, US4=Profiles

---

## Phase 1: Setup

**Purpose**: Project scaffolding, build system, vendored dependencies, test runner.

- [x] T001 Create directory structure: `src/`, `tests/`, `third_party/`, `models/`, `web/js/`, `web/css/`, `scripts/`, `data/`, `profiles/`
- [x] T002 Download mongoose v7.14: `third_party/mongoose.c` + `third_party/mongoose.h`
- [x] T003 Create minimal test runner at `tests/test_runner.h` (CHECK/RUN/SUMMARY macros)
- [x] T004 Write `CMakeLists.txt` with: OpenCV, SQLite3, Threads find_package; cJSON FetchContent v1.7.18; mongoose static lib; doorway_core + doorway_cv + doorway_stream libs; doorway-counter binary; 4 test targets
- [x] T005 Verify CMake configures: `cmake -B build` exits without error

**Checkpoint**: `cmake -B build` succeeds. Test targets declared (will fail to link until sources added).

---

## Phase 2: Foundational

**Purpose**: Pure-C core modules. MUST complete before any user story. TDD enforced.

- [x] T006 [P] Create all header files in `src/`: `types.h`, `counter.h`, `tracker.h`, `profile.h`, `db.h`, `config.h`, `camera.h`, `detector.h`, `calibration_math.h`, `calibration.h`, `quality.h`, `overlay.h`, `stream.h`
- [x] T007 [P] Write failing tests for counter: `tests/test_counter.c` (detect_crossing 4 dirs, is_inside_roi, occupancy floor, event ring)
- [x] T008 [P] Write failing tests for tracker: `tests/test_tracker.c` (bbox_iou, track create, match, age-out, prev_cx reset)
- [x] T009 [P] Write failing tests for db: `tests/test_db.c` (open :memory:, session lifecycle, event insert, orphan cleanup)
- [x] T010 [P] Write failing tests for calibration math: `tests/test_calibration_math.c` (order_quad, midpoint_line, direction_upper, direction_lower)
- [x] T011 Confirm all 4 test binaries fail to compile (sources missing) — verify TDD gate
- [x] T012 [P] Implement `src/counter.c`: detect_crossing, is_inside_roi (ray-casting), counter_update, event_ring_init/push/pop
- [x] T013 [P] Implement `src/tracker.c`: bbox_iou, tracker_init, tracker_update (greedy IoU match, age-out, new track)
- [x] T014 [P] Implement `src/db.c`: db_open, db_close, db_cleanup_orphans, db_session_start, db_session_end, db_event_insert
- [x] T015 [P] Implement `src/calibration_math.c`: order_quad, midpoint_counting_line, infer_inside_direction
- [x] T016 Run all 4 unit tests; confirm all pass: `ctest --test-dir build --output-on-failure`
- [x] T017 [P] Implement `src/config.c`: read PORT, CAMERA_INDEX, MODEL_PATH, DB_PATH, WEB_DIR, PROFILES_DIR from env with defaults
- [x] T018 [P] Implement `src/profile.c`: uuid4_gen, profile_load, profile_save, profile_delete, profile_flip_direction (cJSON)

**Checkpoint**: `ctest` → 4/4 pass. doorway_core lib compiles clean.

---

## Phase 3: User Story 1 — First-Time Camera Calibration (P1)

**Goal**: User can complete the 8-step calibration wizard and save a profile.

**Independent Test**: Fresh install → open browser → complete calibration → verify `profiles/{uuid}.json` created on disk.

### Foundational CV modules for US1

- [ ] T019 [P] [US1] Implement `src/camera.cpp`: camera_open, camera_read, camera_close (OpenCV VideoCapture, pure-C API)
- [ ] T020 [P] [US1] Implement `src/detector.cpp`: detector_init (load YOLOv8n ONNX), detector_run (blob→forward→NMS, person class only), detector_free, detector_is_loaded
- [ ] T021 [P] [US1] Implement `src/quality.cpp`: quality_assess (lighting LAB, door visibility Canny, crowding stub, camera distance Otsu)
- [ ] T022 [P] [US1] Implement `src/calibration_math.c` is already done (T015). Implement `src/calibration.cpp`: calibration_run (Canny+contours+heatmap scoring, order_quad, counting line, annotated JPEG), calib_result_free
- [ ] T023 [US1] Implement `src/overlay.cpp`: overlay_draw (ROI poly, counting line, arrow, IN/OUT labels, track bboxes, FPS HUD), jpeg_encode_bgr

### HTTP handlers for US1

- [ ] T024 [US1] Implement `src/stream.c` Part 1: shared_state_init, shared_state_write_frame, parse_multipart_frames, send_json, send_error helpers
- [ ] T025 [US1] Implement `src/stream.c` Part 2: handle_calibrate (POST /api/calibrate/frames + /api/calibrate/retry), handle_profiles create+get (POST /api/profiles, GET /api/profiles/:id)
- [ ] T026 [US1] Implement `src/stream.c` Part 3: stream_event_handler skeleton — route dispatch, static file serving (GET /**), GET /api/health, stream_set_globals
- [ ] T027 [US1] Implement `src/main.c` skeleton: config_load, db_open + cleanup_orphans, detector_init, mongoose start, poll loop (no worker thread yet)
- [ ] T028 [US1] Export ONNX model: run `python -c "from ultralytics import YOLO; YOLO('yolov8n.pt').export(format='onnx',opset=12); ..."` → copy to `models/yolov8n.onnx`
- [ ] T029 [US1] Copy frontend assets: `cp -r ../Claude\ practice/frontend/. web/`
- [ ] T030 [US1] Build binary: `cmake --build build --target doorway-counter` — no errors
- [ ] T031 [US1] Manual test: start binary → open browser → complete 8-step calibration wizard → verify `profiles/{uuid}.json` written to disk

**Checkpoint**: US1 independently verified. Profile file exists after wizard completion.

---

## Phase 4: User Story 2 — Live People Counting Session (P1)

**Goal**: User starts a session, sees live annotated stream, in/out counter updates in real time.

**Independent Test**: Existing profile → start session → walk through camera frame → IN count increments in browser within 1 second.

- [ ] T032 [US2] Implement `src/stream.c` Part 4: push_mjpeg_frame (MG_EV_POLL), drain_ws_events (MG_EV_POLL), GET /stream handler, WS /ws/counts upgrade
- [ ] T033 [US2] Implement `src/stream.c` Part 5: handle_sessions — POST /api/sessions/start (sets g_state->worker_running=1), POST /api/sessions/:id/end, pause, resume
- [ ] T034 [US2] Implement worker thread in `src/main.c`: camera_read loop → detector_run → tracker_update → crossing detection → counter_update → event_ring_push + db_event_insert → overlay_draw → jpeg_encode_bgr → shared_state_write_frame
- [ ] T035 [US2] Implement graceful shutdown in `src/main.c`: SIGINT/SIGTERM handler, worker join, mongoose free, db close
- [ ] T036 [US2] Rebuild binary: `cmake --build build` — no errors
- [ ] T037 [US2] Manual test: start binary → open existing profile → start session → walk through frame → verify IN/OUT count updates in browser

**Checkpoint**: US2 independently verified. Crossing events appear in browser within 1 second.

---

## Phase 5: User Story 3 — Session History & Data Export (P2)

**Goal**: User views past session totals and downloads a CSV of crossing events.

**Independent Test**: End a session with crossings → navigate to profile history → download CSV → verify row count matches recorded crossings.

- [ ] T038 [P] [US3] Implement `src/stream.c` Part 6: GET /api/sessions?profile_id=... (list sessions from SQLite)
- [ ] T039 [P] [US3] Implement `src/stream.c` Part 7: GET /api/sessions/:id/events (return event array JSON)
- [ ] T040 [US3] Implement `src/stream.c` Part 8: GET /api/sessions/:id/export (stream CSV response with id,timestamp,direction,occupancy)
- [ ] T041 [US3] Rebuild + manual test: end session → open history page → verify session listed with correct in/out totals → download CSV → verify contents

**Checkpoint**: US3 independently verified. CSV download contains correct event data.

---

## Phase 6: User Story 4 — Multi-Profile Management (P3)

**Goal**: User can manage multiple door profiles (list, delete, flip direction, export/import).

**Independent Test**: Create two profiles → delete one → verify home page shows only the remaining profile.

- [ ] T042 [P] [US4] Implement `src/stream.c` Part 9: GET /api/profiles (list all profiles from profiles/ dir)
- [ ] T043 [P] [US4] Implement `src/stream.c` Part 10: PATCH /api/profiles/:id/direction (flip direction, update live if active), DELETE /api/profiles/:id
- [ ] T044 [US4] Rebuild + manual test: create two profiles → delete one → verify home page shows only one → flip direction on remaining → verify overlay arrow reverses in stream

**Checkpoint**: US4 independently verified. Profile management works without affecting other sessions.

---

## Phase 7: Polish & Cross-Cutting Concerns

- [ ] T045 [P] Add RPi4 cross-compile toolchain: `scripts/toolchain-rpi4.cmake` (arm-linux-gnueabihf, NEON flags)
- [ ] T046 [P] Add `.gitignore` entries: `data/`, `profiles/`, `build/`, `build-rpi/`, `models/*.onnx`, `.superpowers/`
- [ ] T047 Release build: `cmake -B build-release -DCMAKE_BUILD_TYPE=Release && cmake --build build-release`
- [ ] T048 Verify binary size: `ls -lh build-release/doorway-counter` — target ≤30 MB
- [ ] T049 Memory check: start binary + active session → `ps aux | grep doorway-counter` → verify RSS ≤ 15 MB
- [ ] T050 Run full test suite: `ctest --test-dir build-release --output-on-failure` — all pass
- [ ] T051 Final git commit: `git add -A && git commit -m "feat: C port complete — single binary doorway counter"`

---

## Dependencies & Execution Order

### Phase Dependencies

- **Setup (Phase 1)**: No dependencies — start immediately
- **Foundational (Phase 2)**: Depends on Phase 1 completion — BLOCKS all user stories
- **US1 Calibration (Phase 3)**: Depends on Phase 2 — first user story to implement
- **US2 Live Counting (Phase 4)**: Depends on Phase 3 (requires camera.cpp, detector.cpp, overlay.cpp from US1)
- **US3 History (Phase 5)**: Depends on Phase 4 (requires active session data in db)
- **US4 Profiles (Phase 6)**: Depends on Phase 3 (profile handlers in stream.c)
- **Polish (Phase 7)**: Depends on Phases 3–6

### Within Each Phase

- Tasks marked `[P]` within the same phase have no dependencies on each other and MAY be dispatched as parallel subagents
- TDD constraint: T007–T010 (write tests) MUST precede T012–T015 (implementations)
- T016 (run tests) MUST confirm pass before proceeding to Phase 3

### Parallel Opportunities

```bash
# Phase 2 — parallel subagents after T006 (headers done):
Subagent A: T007 write test_counter.c → T012 implement counter.c
Subagent B: T008 write test_tracker.c → T013 implement tracker.c
Subagent C: T009 write test_db.c     → T014 implement db.c
Subagent D: T010 write test_calibration_math.c → T015 implement calibration_math.c

# Phase 3 — parallel subagents after T018 (profile.c done):
Subagent A: T019 camera.cpp
Subagent B: T020 detector.cpp
Subagent C: T021 quality.cpp
Subagent D: T022 calibration.cpp
# (T023 overlay.cpp depends on none of the above — also parallel)
```

---

## Implementation Strategy

> **Constitution VI — Hybrid Pattern REQUIRED**
> All tasks MUST be executed via `superpowers:subagent-driven-development`.
> Each task dispatches a fresh subagent; the orchestrator reviews before proceeding.
> Tasks marked `[P]` MAY be dispatched as parallel subagents.

### MVP First (US1 + US2 Only)

1. Complete Phase 1: Setup
2. Complete Phase 2: Foundational (TDD gates enforced — ctest 4/4 pass)
3. Complete Phase 3: US1 — Calibration
4. **STOP and VALIDATE**: Profile file created after wizard completion
5. Complete Phase 4: US2 — Live Counting
6. **STOP and VALIDATE**: Walking through frame updates browser counter
7. Deploy/demo — core value delivered

### Full Delivery

1. MVP (above) → foundation + 2 core stories
2. Add Phase 5: US3 — History & Export → test CSV download
3. Add Phase 6: US4 — Multi-Profile → test profile CRUD
4. Phase 7: Polish, release build, memory check, final commit

---

## Notes

- `[P]` = different files, no dependencies — safe to parallelize via subagents
- `[USN]` label maps task to specific user story for traceability
- Constitution II: T007–T010 MUST be written and fail BEFORE T012–T015 are implemented
- Constitution VI: Use `superpowers:subagent-driven-development` for all execution
- Verify `ctest` passes after Phase 2 before starting any user story work
- Each phase checkpoint must pass before the next phase begins
- Reference implementation (do not modify): `C:\Users\User\Desktop\UTA\vs code\Claude practice\`
