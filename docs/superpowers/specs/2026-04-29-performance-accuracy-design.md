# Performance & Accuracy Design — Doorway Counter C Port

**Date:** 2026-04-29  
**Status:** Approved  
**Scope:** Fix video lag, overcounting, and GStreamer warnings in the C doorway counter

---

## Problem Statement

The C port shows three interrelated issues:

1. **Video stutter / lag** — the MJPEG stream appears frozen or jerky; fast-moving people appear to "jump" across the counting line.
2. **Overcounting fast movers** — a single person walking quickly registers 2–3 crossing events.
3. **GStreamer warnings** — spurious `cap_gstreamer.cpp:1173` console noise on Windows.

### Root Causes

| # | Root Cause | Location | Effect |
|---|---|---|---|
| 1 | `detector_run` (~150 ms/frame) blocks the capture loop | `main.c` worker_thread | Camera buffer fills with stale frames; effective lag 300–600 ms |
| 2 | No per-track crossing cooldown | `tracker.h`, `main.c` | Centroid oscillation around line fires 2–3 events per crossing |
| 3 | No track confirmation (hits guard) | `tracker.c` | Ghost 1–2 frame detections on the line count immediately |
| 4 | `MAX_AGE = 30` frames too large at low FPS | `tracker.h` | Stale tracks persist 4–7 s, re-fire on re-identification |
| 5 | `cv::CAP_ANY` on Windows tries GStreamer first | `camera.cpp` | 100 ms extra startup latency, console warnings |

---

## Architecture

### Two-Thread Producer-Consumer Pipeline

```
┌─────────────────────────┐   bgr_lock + memcpy    ┌──────────────────────────┐
│     capture_thread      │ ─────────────────────► │    inference_thread      │
│                         │                         │                          │
│ camera_read()   ~30 fps │                         │ detector_run()  ~10 fps  │
│ jpeg_encode_bgr()       │ ◄───────────────────── │ tracker_update()         │
│ write MJPEG frame buf   │   overlay written back  │ detect_crossing()        │
└─────────────────────────┘                         │ db_event_insert()        │
                                                     └──────────────────────────┘
```

**Key principle:** the capture thread never blocks on inference. The MJPEG stream always shows the current camera frame at ~30 fps. The inference thread works on a fresh snapshot whenever it finishes the previous one.

---

## Changes by File

### `stream.h` — SharedState additions

The existing `frame[MAX_JPEG_BYTES]` (512 KB) is already large; adding a 2.76 MB BGR buffer would overflow the 1 MB Windows default stack since `SharedState` is currently stack-allocated in `main()`. Fix: **heap-allocate `SharedState`** and store the BGR buffer as a pointer.

Add to `SharedState`:

```c
/* Producer-consumer BGR slot (heap-allocated, sized on init) */
uint8_t         *latest_bgr;    /* malloc'd: profile.frame_w * frame_h * 3 */
int              latest_bgr_w;
int              latest_bgr_h;
volatile int     bgr_ready;     /* 1 = new frame available */
pthread_mutex_t  bgr_lock;
```

`shared_state_init()` does **not** malloc `latest_bgr` — it is `NULL` until the capture thread is started. The capture thread allocates it once from the profile dimensions before entering its loop.

`shared_state_init()` must call `pthread_mutex_init(&s->bgr_lock, NULL)`.

### `main.c` — heap-allocate SharedState

```c
/* was: SharedState state; shared_state_init(&state); */
SharedState *state = calloc(1, sizeof(SharedState));
shared_state_init(state);
```

All existing `state.` references become `state->`. Free with `free(state->latest_bgr); free(state);` on shutdown.

### `camera.cpp` — Backend selection

```c
#ifdef _WIN32
    c->cap.open(index, cv::CAP_DSHOW);
#elif defined(__linux__)
    c->cap.open(index, cv::CAP_V4L2);
#else
    c->cap.open(index, cv::CAP_ANY);
#endif
```

Eliminates GStreamer probe on Windows. Falls back to `CAP_ANY` on macOS/other.

### `tracker.h` — Track struct additions

```c
#define MAX_AGE         8     /* was 30 — 0.8 s at 10 fps inference   */
#define MIN_HITS        3     /* frames before track can count         */
#define CROSS_COOLDOWN  45    /* inference frames between crossings    */

typedef struct {
    int   id;
    BBox  bbox;
    float cx, cy;
    float prev_cx, prev_cy;
    int   age;
    int   hits;               /* NEW: matched-frame counter            */
    int   last_crossed_frame; /* NEW: frame_num of last crossing event */
    int   active;
} Track;
```

### `tracker.c` — hits increment

In the matched-track update block, add:

```c
tr->hits++;
if (tr->hits > 1000) tr->hits = MIN_HITS; /* prevent overflow */
```

In the new-track creation block, initialise:

```c
tracks[t].hits               = 1;
tracks[t].last_crossed_frame = -CROSS_COOLDOWN; /* allow immediate count on confirm */
```

### `main.c` — Thread split

Remove `worker_thread`. Replace with two functions:

#### `capture_thread(void *arg)`

```
while running:
    camera_read → bgr, w, h
    lock bgr_lock
        memcpy bgr → s->latest_bgr
        s->latest_bgr_w = w; s->latest_bgr_h = h
        s->bgr_ready = 1
    unlock bgr_lock
    jpeg_encode_bgr(bgr, w, h, jpeg_buf, MAX_JPEG_BYTES)
    shared_state_write_frame(s, jpeg_buf, len)
```

Stack-allocated `jpeg_buf[MAX_JPEG_BYTES]` stays here (capture thread has its own stack).

#### `inference_thread(void *arg)`

```
while running:
    lock bgr_lock
        if !bgr_ready: unlock; nanosleep(5ms); continue
        memcpy s->latest_bgr → local_bgr
        w = s->latest_bgr_w; h = s->latest_bgr_h
        bgr_ready = 0
    unlock bgr_lock

    detector_run(det, local_bgr, w, h, dets) → n_dets
    tracker_update(tracks, dets, n_dets, frame_num)

    for each active track:
        if track.hits < MIN_HITS: continue          ← confirmation guard
        if !is_inside_roi: continue
        if frame_num - track.last_crossed_frame
               < CROSS_COOLDOWN: continue           ← cooldown guard
        r = detect_crossing(prev_cx, prev_cy, cx, cy, line, dir)
        if r != CROSS_NONE:
            track.last_crossed_frame = frame_num
            counter_update(&counter, r)
            event_ring_push / db_event_insert

    overlay_draw(local_bgr, w, h, ...)

    lock bgr_lock
        memcpy local_bgr → s->latest_bgr           ← write overlay back
    unlock bgr_lock

    fps update (every 30 inference frames)
    frame_num++
```

#### `main()` changes

```c
pthread_t cap_thread, inf_thread;
pthread_create(&cap_thread, NULL, capture_thread, &wargs);
pthread_create(&inf_thread, NULL, inference_thread, &wargs);
...
/* on shutdown */
state.worker_running = 0;
pthread_join(cap_thread, NULL);
pthread_join(inf_thread, NULL);
```

Both threads check `s->worker_running && !g_quit` as their loop condition.

---

## Constants Summary

| Constant | Old Value | New Value | Reason |
|---|---|---|---|
| `MAX_AGE` | 30 frames | 8 frames | At 10fps inference, 8 = 0.8 s occlusion tolerance |
| `MIN_HITS` | — (new) | 3 | Require 3 consecutive detections before counting |
| `CROSS_COOLDOWN` | — (new) | 45 | 4.5 s at 10fps; prevents oscillation double-counts |
| `MAX_BGR_BYTES` | — (new) | 1280×720×3 | Largest supported resolution BGR buffer |

---

## Error Handling

- If `capture_thread` fails to read 5 consecutive frames: re-open camera (existing retry logic, moved into capture_thread).
- If `inference_thread` finds `bgr_ready = 0` (no new frame yet): sleep 5 ms and retry — avoids busy-wait.
- Overlay write-back races: `bgr_lock` is held during both the read (inference thread) and the write-back. The capture thread always reads a complete frame because it also holds `bgr_lock` during its memcpy.

---

## Testing

| Test | How |
|---|---|
| No GStreamer warning | Run binary, check stderr on Windows |
| Stream smooth at ~30fps | Open `/stream` in browser, verify no stutter |
| Single person crossing = 1 event | Walk through doorway, check WebSocket events |
| Fast person = 1 event | Walk quickly through doorway |
| Re-entry counted | Walk through, back, through again = 3 events |
| All existing unit tests pass | `ctest --test-dir build-release` |

---

## Files Changed

| File | Change |
|---|---|
| `src/stream.h` | Add `latest_bgr*`, `bgr_lock`, `bgr_ready` to `SharedState` |
| `src/stream.c` | Update `shared_state_init` to init `bgr_lock`, zero `latest_bgr` |
| `src/main.c` | Heap-allocate `SharedState`; change all `state.` → `state->`; split thread |
| `src/camera.cpp` | Platform-specific backend selection |
| `src/tracker.h` | Add `hits`, `last_crossed_frame` to `Track`; update constants |
| `src/tracker.c` | Initialise and increment `hits`; initialise `last_crossed_frame` |
| `src/main.c` | Split `worker_thread` into `capture_thread` + `inference_thread` |
