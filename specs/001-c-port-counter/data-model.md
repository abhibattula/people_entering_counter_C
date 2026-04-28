# Data Model: Doorway People Counter — C Port

**Feature**: 001-c-port-counter
**Date**: 2026-04-27

---

## Entities

### Profile

Represents a calibrated door configuration. One profile per physical door.

| Field | Type | Constraints |
|---|---|---|
| `id` | UUID string (36 chars) | Primary key, generated on creation |
| `name` | string (≤100 chars) | Required, non-empty |
| `camera_index` | integer | ≥ 0, default 0 |
| `frame_width` | integer | > 0, set at calibration time |
| `frame_height` | integer | > 0, set at calibration time |
| `roi_polygon` | array of 4 × {x, y} float pairs | Exactly 4 points |
| `counting_line` | {x1, y1, x2, y2} float | Derived from ROI at calibration |
| `inside_direction` | enum: up / down / left / right | Derived, user-adjustable |
| `door_randomly_opens` | boolean | Default false |

**Storage**: One JSON file per profile at `profiles/{id}.json`.
**Compatibility**: JSON schema MUST match the Python reference profile format so files are interchangeable.

**State transitions**:
- Created → Active (session started)
- Active → Idle (session ended)
- Any state → Deleted (profile removed)
- Active: `inside_direction` may be flipped live without ending the session.

---

### Session

A single counting run tied to one profile.

| Field | Type | Constraints |
|---|---|---|
| `id` | UUID string (36 chars) | Primary key |
| `profile_id` | UUID string | Foreign key → Profile.id |
| `started_at` | ISO-8601 UTC datetime | Set on creation |
| `ended_at` | ISO-8601 UTC datetime or NULL | NULL while session is active |

**Storage**: `sessions` table in SQLite database at `data/counts.db`.

**State transitions**:
- Created (started_at set, ended_at NULL)
- Paused (counting suspended; ended_at remains NULL)
- Resumed (counting active again)
- Ended (ended_at set to current UTC time)
- Orphaned → Ended (on server startup: all NULL ended_at rows are closed)

**Invariants**:
- At most one active session (ended_at IS NULL) per profile_id at any time.
- If a session exists with ended_at IS NULL, `POST /api/sessions/start` returns
  it rather than creating a duplicate.

---

### Crossing Event

A single person crossing the virtual counting line.

| Field | Type | Constraints |
|---|---|---|
| `id` | integer | Auto-increment primary key |
| `session_id` | UUID string | Foreign key → Session.id |
| `profile_id` | UUID string | Denormalised for query efficiency |
| `timestamp` | ISO-8601 UTC datetime | Set at detection time |
| `direction` | enum: in / out | Checked constraint |
| `occupancy` | integer | ≥ 0, computed at event time |

**Storage**: `events` table in SQLite database at `data/counts.db`.

**Derived value — occupancy**:
```
occupancy = max(0, cumulative_in - cumulative_out)
```
Computed at event time and stored; never recalculated from history.

---

### Shared State (runtime, not persisted)

In-memory structure shared between the worker thread and the mongoose main thread.

| Field | Description |
|---|---|
| `frame[512KB]` | Latest JPEG-encoded frame, protected by `frame_lock` mutex |
| `frame_len` | Byte length of latest frame |
| `events[256]` | Circular ring buffer of undelivered crossing events, protected by `events.lock` |
| `worker_running` | Volatile flag: 1 = worker active, 0 = stopping |
| `paused` | Volatile flag: 1 = crossing detection suspended |

**Thread safety**:
- Worker thread: writes `frame` (under `frame_lock`), pushes to `events` ring (under `events.lock`).
- Main thread: reads `frame` (under `frame_lock`) for MJPEG, pops from `events` ring (under `events.lock`) for WebSocket delivery.
- `worker_running` and `paused` are `volatile int`; single-writer/single-reader on int is atomic on all target architectures.

---

## SQLite Schema

```sql
CREATE TABLE IF NOT EXISTS sessions (
    id         TEXT PRIMARY KEY,
    profile_id TEXT NOT NULL,
    started_at DATETIME NOT NULL,
    ended_at   DATETIME
);

CREATE TABLE IF NOT EXISTS events (
    id         INTEGER PRIMARY KEY AUTOINCREMENT,
    session_id TEXT NOT NULL REFERENCES sessions(id),
    profile_id TEXT NOT NULL,
    timestamp  DATETIME NOT NULL,
    direction  TEXT NOT NULL CHECK(direction IN ('in', 'out')),
    occupancy  INTEGER NOT NULL CHECK(occupancy >= 0)
);

CREATE INDEX IF NOT EXISTS idx_events_session   ON events(session_id);
CREATE INDEX IF NOT EXISTS idx_events_timestamp ON events(timestamp);
```

Schema is identical to the Python reference (`backend/db/database.py`).

---

## Relationships

```
Profile (1) ──── (N) Session (1) ──── (N) CrossingEvent
```

- One profile has many sessions over its lifetime.
- One session has many crossing events.
- Deleting a profile does NOT cascade-delete sessions or events
  (historical data is preserved).
