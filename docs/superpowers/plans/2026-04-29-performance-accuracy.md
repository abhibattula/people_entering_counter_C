# Performance & Accuracy Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Fix video stutter, overcounting, and GStreamer warnings by splitting the single blocking worker thread into a capture thread and an inference thread, and adding track confirmation + crossing cooldown guards.

**Architecture:** A capture thread continuously reads the camera at ~30 fps and stores the latest raw BGR frame in a mutex-protected shared slot. A separate inference thread picks up the freshest frame, runs YOLO + tracking + crossing detection, draws the overlay, encodes JPEG, and writes to the MJPEG buffer. The MJPEG stream therefore always shows the current overlaid frame at inference rate (~10 fps) without ever stalling on a stale camera buffer.

**Tech Stack:** C11, C++17, OpenCV DNN, pthreads (winpthread on Windows), mongoose, SQLite3, cJSON

---

## File Map

| File | What changes |
|---|---|
| `src/camera.cpp` | Use `CAP_DSHOW` on Windows, `CAP_V4L2` on Linux |
| `src/tracker.h` | Add `hits`, `last_crossed_frame` fields; add `MIN_HITS`, `CROSS_COOLDOWN`; lower `MAX_AGE` to 8 |
| `src/tracker.c` | Initialise and increment `hits`; initialise `last_crossed_frame` |
| `src/stream.h` | Add `latest_bgr*`, `bgr_lock`, `bgr_ready` to `SharedState` |
| `src/stream.c` | Init `bgr_lock` in `shared_state_init` |
| `src/main.c` | Heap-allocate `SharedState`; replace `worker_thread` with `capture_thread` + `inference_thread` |
| `tests/test_tracker.c` | Add tests for `hits` init, increment, and `last_crossed_frame` init |

---

## Task 1 — Fix camera backend (eliminate GStreamer warnings)

**Files:**
- Modify: `src/camera.cpp`

- [ ] **Step 1: Edit `camera_open` in `src/camera.cpp`**

Replace the single `c->cap.open(index, cv::CAP_ANY)` line with:

```cpp
Camera *camera_open(int index, int width, int height) {
    Camera *c = new Camera();
#ifdef _WIN32
    c->cap.open(index, cv::CAP_DSHOW);
#elif defined(__linux__)
    c->cap.open(index, cv::CAP_V4L2);
#else
    c->cap.open(index, cv::CAP_ANY);
#endif
    if (!c->cap.isOpened()) { delete c; return nullptr; }
    c->cap.set(cv::CAP_PROP_FRAME_WIDTH,  width);
    c->cap.set(cv::CAP_PROP_FRAME_HEIGHT, height);
    return c;
}
```

- [ ] **Step 2: Build**

```
cd build-release && ninja -j4
```

Expected: zero errors, `doorway-counter.exe` linked.

- [ ] **Step 3: Verify no GStreamer warnings**

Run `run.bat`, open `http://localhost:8000`, check the server console — no `cap_gstreamer.cpp` lines should appear.

- [ ] **Step 4: Commit**

```bash
git add src/camera.cpp
git commit -m "fix: use CAP_DSHOW/CAP_V4L2 to silence GStreamer warnings"
```

---

## Task 2 — Tracker accuracy: hits, cooldown, MAX_AGE

**Files:**
- Modify: `src/tracker.h`
- Modify: `src/tracker.c`
- Modify: `tests/test_tracker.c`

- [ ] **Step 1: Update `src/tracker.h`**

Replace the entire file with:

```c
#pragma once
#include "types.h"

#define MAX_TRACKS      32
#define MAX_AGE          8   /* was 30; 0.8 s at 10 fps inference */
#define MIN_HITS         3   /* detections needed before a track can count */
#define CROSS_COOLDOWN  45   /* inference frames min between crossings per track */

typedef struct {
    int   id;
    BBox  bbox;
    float cx, cy;
    float prev_cx, prev_cy;
    int   age;
    int   hits;                /* matched-frame counter */
    int   last_crossed_frame;  /* frame_num of last firing crossing event */
    int   active;
} Track;

void  tracker_init(Track tracks[MAX_TRACKS]);
void  tracker_update(Track tracks[MAX_TRACKS],
                     BBox dets[], int n_dets, int frame_num);
float bbox_iou(BBox a, BBox b);
```

- [ ] **Step 2: Update `src/tracker.c` — increment hits on match**

In the matched-track update block (after `tr->age = 0;`), add two lines:

```c
        tr->age     = 0;
        tr->hits++;
        if (tr->hits > 1000) tr->hits = MIN_HITS; /* prevent overflow */
```

The full matched-track block now reads:

```c
        Track *tr = &tracks[best_t];
        tr->prev_cx = tr->cx;
        tr->prev_cy = tr->cy;
        tr->bbox    = dets[best_d];
        tr->cx      = (dets[best_d].x1 + dets[best_d].x2) / 2.0f;
        tr->cy      = (dets[best_d].y1 + dets[best_d].y2) / 2.0f;
        tr->age     = 0;
        tr->hits++;
        if (tr->hits > 1000) tr->hits = MIN_HITS;
```

- [ ] **Step 3: Update `src/tracker.c` — initialise new-track fields**

In the new-track creation block, add initialisation of the two new fields:

```c
            tracks[t].active             = 1;
            tracks[t].id                 = _next_id++;
            tracks[t].bbox               = dets[d];
            tracks[t].cx                 = (dets[d].x1 + dets[d].x2) / 2.0f;
            tracks[t].cy                 = (dets[d].y1 + dets[d].y2) / 2.0f;
            tracks[t].prev_cx            = tracks[t].cx;
            tracks[t].prev_cy            = tracks[t].cy;
            tracks[t].age                = 0;
            tracks[t].hits               = 1;
            tracks[t].last_crossed_frame = -CROSS_COOLDOWN;
```

- [ ] **Step 4: Add failing tests to `tests/test_tracker.c`**

Add these three test functions before `main()`:

```c
static int test_new_track_hits_is_one(void) {
    Track tracks[MAX_TRACKS];
    tracker_init(tracks);
    BBox dets[1] = {{100,100,200,200,0.9f,0}};
    tracker_update(tracks, dets, 1, 0);
    CHECK(tracks[0].hits == 1);
    return 0;
}

static int test_track_hits_increments_on_match(void) {
    Track tracks[MAX_TRACKS];
    tracker_init(tracks);
    BBox dets[1] = {{100,100,200,200,0.9f,0}};
    tracker_update(tracks, dets, 1, 0);
    tracker_update(tracks, dets, 1, 1);
    tracker_update(tracks, dets, 1, 2);
    CHECK(tracks[0].hits == 3);
    return 0;
}

static int test_new_track_last_crossed_frame(void) {
    Track tracks[MAX_TRACKS];
    tracker_init(tracks);
    BBox dets[1] = {{100,100,200,200,0.9f,0}};
    tracker_update(tracks, dets, 1, 0);
    /* last_crossed_frame must be far enough back that a count
       is allowed immediately once MIN_HITS is reached */
    CHECK(tracks[0].last_crossed_frame == -CROSS_COOLDOWN);
    return 0;
}
```

Add the three `RUN()` calls in `main()`:

```c
int main(void) {
    RUN(test_iou_perfect_overlap);
    RUN(test_iou_no_overlap);
    RUN(test_iou_partial);
    RUN(test_track_created_on_new_detection);
    RUN(test_track_matches_same_box);
    RUN(test_track_ages_out);
    RUN(test_new_track_hits_is_one);
    RUN(test_track_hits_increments_on_match);
    RUN(test_new_track_last_crossed_frame);
    SUMMARY();
}
```

- [ ] **Step 5: Run tests — expect failures**

```
cd build-release && ninja test_tracker && ctest -R tracker --output-on-failure
```

Expected: FAIL — `tracks[0].hits` and `tracks[0].last_crossed_frame` fields don't exist yet (or are zero, not 1 / -CROSS_COOLDOWN).

- [ ] **Step 6: Build with all changes applied**

```
cd build-release && ninja -j4
```

Expected: compiles cleanly.

- [ ] **Step 7: Run all tests — expect pass**

```
cd build-release && ctest --output-on-failure
```

Expected: all 4 test suites pass including the 3 new tracker tests.

- [ ] **Step 8: Commit**

```bash
git add src/tracker.h src/tracker.c tests/test_tracker.c
git commit -m "feat: track confirmation (MIN_HITS=3) and crossing cooldown (CROSS_COOLDOWN=45)"
```

---

## Task 3 — SharedState BGR slot

**Files:**
- Modify: `src/stream.h`
- Modify: `src/stream.c`

- [ ] **Step 1: Add fields to `SharedState` in `src/stream.h`**

Replace the `SharedState` typedef and the line above `MAX_JPEG_BYTES` with:

```c
#define MAX_JPEG_BYTES (512 * 1024)

typedef struct {
    /* MJPEG output buffer — written by inference thread */
    uint8_t         frame[MAX_JPEG_BYTES];
    size_t          frame_len;
    pthread_mutex_t frame_lock;
    EventRing       events;
    volatile int    worker_running;
    volatile int    paused;
    /* Producer-consumer BGR slot — capture thread writes, inference reads */
    uint8_t        *latest_bgr;    /* heap-alloc'd by capture_thread */
    int             latest_bgr_w;
    int             latest_bgr_h;
    volatile int    bgr_ready;     /* 1 = new frame available for inference */
    pthread_mutex_t bgr_lock;
} SharedState;
```

- [ ] **Step 2: Init `bgr_lock` in `shared_state_init` in `src/stream.c`**

The current `shared_state_init`:
```c
void shared_state_init(SharedState *s) {
    memset(s, 0, sizeof(*s));
    pthread_mutex_init(&s->frame_lock, NULL);
    event_ring_init(&s->events);
}
```

Add `bgr_lock` init and explicit NULL for `latest_bgr`:

```c
void shared_state_init(SharedState *s) {
    memset(s, 0, sizeof(*s));
    pthread_mutex_init(&s->frame_lock, NULL);
    pthread_mutex_init(&s->bgr_lock,   NULL);
    s->latest_bgr = NULL;
    event_ring_init(&s->events);
}
```

- [ ] **Step 3: Build**

```
cd build-release && ninja -j4
```

Expected: compiles cleanly. All tests still pass (`ctest --output-on-failure`).

- [ ] **Step 4: Commit**

```bash
git add src/stream.h src/stream.c
git commit -m "feat: add BGR producer-consumer slot to SharedState"
```

---

## Task 4 — Heap-allocate SharedState in main.c

**Files:**
- Modify: `src/main.c`

This task converts `SharedState state;` (stack) to `SharedState *state = calloc(...)` (heap) so the struct's 512 KB JPEG buffer doesn't risk a stack overflow, and to prepare for the 2–3 MB BGR pointer it will carry.

- [ ] **Step 1: Replace the stack-allocation in `main()`**

Find these two lines in `main()`:

```c
    SharedState state; shared_state_init(&state);
    stream_set_globals(&state, db);
```

Replace with:

```c
    SharedState *state = calloc(1, sizeof(SharedState));
    if (!state) { fprintf(stderr, "OOM: SharedState\n"); return 1; }
    shared_state_init(state);
    stream_set_globals(state, db);
```

- [ ] **Step 2: Update WorkerArgs initialisation**

Find:

```c
    WorkerArgs wargs;
    memset(&wargs, 0, sizeof(wargs));
    wargs.state = &state; wargs.db = db; wargs.det = det;
```

Replace with:

```c
    WorkerArgs wargs;
    memset(&wargs, 0, sizeof(wargs));
    wargs.state = state; wargs.db = db; wargs.det = det;
```

- [ ] **Step 3: Update the main event loop — all `state.` → `state->`**

Find and replace every occurrence of `state.worker_running` and `state.paused` with `state->worker_running` and `state->paused`. There are four locations in the while loop and shutdown block:

```c
    /* inside the while (!g_quit) loop */
    if (!worker_started && state->worker_running) {
        ...
        if (profile_load(path, &wargs.profile) == 0) {
            ...
            worker_started = 1;
        }
    }

    if (worker_started && !state->worker_running) {
        pthread_join(wthread, NULL);
        worker_started = 0;
    }

    /* shutdown */
    state->worker_running = 0;
    if (worker_started) { state->worker_running = 0; pthread_join(wthread, NULL); }
```

- [ ] **Step 4: Add free(state) at the end of main()**

Find the final lines of `main()`:

```c
    db_cleanup_orphans(db); db_close(db);
    printf("Shutdown complete.\n");
    return 0;
```

Replace with:

```c
    db_cleanup_orphans(db); db_close(db);
    free(state->latest_bgr);
    free(state);
    printf("Shutdown complete.\n");
    return 0;
```

- [ ] **Step 5: Build**

```
cd build-release && ninja -j4
```

Expected: compiles cleanly. The existing `worker_thread` is still present — it will be replaced in Task 5.

- [ ] **Step 6: Commit**

```bash
git add src/main.c
git commit -m "refactor: heap-allocate SharedState to avoid 512KB stack frame"
```

---

## Task 5 — Split worker_thread into capture_thread + inference_thread

**Files:**
- Modify: `src/main.c`

This is the core change. The existing `worker_thread` function is removed and replaced by two cooperating functions. The `main()` event loop is updated to launch and join both.

- [ ] **Step 1: Add `capture_thread` before `main()`**

Delete the entire `worker_thread` function. In its place, add `capture_thread`:

```c
static void *capture_thread(void *arg) {
    WorkerArgs  *a = (WorkerArgs *)arg;
    SharedState *s = a->state;
    int retry = 0;

    Camera *cam = camera_open(a->profile.camera_index,
                               a->profile.frame_width,
                               a->profile.frame_height);
    if (!cam) { s->worker_running = 0; return NULL; }

    /* Warm-up: read one frame to discover actual pixel dimensions */
    unsigned char *bgr; int w, h;
    while (!camera_read(cam, &bgr, &w, &h)) {
        if (++retry >= 10) { camera_close(cam); s->worker_running = 0; return NULL; }
    }
    retry = 0;

    /* Allocate the shared BGR slot once dimensions are known */
    size_t bgr_bytes = (size_t)w * (size_t)h * 3;
    pthread_mutex_lock(&s->bgr_lock);
    s->latest_bgr   = malloc(bgr_bytes);
    s->latest_bgr_w = w;
    s->latest_bgr_h = h;
    pthread_mutex_unlock(&s->bgr_lock);

    if (!s->latest_bgr) { camera_close(cam); s->worker_running = 0; return NULL; }

    while (s->worker_running && !g_quit) {
        if (!camera_read(cam, &bgr, &w, &h)) {
            if (++retry >= 5) {
                camera_close(cam);
                struct timespec ts = {2, 0}; nanosleep(&ts, NULL);
                cam = camera_open(a->profile.camera_index,
                                   a->profile.frame_width,
                                   a->profile.frame_height);
                retry = 0;
            }
            continue;
        }
        retry = 0;

        pthread_mutex_lock(&s->bgr_lock);
        memcpy(s->latest_bgr, bgr, bgr_bytes);
        s->latest_bgr_w = w;
        s->latest_bgr_h = h;
        s->bgr_ready    = 1;
        pthread_mutex_unlock(&s->bgr_lock);
    }

    camera_close(cam);
    return NULL;
}
```

- [ ] **Step 2: Add `inference_thread` immediately after `capture_thread`**

```c
static void *inference_thread(void *arg) {
    WorkerArgs  *a = (WorkerArgs *)arg;
    SharedState *s = a->state;

    /* Wait for capture_thread to allocate the BGR slot */
    {
        struct timespec ts = {0, 10000000}; /* 10 ms */
        while (s->worker_running && !g_quit) {
            pthread_mutex_lock(&s->bgr_lock);
            int ready = (s->latest_bgr != NULL);
            pthread_mutex_unlock(&s->bgr_lock);
            if (ready) break;
            nanosleep(&ts, NULL);
        }
    }

    int w, h;
    pthread_mutex_lock(&s->bgr_lock);
    w = s->latest_bgr_w;
    h = s->latest_bgr_h;
    pthread_mutex_unlock(&s->bgr_lock);
    if (w == 0 || h == 0) return NULL;

    unsigned char *local_bgr = malloc((size_t)w * (size_t)h * 3);
    if (!local_bgr) return NULL;

    Track   tracks[MAX_TRACKS];
    Counter counter = {0, 0, 0};
    BBox    dets[MAX_DETECTIONS];
    tracker_init(tracks);

    int   frame_num = 0;
    long  t0 = (long)time(NULL);
    float fps = 0.0f;
    uint8_t jpeg_buf[MAX_JPEG_BYTES];

    while (s->worker_running && !g_quit) {
        /* Grab latest raw frame — skip if none ready yet */
        {
            struct timespec ts = {0, 5000000}; /* 5 ms */
            pthread_mutex_lock(&s->bgr_lock);
            if (!s->bgr_ready) {
                pthread_mutex_unlock(&s->bgr_lock);
                nanosleep(&ts, NULL);
                continue;
            }
            memcpy(local_bgr, s->latest_bgr, (size_t)w * h * 3);
            s->bgr_ready = 0;
            pthread_mutex_unlock(&s->bgr_lock);
        }

        /* Detection */
        int n_dets = 0;
        if (!s->paused && a->det)
            n_dets = detector_run(a->det, local_bgr, w, h, dets);

        tracker_update(tracks, dets, n_dets, frame_num);

        /* Crossing detection with confirmation + cooldown guards */
        if (!s->paused) {
            for (int t = 0; t < MAX_TRACKS; t++) {
                if (!tracks[t].active)                          continue;
                if (tracks[t].hits < MIN_HITS)                  continue;
                if (!is_inside_roi(tracks[t].cx, tracks[t].cy,
                                    a->profile.roi_polygon))    continue;
                if (frame_num - tracks[t].last_crossed_frame
                        < CROSS_COOLDOWN)                        continue;
                CrossResult r = detect_crossing(
                    tracks[t].prev_cx, tracks[t].prev_cy,
                    tracks[t].cx,      tracks[t].cy,
                    a->profile.line,   a->profile.inside_direction);
                if (r == CROSS_NONE) continue;
                tracks[t].last_crossed_frame = frame_num;
                counter_update(&counter, r);
                Event e;
                e.direction = r;
                e.occupancy = counter.occupancy;
                e.timestamp = time(NULL);
                event_ring_push(&s->events, e);
                db_event_insert(a->db, a->session_id, a->profile.id,
                    r == CROSS_IN ? "in" : "out", counter.occupancy);
            }
        }

        /* FPS — update every 30 inference frames */
        if (frame_num % 30 == 0) {
            long t1 = (long)time(NULL);
            if (t1 > t0) { fps = 30.0f / (float)(t1 - t0); t0 = t1; }
        }

        overlay_draw(local_bgr, w, h,
                     a->profile.roi_polygon, a->profile.line,
                     a->profile.inside_direction, &counter,
                     tracks, MAX_TRACKS, fps);

        int jpeg_len = jpeg_encode_bgr(local_bgr, w, h,
                                        jpeg_buf, MAX_JPEG_BYTES);
        if (jpeg_len > 0)
            shared_state_write_frame(s, jpeg_buf, (size_t)jpeg_len);

        frame_num++;
    }

    free(local_bgr);
    return NULL;
}
```

- [ ] **Step 3: Update `main()` — replace single thread with two threads**

Find this block in `main()`:

```c
    WorkerArgs wargs;
    memset(&wargs, 0, sizeof(wargs));
    wargs.state = state; wargs.db = db; wargs.det = det;
    pthread_t wthread; int worker_started = 0;

    while (!g_quit) {
        mg_mgr_poll(&mgr, 33);

        if (!worker_started && state->worker_running) {
            char path[512];
            snprintf(path, sizeof(path), "%s/%s.json",
                     CFG_PROFILES_DIR, g_active_profile_id);
            if (profile_load(path, &wargs.profile) == 0) {
                strncpy(wargs.session_id, g_active_session_id, 36);
                pthread_create(&wthread, NULL, worker_thread, &wargs);
                worker_started = 1;
            }
        }

        if (worker_started && !state->worker_running) {
            pthread_join(wthread, NULL);
            worker_started = 0;
        }
    }

    state->worker_running = 0;
    if (worker_started) { state->worker_running = 0; pthread_join(wthread, NULL); }
```

Replace it with:

```c
    WorkerArgs wargs;
    memset(&wargs, 0, sizeof(wargs));
    wargs.state = state; wargs.db = db; wargs.det = det;
    pthread_t cap_thread, inf_thread;
    int threads_started = 0;

    while (!g_quit) {
        mg_mgr_poll(&mgr, 33);

        if (!threads_started && state->worker_running) {
            char path[512];
            snprintf(path, sizeof(path), "%s/%s.json",
                     CFG_PROFILES_DIR, g_active_profile_id);
            if (profile_load(path, &wargs.profile) == 0) {
                strncpy(wargs.session_id, g_active_session_id, 36);
                pthread_create(&cap_thread, NULL, capture_thread, &wargs);
                pthread_create(&inf_thread, NULL, inference_thread, &wargs);
                threads_started = 1;
            }
        }

        if (threads_started && !state->worker_running) {
            pthread_join(cap_thread, NULL);
            pthread_join(inf_thread, NULL);
            free(state->latest_bgr);
            state->latest_bgr = NULL;
            threads_started = 0;
        }
    }

    state->worker_running = 0;
    if (threads_started) {
        pthread_join(cap_thread, NULL);
        pthread_join(inf_thread, NULL);
    }
```

- [ ] **Step 4: Build**

```
cd build-release && ninja -j4
```

Expected: compiles cleanly, `doorway-counter.exe` linked.

- [ ] **Step 5: Run all unit tests**

```
cd build-release && ctest --output-on-failure
```

Expected: 4/4 test suites pass (counter, tracker, db, calibration_math).

- [ ] **Step 6: Manual smoke test**

Run `run.bat`, open `http://localhost:8000`, create or select a profile, navigate to the counting view.

Verify:
- No GStreamer warnings in the server console
- MJPEG stream shows live camera feed with ROI box and counting line overlay
- Walking through the doorway registers exactly 1 IN event in the WebSocket log
- Walking back registers 1 OUT event
- Walking through quickly still registers 1 IN (not 2–3)

- [ ] **Step 7: Commit**

```bash
git add src/main.c
git commit -m "feat: two-thread pipeline — capture + inference decoupled for smooth stream"
```

---

## Self-Review Notes

**Spec coverage check:**
- GStreamer fix → Task 1 ✓
- `hits` + `last_crossed_frame` fields → Task 2 ✓
- `MIN_HITS`, `CROSS_COOLDOWN`, `MAX_AGE=8` → Task 2 ✓
- `SharedState` BGR slot → Task 3 ✓
- `shared_state_init` `bgr_lock` init → Task 3 ✓
- Heap-allocate `SharedState` → Task 4 ✓
- `capture_thread` implementation → Task 5 ✓
- `inference_thread` implementation → Task 5 ✓
- Camera retry logic in capture thread → Task 5 ✓
- `free(state->latest_bgr)` on shutdown → Task 4 + Task 5 ✓
- All existing tests still pass → Task 2 Step 7, Task 5 Step 5 ✓

**Type consistency:**
- `MIN_HITS`, `CROSS_COOLDOWN` defined in `tracker.h` (Task 2) and used in `main.c` (Task 5) ✓
- `s->bgr_lock`, `s->latest_bgr`, `s->bgr_ready` defined in `stream.h` (Task 3) and used in `main.c` (Task 5) ✓
- `WorkerArgs.state` is `SharedState *` throughout ✓
