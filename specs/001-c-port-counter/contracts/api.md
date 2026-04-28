# API Contract: Doorway People Counter — C Port

**Feature**: 001-c-port-counter
**Date**: 2026-04-27
**Base URL**: `http://<host>:8000` (port configurable via `PORT` env var)

> **Binding contract**: The C binary MUST implement every endpoint below
> with the exact method, path, and response shape. The existing browser
> frontend (vanilla HTML/JS copied from the Python reference) consumes
> this API unchanged.

---

## Profiles

### `GET /api/profiles`

List all saved profiles.

**Response** `200 application/json`:
```json
[
  {
    "id": "550e8400-e29b-41d4-a716-446655440000",
    "name": "Main Entrance"
  }
]
```

### `POST /api/profiles`

Create a new profile from calibration data.

**Request body** `application/json`:
```json
{
  "name": "Main Entrance",
  "camera_index": 0,
  "frame_width": 640,
  "frame_height": 480,
  "roi_polygon": [[100,100],[540,100],[540,380],[100,380]],
  "counting_line": {"x1":100,"y1":240,"x2":540,"y2":240},
  "inside_direction": "down",
  "door_randomly_opens": false,
  "quality_check": {
    "door_fully_visible": true,
    "lighting_acceptable": true,
    "crowding_risk": "low",
    "camera_adjustment": "keep"
  }
}
```

**Response** `201 application/json`:
```json
{ "id": "550e8400-e29b-41d4-a716-446655440000" }
```

**Errors**: `422` if `name` is empty, longer than 100 chars, or `roi_polygon` does not have exactly 4 points.

### `GET /api/profiles/{profile_id}`

Get a single profile's full data.

**Response** `200 application/json`: full profile object (same schema as POST body + `id`).

**Errors**: `404` if profile not found.

### `PATCH /api/profiles/{profile_id}/direction`

Flip the inside/outside counting direction without re-calibrating.

**Response** `200 application/json`:
```json
{ "inside_direction": "up" }
```

**Errors**: `404` if profile not found.

### `DELETE /api/profiles/{profile_id}`

Delete a profile. Does not delete associated session/event history.

**Response**: `204 No Content`

**Errors**: `404` if profile not found.

---

## Calibration

### `POST /api/calibrate/frames`

Upload calibration frames and receive doorway detection proposal.

**Request**: `multipart/form-data` with one or more JPEG files as form fields.

**Response** `200 application/json`:
```json
{
  "roi_polygon": [[100,100],[540,100],[540,380],[100,380]],
  "counting_line": {"x1":100,"y1":240,"x2":540,"y2":240},
  "inside_direction": "down",
  "confidence": 0.85,
  "best_frame_b64": "<base64-encoded JPEG string>",
  "manual_fallback_available": false
}
```

`manual_fallback_available` is `true` after 2 retry attempts.

**Errors**: `400` if no valid JPEG frames are found in the request body.

### `POST /api/calibrate/retry`

Re-run calibration with new frames (same schema as `/api/calibrate/frames`).
Returns the same response shape. `manual_fallback_available` becomes `true`
after a second retry.

---

## Sessions

### `POST /api/sessions/start`

Start a counting session for a profile. Returns an existing active session
if one already exists (idempotent).

**Request body** `application/json`:
```json
{ "profile_id": "550e8400-e29b-41d4-a716-446655440000" }
```

**Response** `201 application/json` (or `200` if reusing existing session):
```json
{ "session_id": "6ba7b810-9dad-11d1-80b4-00c04fd430c8" }
```

### `POST /api/sessions/{session_id}/end`

End a session and stop the counting worker.

**Response**: `204 No Content`

**Errors**: `404` if session not found.

### `POST /api/sessions/{session_id}/pause`

Suspend crossing detection without stopping the video stream.

**Response**: `204 No Content`

### `POST /api/sessions/{session_id}/resume`

Resume crossing detection.

**Response**: `204 No Content`

### `GET /api/sessions?profile_id={profile_id}`

List all sessions for a profile, newest first.

**Response** `200 application/json`:
```json
[
  {
    "id": "6ba7b810-...",
    "started_at": "2026-04-27T10:00:00Z",
    "ended_at": "2026-04-27T11:00:00Z"
  }
]
```

`ended_at` is `""` for the active session.

### `GET /api/sessions/{session_id}/events`

List all crossing events for a session, ordered by timestamp ascending.

**Response** `200 application/json`:
```json
[
  {
    "id": 1,
    "timestamp": "2026-04-27T10:05:23Z",
    "direction": "in",
    "occupancy": 1
  }
]
```

### `GET /api/sessions/{session_id}/export`

Download crossing events as a CSV file.

**Response** `200 text/csv`:
```
id,timestamp,direction,occupancy
1,2026-04-27T10:05:23Z,in,1
2,2026-04-27T10:12:44Z,out,0
```

**Headers**: `Content-Disposition: attachment; filename="session-{id}.csv"`

---

## Streaming

### `GET /stream?profile_id={profile_id}`

MJPEG video stream with overlays (ROI polygon, counting line, bboxes, FPS).

**Response**: `multipart/x-mixed-replace; boundary=frame`

Each part:
```
--frame
Content-Type: image/jpeg
Content-Length: <n>

<JPEG bytes>
```

Stream runs indefinitely until the client disconnects.

### `WS /ws/counts?profile_id={profile_id}`

WebSocket connection for real-time crossing events.

**Server → client message** (JSON text frame):
```json
{
  "direction": "in",
  "occupancy": 3,
  "timestamp": "2026-04-27T10:05:23Z"
}
```

Messages are pushed whenever a crossing is detected. No client → server messages are expected.

---

## System

### `GET /api/health`

System readiness check.

**Response** `200 application/json`:
```json
{
  "status": "ok",
  "model_loaded": true,
  "camera_available": true
}
```

`status` is `"degraded"` if model or camera is unavailable.

### `GET /**`

Static file serving from the `web/` directory. Serves `index.html` for `/`.

---

## Error Response Shape

All `4xx` errors return:
```json
{ "detail": "<human-readable message>" }
```
