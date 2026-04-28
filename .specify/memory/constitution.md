<!--
SYNC IMPACT REPORT
==================
Version change: [TEMPLATE] → 1.0.0 (initial ratification)

Modified principles: N/A (first version)

Added sections:
  - Core Principles (I–VI)
  - Performance & Binary Constraints
  - Development Workflow
  - Governance

Templates updated:
  ✅ .specify/memory/constitution.md (this file)
  ✅ .specify/templates/plan-template.md (Constitution Check gates updated)
  ✅ .specify/templates/tasks-template.md (Implementation Strategy updated)
  ⚠  .specify/templates/spec-template.md (no changes required — already agnostic)

Follow-up TODOs:
  - None. All placeholders resolved.
-->

# Doorway Counter in C — Constitution

## Core Principles

### I. Spec-First Development

Every feature MUST have a spec entry before any code is written.
Specifications define WHAT the system does and WHY; plans define HOW.
No implementation task may begin without a corresponding spec.md and plan.md
in the feature directory under `specs/`.

API contracts defined in `specs/*/contracts/` are binding — implementation
MUST NOT deviate from them without a spec amendment.

### II. Test-First (NON-NEGOTIABLE)

TDD is mandatory for all pure functions:

- Tests MUST be written before implementation code.
- Tests MUST be run and confirmed to FAIL before the implementation is written.
- The Red → Green → Refactor cycle is strictly enforced.
- Pure-C modules (`counter.c`, `tracker.c`, `db.c`, `calibration_math.c`)
  MUST each have a corresponding unit test file in `tests/`.
- A task is NOT complete until `ctest --test-dir build --output-on-failure`
  passes with no failures.

### III. Performance Budget (NON-NEGOTIABLE)

The compiled binary MUST stay within these hard limits at runtime:

- Total RSS memory: ≤ 15 MB (including model weights).
- No dynamic allocation (`malloc`/`new`) in the hot path
  (camera read → YOLO detect → track → cross → JPEG encode loop).
- All hot-path buffers MUST be statically sized and allocated once at startup.
- Violation of this principle MUST be documented in the plan's
  Complexity Tracking table with explicit justification.

### IV. Single Camera Owner

Exactly one process MUST own the camera device at any time.

- The worker thread opens `cv::VideoCapture` when a session starts.
- It MUST call `cap.release()` before the browser can access the camera.
- No two threads or processes may hold the camera handle simultaneously.
- Camera reconnection logic MUST reset track history to prevent phantom crossings.

### V. No Build Step for Web Frontend

The browser UI MUST remain vanilla HTML/JS/CSS — no npm, no webpack,
no transpilers, no bundlers.

- New Python/pip dependencies in the reference project require written justification.
- New C/C++ dependencies MUST be added via CMake `FetchContent` with a pinned
  version tag (e.g., `GIT_TAG v1.7.18`).
- The frontend HTML/JS copied from the Python reference project MUST work
  with the C binary's REST + WebSocket API unchanged.

### VI. Hybrid Implementation Pattern (NON-NEGOTIABLE)

All implementation work MUST use the hybrid speckit + superpowers workflow:

1. **Spec phase** (`/speckit-specify`): define WHAT and WHY.
2. **Plan phase** (`/speckit-plan`): define HOW (architecture, file layout).
3. **Tasks phase** (`/speckit-tasks`): generate `tasks.md` with bite-sized tasks.
4. **Execution phase**: MUST use `superpowers:subagent-driven-development`.
   - Each task in `tasks.md` is dispatched to a **fresh subagent**.
   - The orchestrating agent reviews output between tasks.
   - Tasks marked `[P]` MAY be dispatched in parallel as separate subagents.
5. No task in `tasks.md` may be executed in the main session context
   without invoking the subagent-driven-development skill.

This pattern is mandatory because it produces isolated, reviewable work units
and prevents context accumulation errors in long implementation runs.

## Performance & Binary Constraints

- Target runtime memory: ~10 MB (≤15 MB hard cap).
- Target binary size: ≤30 MB (Release build, statically linked libs).
- Target FPS on x86-64: ≥25 FPS with YOLOv8n via OpenCV DNN.
- Target FPS on Raspberry Pi 4: ≥15 FPS.
- CMake build MUST support cross-compilation to ARMv7 hard-float via
  `scripts/toolchain-rpi4.cmake` without source changes.
- JPEG quality for MJPEG stream: 70% (balance of quality vs. bandwidth).
- Event ring buffer: 256 slots (circular, oldest overwritten on overflow).
- Track table: 32 slots max, age-out after 30 frames without match.

## Development Workflow

- **Commit format**: `type(scope): description`
  Types: `feat`, `fix`, `test`, `docs`, `refactor`, `chore`
  Example: `feat(counter): add line-crossing detection with ROI guard`
- **Branch naming**: managed by `/speckit-git-feature` hook (sequential `NNN-feature-name`).
- **Speckit commands in order**: `/speckit-specify` → `/speckit-plan` →
  `/speckit-tasks` → `superpowers:subagent-driven-development`.
- **Review gates**:
  - After spec: run `/speckit-analyze` to verify consistency.
  - After each subagent task: review output before dispatching next task.
  - Before merge: all `ctest` tests MUST pass; binary MUST start and serve
    `GET /api/health` with `model_loaded: true`.
- **Reference implementation**: `C:\Users\User\Desktop\UTA\vs code\Claude practice`
  (Python/FastAPI). This directory MUST NOT be modified.
- **Data compatibility**: SQLite DB schema and profile JSON format MUST remain
  compatible with the Python reference so data files are interchangeable.

## Governance

This constitution supersedes all other project practices and preferences.
Amendments require:

1. A written rationale explaining why the current principle is insufficient.
2. An updated version number (MAJOR.MINOR.PATCH per semantic versioning).
3. Updates to all affected templates (plan, tasks, spec) in the same commit.
4. A migration plan if existing `specs/` directories are affected.

All implementation tasks MUST verify compliance with Principles I–VI before
marking a task complete. Complexity violations MUST be documented in the
plan's Complexity Tracking table — undocumented violations are a blocking
review finding.

The CLAUDE.md guidance file governs runtime development behaviour for the
Claude Code agent and supplements (but does not override) this constitution.

**Version**: 1.0.0 | **Ratified**: 2026-04-27 | **Last Amended**: 2026-04-27
