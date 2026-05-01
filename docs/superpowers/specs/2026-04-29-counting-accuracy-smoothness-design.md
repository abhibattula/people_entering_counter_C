# Counting Accuracy & Smoothness Design

**Date:** 2026-04-29  
**Status:** Approved  
**Scope:** Fix incorrect OUT counting, improve stream smoothness to match Python reference, and add UX overlay improvements

---

## Problem Statement

Comparing the C port against the Python reference (`counting_service.py`) revealed six defects:

| ID | Issue | Severity | Root Cause |
|----|-------|----------|------------|
| A | OUTs rarely counted | Critical | `CROSS_COOLDOWN=45` blocks re-crossing for 4.5 s |
| B | Fast exits missed | High | ROI guard only checks current position; fast walker jumps past line + ROI boundary in one frame |
| C | False crossings on re-entry | Medium | `prev_cx/cy` updated every frame including outside ROI; stale outside-ROI position triggers spurious crossing |
| D | Fast crossers not confirmed | Medium | `MIN_HITS=3` requires 3 consecutive frames; one missed detection resets the counter |
| E | FPS HUD lags 3 s | Low | `frame_num % 30` recalculates only every 30 inference frames |
| F | Overlay harder to read | Low | "HUMAN DOOR" label has no background; counting line has no text label |
| G | Stream jerky (static between frames) | High | Capture thread never writes to MJPEG; inference-only updates = ~10 fps |

---

## Architecture

### Counting pipeline (Python parity)

```
tracker_update()
    └─ sets tracks[t].prev_cx/cy, cx/cy  (every frame, regardless of ROI)

inference loop crossing check (per active track):
    1. hits < MIN_HITS (2) → skip               [confirmation guard]
    2. !roi_prev_valid → skip                    [no ROI history yet]
    3. !curr_in && !prev_in → skip               [neither position in ROI]
    4. detect_crossing(roi_prev, curr)           [direction check]
    5. if crossing: update roi_prev, count, emit event
    6. if curr_in: update roi_prev              [ROI-aware prev update]
```

### Smoothness pipeline (Option B — Python re-broadcast)

```
Capture thread (30 fps):
    camera_read → write to latest_bgr (bgr_lock)
    copy latest ovl_jpeg → shared_state_write_frame   ← re-broadcasts last overlay

Inference thread (~10 fps):
    copy latest_bgr → local_bgr
    detect + track + cross-check
    overlay_draw → jpeg_encode
    → shared_state_write_frame          ← writes fresh overlaid frame
    → copy to ovl_jpeg (ovl_lock)       ← stores for capture re-broadcast
```

The stream runs at ~30 fps. Bounding boxes and overlays persist visibly between inference frames, identical to Python's `asyncio.sleep(1/30)` re-broadcast loop.

---

## Changes by File

### `src/tracker.h`

**Remove:**
- `#define CROSS_COOLDOWN 45`
- `int last_crossed_frame` from `Track`

**Change:**
- `#define MIN_HITS 3` → `#define MIN_HITS 2`

**Add to `Track`:**
```c
float roi_prev_cx;    /* last centroid position while inside ROI */
float roi_prev_cy;
int   roi_prev_valid; /* 1 once track has been seen inside ROI   */
```

### `src/tracker.c`

In new-track creation block, initialise new fields:
```c
tracks[t].roi_prev_cx    = tracks[t].cx;
tracks[t].roi_prev_cy    = tracks[t].cy;
tracks[t].roi_prev_valid = 0;   /* not yet seen inside ROI */
```

Remove `tracks[t].last_crossed_frame = -CROSS_COOLDOWN;`

### `src/stream.h`

Add to `SharedState`:
```c
/* Latest overlaid JPEG for 30-fps re-broadcast from capture thread */
uint8_t         ovl_jpeg[MAX_JPEG_BYTES];
size_t          ovl_len;
pthread_mutex_t ovl_lock;
```

### `src/stream.c`

In `shared_state_init`, add:
```c
pthread_mutex_init(&s->ovl_lock, NULL);
s->ovl_len = 0;
```

### `src/main.c` — inference_thread

**Replace the crossing-detection block** with the corrected logic:

```c
if (!s->paused) {
    for (int t = 0; t < MAX_TRACKS; t++) {
        if (!tracks[t].active)          continue;
        if (tracks[t].hits < MIN_HITS)  continue;
        if (!tracks[t].roi_prev_valid)  continue;

        int curr_in = is_inside_roi(tracks[t].cx,      tracks[t].cy,
                                     a->profile.roi_polygon);
        int prev_in = is_inside_roi(tracks[t].roi_prev_cx,
                                     tracks[t].roi_prev_cy,
                                     a->profile.roi_polygon);
        if (!curr_in && !prev_in) continue;

        CrossResult r = detect_crossing(
            tracks[t].roi_prev_cx, tracks[t].roi_prev_cy,
            tracks[t].cx,          tracks[t].cy,
            a->profile.line,       a->profile.inside_direction);
        if (r != CROSS_NONE) {
            counter_update(&counter, r);
            Event e;
            e.direction = r;
            e.occupancy = counter.occupancy;
            e.timestamp = time(NULL);
            event_ring_push(&s->events, e);
            db_event_insert(a->db, a->session_id, a->profile.id,
                r == CROSS_IN ? "in" : "out", counter.occupancy);
        }

        /* Update ROI-aware prev — only while inside ROI */
        if (curr_in) {
            tracks[t].roi_prev_cx    = tracks[t].cx;
            tracks[t].roi_prev_cy    = tracks[t].cy;
            tracks[t].roi_prev_valid = 1;
        }
    }
}
```

**Replace FPS calculation** with rolling frame-time buffer:

```c
/* local state (before the while loop): */
struct timespec ft_buf[30];
int ft_head = 0, ft_count = 0;

/* at end of each loop iteration: */
clock_gettime(CLOCK_MONOTONIC, &ft_buf[ft_head % 30]);
ft_head++;
if (ft_count < 30) ft_count++;
if (ft_count >= 2) {
    struct timespec *oldest = &ft_buf[(ft_head - ft_count + 30) % 30];
    struct timespec *newest = &ft_buf[(ft_head - 1 + 30) % 30];
    double elapsed = (newest->tv_sec  - oldest->tv_sec) +
                     (newest->tv_nsec - oldest->tv_nsec) * 1e-9;
    if (elapsed > 0.0)
        fps = (float)(ft_count - 1) / (float)elapsed;
}
```

**After `shared_state_write_frame`, copy overlaid JPEG to `ovl_jpeg`:**

```c
if (jpeg_len > 0) {
    shared_state_write_frame(s, jpeg_buf, (size_t)jpeg_len);
    pthread_mutex_lock(&s->ovl_lock);
    memcpy(s->ovl_jpeg, jpeg_buf, (size_t)jpeg_len);
    s->ovl_len = (size_t)jpeg_len;
    pthread_mutex_unlock(&s->ovl_lock);
}
```

**Remove** the old `frame_num % 30` FPS block and `long t0` variable.

### `src/main.c` — capture_thread

After the `bgr_lock` write block, add the 30-fps re-broadcast:

```c
/* Re-broadcast latest overlaid frame so stream runs at ~30 fps */
{
    static uint8_t re_buf[MAX_JPEG_BYTES];
    size_t re_len = 0;
    pthread_mutex_lock(&s->ovl_lock);
    if (s->ovl_len > 0) {
        memcpy(re_buf, s->ovl_jpeg, s->ovl_len);
        re_len = s->ovl_len;
    }
    pthread_mutex_unlock(&s->ovl_lock);
    if (re_len > 0)
        shared_state_write_frame(s, re_buf, re_len);
}
```

Note: `re_buf` is `static` so it does not consume stack space on every loop iteration.

### `src/overlay.cpp`

**"HUMAN DOOR" background rectangle** (add before the `putText` call):
```cpp
int bl = 0;
cv::Size ts = cv::getTextSize("HUMAN DOOR", cv::FONT_HERSHEY_SIMPLEX, 0.6, 2, &bl);
cv::rectangle(frame,
    {min_x - 2,         label_y - ts.height - 4},
    {min_x + ts.width + 2, label_y + 4},
    cv::Scalar(0,0,0), cv::FILLED);
```

**"COUNT LINE" label** (add after the counting-line draw call):
```cpp
cv::putText(frame, "COUNT LINE",
    {mx - 45, (int)line.y1 - 8},
    cv::FONT_HERSHEY_SIMPLEX, 0.45, yellow, 1);
```

---

## Files Changed

| File | Change |
|---|---|
| `src/tracker.h` | Remove `CROSS_COOLDOWN`, `last_crossed_frame`; add `roi_prev_cx/cy/valid`; `MIN_HITS` 3→2 |
| `src/tracker.c` | Init `roi_prev_cx/cy/valid`; remove `last_crossed_frame` init |
| `src/stream.h` | Add `ovl_jpeg`, `ovl_len`, `ovl_lock` to `SharedState` |
| `src/stream.c` | Init `ovl_lock`, zero `ovl_len` in `shared_state_init` |
| `src/main.c` | Replace crossing block; add rolling FPS; add ovl_jpeg copy; add capture re-broadcast |
| `src/overlay.cpp` | Add HUMAN DOOR background; add COUNT LINE label |
| `tests/test_tracker.c` | Update tests for removed/new fields |
| `tests/test_counter.c` | Add crossing tests for boundary ROI cases |

---

## Testing

| Test | Method |
|---|---|
| All existing unit tests pass | `ctest --test-dir build-release` |
| New: `roi_prev_valid=0` on new track | Unit test in `test_tracker.c` |
| New: `roi_prev` updates only inside ROI | Unit test in `test_tracker.c` |
| New: crossing fires without cooldown | Unit test in `test_counter.c` |
| Manual: walk IN → immediately walk OUT | Both events appear in WebSocket log |
| Manual: walk quickly through | Exactly 1 IN event |
| Manual: re-enter after exit | Counts correctly (1 IN, 1 OUT, 1 IN) |
| Manual: stream FPS in HUD | Updates every ~1 s, matches visual frame rate |
| Manual: stream smoothness | No static freezes between frames |
| Manual: overlay readability | "COUNT LINE" and "HUMAN DOOR" visible on any background |
