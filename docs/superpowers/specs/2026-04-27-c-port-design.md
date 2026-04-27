# Doorway People Counter — C Port Design

**Date:** 2026-04-27  
**Reference implementation:** `C:\Users\User\Desktop\UTA\vs code\Claude practice` (Python/FastAPI)  
**Target project:** `C:\Users\User\Desktop\UTA\vs code\Doorway counter in C`

---

## Context

The existing Python/FastAPI implementation is a fully working doorway people counter using YOLOv8n + ByteTrack + OpenCV. The goal of this port is to rewrite the core system in C to achieve:

- **~30× lower memory** (~10 MB vs ~300 MB for the Python app)
- **Faster inference** — no Python interpreter overhead, OpenCV DNN runs the same ONNX model natively
- **Single binary deployment** — no Python runtime, virtualenv, or pip install required
- **Raspberry Pi readiness** — CMake cross-compilation toolchain, ARM-compatible dependencies

The Python project is kept unchanged as the reference. The C project reuses the Python project's frontend HTML/JS files (web/ folder) verbatim — the browser UI does not change.

---

## Architecture: Two-Thread Pipeline

**Worker thread** handles all computer vision. **Main thread** handles all networking. They share exactly two mutex-protected buffers.

```
WORKER THREAD                          MAIN THREAD
─────────────────────────────          ──────────────────────────────
camera.c   → IplImage frame            mongoose event loop
detector.c → BBox[] persons                GET /stream      → MJPEG
tracker.c  → Track[] with IDs             WS  /ws/counts   → JSON events
counter.c  → CrossResult + occupancy      POST /api/calibrate
overlay.c  → annotated frame              GET/POST /api/profiles
JPEG encode                               GET/POST /api/sessions
     │                                        │
     ▼  pthread_mutex_t frame_lock            │
  SharedState.frame[512KB]  ◄────────────────┘  (read)
     │
     ▼  pthread_mutex_t event_lock
  SharedState.events[256]   ◄────────────────    (pop + send WS)
```

**Why two threads:** Camera read blocks ~33ms. YOLO inference adds another ~20–80ms. Running these in the mongoose event loop would stall all HTTP responses. The worker thread isolates all blocking work; mongoose never waits on CV.

---

## Technology Stack

| Concern | Library | Notes |
|---|---|---|
| Camera capture | OpenCV C API (`CvCapture`) | Same as Python `cv2.VideoCapture` |
| YOLO inference | OpenCV DNN module | Loads YOLOv8n ONNX directly — no extra library, no model conversion |
| Image processing | OpenCV C API | Canny, contours, polyTest, JPEG encode |
| HTTP + WebSocket | mongoose (single-file embed) | MJPEG stream + WS events + REST routes + static file serving |
| Database | sqlite3 C API | Same schema as Python — data files compatible |
| Profile storage | cJSON | Same JSON format as Python — profile files compatible |
| Build system | CMake 3.20+ | Cross-compilation to RPi via toolchain file |

---

## Project Structure

```
Doorway counter in C/
├── CMakeLists.txt
├── src/
│   ├── main.c               # Entry point, arg parsing, thread start
│   ├── config.c / .h        # Env var constants (PORT, CAMERA_INDEX, etc.)
│   ├── camera.c / .h        # OpenCV VideoCapture wrapper
│   ├── detector.c / .h      # OpenCV DNN → YOLOv8n → BBox[]
│   ├── tracker.c / .h       # IoU-based multi-object tracker
│   ├── counter.c / .h       # Line-crossing logic + occupancy
│   ├── calibration.c / .h   # Canny + contour ROI detection
│   ├── quality.c / .h       # Lighting / visibility / crowding checks
│   ├── profile.c / .h       # cJSON profile load/save
│   ├── db.c / .h            # sqlite3 session + event CRUD
│   ├── stream.c / .h        # mongoose handlers + SharedState
│   └── overlay.c / .h       # Draw ROI, line, arrows, bboxes, FPS
├── models/
│   └── yolov8n.onnx         # Export once: python -c "from ultralytics import YOLO; YOLO('yolov8n.pt').export(format='onnx')"
├── web/                     # Copied from: ..\Claude practice\frontend\
│   ├── index.html
│   ├── calibrate.html
│   ├── count.html
│   └── js/
│       ├── api.js
│       ├── calibrate.js
│       ├── count.js
│       └── utils.js
├── tests/
│   ├── test_counter.c
│   ├── test_tracker.c
│   ├── test_calibration.c
│   └── test_db.c
└── scripts/
    └── toolchain-rpi4.cmake  # Cross-compile for Raspberry Pi 4
```

---

## Key Data Structures

All fixed-size. No malloc in the hot path — allocated once at startup, reused every frame.

```c
/* detector.h */
typedef struct {
    float x1, y1, x2, y2;
    float confidence;
    int   class_id;          /* 0 = person */
} BBox;
#define MAX_DETECTIONS 64

/* tracker.h */
typedef struct {
    int   id;
    BBox  bbox;
    float cx, cy;
    float prev_cx, prev_cy;  /* previous frame centroid */
    int   age;
    int   active;
} Track;
#define MAX_TRACKS  32
#define MAX_AGE     30       /* frames before track removed */

/* counter.h */
typedef enum { CROSS_NONE, CROSS_IN, CROSS_OUT } CrossResult;
typedef struct { int total_in, total_out, occupancy; } Counter;
typedef struct { CrossResult direction; int occupancy; time_t timestamp; } Event;

#define EVENT_RING_SIZE 256
typedef struct {
    Event           buf[EVENT_RING_SIZE];
    int             head, tail;
    pthread_mutex_t lock;
} EventRing;

/* stream.h — the only struct shared between threads */
#define MAX_JPEG_BYTES (512 * 1024)
typedef struct {
    uint8_t         frame[MAX_JPEG_BYTES];
    size_t          frame_len;
    pthread_mutex_t frame_lock;
    EventRing       events;
    volatile int    worker_running;
    volatile int    paused;
} SharedState;

/* profile.h */
typedef struct { float x, y; } Point2f;
typedef struct { float x1, y1, x2, y2; } CountingLine;
typedef enum { DIR_UP, DIR_DOWN, DIR_LEFT, DIR_RIGHT } Direction;
typedef struct {
    char         id[37];
    char         name[101];
    int          camera_index;
    Point2f      roi_polygon[4];
    CountingLine line;
    Direction    inside_direction;
    int          door_randomly_opens;
    int          frame_width, frame_height;
} Profile;
```

---

## Core Algorithm: Line Crossing Detection

Direct port of `counting_service.py:detect_crossing()`:

```c
CrossResult detect_crossing(
    float prev_cx, float prev_cy,
    float cx,      float cy,
    CountingLine line,
    Direction inside_dir)
{
    float mid;
    int was_inside, now_inside;

    if (inside_dir == DIR_UP || inside_dir == DIR_DOWN) {
        mid = (line.y1 + line.y2) / 2.0f;
        was_inside = (inside_dir == DIR_UP) ? (prev_cy < mid) : (prev_cy > mid);
        now_inside = (inside_dir == DIR_UP) ? (cy     < mid) : (cy     > mid);
    } else {
        mid = (line.x1 + line.x2) / 2.0f;
        was_inside = (inside_dir == DIR_LEFT) ? (prev_cx < mid) : (prev_cx > mid);
        now_inside = (inside_dir == DIR_LEFT) ? (cx     < mid) : (cx     > mid);
    }

    if      (!was_inside && now_inside)  return CROSS_IN;
    else if ( was_inside && !now_inside) return CROSS_OUT;
    return CROSS_NONE;
}
```

**ROI guard** — crossing logic only runs when centroid is inside the door polygon:

```c
/* is_inside_roi uses OpenCV's cvPointPolygonTest — returns 1 if inside */
if (!is_inside_roi(t.cx, t.cy, profile.roi_polygon)) continue;
```

**Occupancy** — always floored at zero:

```c
counter->occupancy = counter->total_in - counter->total_out;
if (counter->occupancy < 0) counter->occupancy = 0;
```

---

## Tracker: IoU-Based Multi-Object Tracking

Replaces ByteTrack. Sufficient for a fixed doorway with ≤10 concurrent persons.

```
Each frame:
1. Compute IoU between every active track and every detection
2. Greedy match: highest IoU pair first, threshold = 0.3
3. Matched track → update bbox + centroid, reset age, save prev_cx/prev_cy
4. Unmatched detection → create new track (prev = current, no crossing on first frame)
5. Unmatched track → age++; if age > MAX_AGE, mark inactive (slot reusable)
```

**Key invariant:** `prev_cx/prev_cy` is always set to the current centroid when a track is created. This ensures a brand-new track can never produce a crossing on its first frame.

---

## Error Handling

| Scenario | Behaviour |
|---|---|
| ONNX model file missing | `exit(1)` with clear message |
| SQLite open fails | `exit(1)` with `sqlite3_errmsg()` |
| Port already in use | `exit(1)` |
| Camera read returns NULL | Retry 5× (200ms apart), then reconnect loop every 2s. Stream freezes on last good frame. Tracker resets on reconnect to clear stale centroid history. |
| Track lost then re-found | New ID → prev_cx/prev_cy reset → no phantom crossing |
| Occupancy goes negative | Floored at 0 in `counter_update()` |
| Event ring overflows | Oldest event overwritten (circular). Events also written to SQLite before ring push — no data loss. |
| Startup orphan sessions | `db_cleanup_orphan_sessions()` called on every startup (port of Python lifespan handler) |

---

## API Endpoints

The C binary exposes the same REST + WebSocket API as the Python app so the frontend works unchanged:

| Method | Path | Handler |
|---|---|---|
| GET | `/stream?profile_id=...` | MJPEG multipart stream |
| WS | `/ws/counts?profile_id=...` | Real-time crossing events |
| POST | `/api/calibrate/frames` | Multipart upload → calibration_run() |
| POST | `/api/calibrate/retry` | Re-run calibration |
| GET/POST | `/api/profiles` | List / create profiles |
| GET/PATCH/DELETE | `/api/profiles/:id` | Get / flip direction / delete |
| POST | `/api/sessions/start` | Start session |
| POST | `/api/sessions/:id/end` | End session |
| POST | `/api/sessions/:id/pause` | Pause counting |
| POST | `/api/sessions/:id/resume` | Resume counting |
| GET | `/api/sessions` | List sessions |
| GET | `/api/sessions/:id/export` | CSV download |
| GET | `/api/health` | Model loaded + camera available |
| GET | `/**` | Static files from `web/` folder |

---

## Testing

Unit tests cover all pure functions — no camera, model, or network required:

| File | Covers |
|---|---|
| `test_counter.c` | detect_crossing() all 4 directions, occupancy floor, paused flag |
| `test_tracker.c` | IoU matching, track creation, age-out, prev_cx/prev_cy reset |
| `test_calibration.c` | Fallback ROI, counting line placement, direction inference, order_quad() |
| `test_db.c` | Session/event CRUD on in-memory SQLite, orphan cleanup |

```bash
cmake -B build && cmake --build build
ctest --test-dir build --output-on-failure
```

Manual verification: run binary, walk through doorway, confirm stream + counts update in browser.

---

## Raspberry Pi Readiness

No code changes needed for Pi deployment. Only build configuration:

```bash
cmake -B build-rpi \
  -DCMAKE_TOOLCHAIN_FILE=scripts/toolchain-rpi4.cmake \
  -DCMAKE_BUILD_TYPE=Release
cmake --build build-rpi
```

Toolchain file sets `arm-linux-gnueabihf` compiler. OpenCV, mongoose, cJSON, and sqlite3 all compile cleanly for ARM. Detection speed on Pi 4: ~15–25 FPS with YOLOv8n via OpenCV DNN (vs ~5–8 FPS with Python Ultralytics).

For further Pi optimisation (if needed later): swap OpenCV DNN for ncnn — same model, same C interface in `detector.c`, ~2× faster on ARM NEON.

---

## Memory Budget (x86-64)

| Component | Size |
|---|---|
| YOLOv8n ONNX weights (heap, loaded once) | ~6 MB |
| Frame buffer (`SharedState.frame`) | 512 KB |
| Track table (32 × ~80 bytes) | ~3 KB |
| Event ring (256 × ~24 bytes) | ~6 KB |
| All other state | < 1 MB |
| **Total** | **~8–10 MB** |

Compare: Python app with uvicorn + FastAPI + Ultralytics + OpenCV: ~300–400 MB.
