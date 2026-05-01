# Counting Accuracy & Smoothness Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Fix missing OUT counts, fast-exit detection, stream jitter, and overlay readability to match the Python reference behaviour.

**Architecture:** Remove the CROSS_COOLDOWN that blocked OUTs; replace the tracker's `prev_cx/cy` with a ROI-aware `roi_prev_cx/cy` that only advances while the centroid is inside the ROI; add a 512 KB `ovl_jpeg` buffer so the capture thread can re-broadcast the last overlaid frame at ~30 fps between inference cycles; improve the overlay with a label background and counting-line text.

**Tech Stack:** C11, C++17, OpenCV, pthreads (winpthread), mongoose, cJSON

---

## File Map

| File | What changes |
|---|---|
| `src/tracker.h` | Remove `CROSS_COOLDOWN`, `last_crossed_frame`; add `roi_prev_cx/cy/valid`; `MIN_HITS` 3→2 |
| `src/tracker.c` | Init `roi_prev_cx/cy/valid` in new-track block; remove `last_crossed_frame` init |
| `src/stream.h` | Add `ovl_jpeg[MAX_JPEG_BYTES]`, `ovl_len`, `ovl_lock` to `SharedState` |
| `src/stream.c` | Init `ovl_lock`, zero `ovl_len` in `shared_state_init` |
| `src/main.c` | Replace crossing block; rolling FPS; `ovl_jpeg` copy; capture 30-fps re-broadcast |
| `src/overlay.cpp` | HUMAN DOOR background rect; COUNT LINE label |
| `tests/test_tracker.c` | Remove `test_new_track_last_crossed_frame`; add two `roi_prev` tests |

---

## Task 1 — Tracker struct: remove cooldown, add roi_prev fields

**Files:**
- Modify: `src/tracker.h`
- Modify: `src/tracker.c`
- Modify: `tests/test_tracker.c`

- [ ] **Step 1: Add failing tests for `roi_prev` fields**

In `tests/test_tracker.c`, replace the entire file with:

```c
#include "test_runner.h"
#include "tracker.h"

static int test_iou_perfect_overlap(void) {
    BBox a = {0,0,100,100,1.0f,0};
    CHECK(bbox_iou(a, a) > 0.999f);
    return 0;
}

static int test_iou_no_overlap(void) {
    BBox a = {0,0,50,50,1.0f,0};
    BBox b = {100,100,150,150,1.0f,0};
    CHECK(bbox_iou(a, b) == 0.0f);
    return 0;
}

static int test_iou_partial(void) {
    BBox a = {0,0,100,100,1.0f,0};
    BBox b = {50,50,150,150,1.0f,0};
    float iou = bbox_iou(a, b);
    CHECK(iou > 0.14f && iou < 0.15f);
    return 0;
}

static int test_track_created_on_new_detection(void) {
    Track tracks[MAX_TRACKS];
    tracker_init(tracks);
    BBox dets[1] = {{100,100,200,200,0.9f,0}};
    tracker_update(tracks, dets, 1, 1);
    CHECK(tracks[0].active == 1);
    CHECK(tracks[0].id == 1);
    CHECK(tracks[0].prev_cx == tracks[0].cx);
    CHECK(tracks[0].prev_cy == tracks[0].cy);
    return 0;
}

static int test_track_matches_same_box(void) {
    Track tracks[MAX_TRACKS];
    tracker_init(tracks);
    BBox dets[1] = {{100,100,200,200,0.9f,0}};
    tracker_update(tracks, dets, 1, 1);
    int id_first = tracks[0].id;
    tracker_update(tracks, dets, 1, 2);
    CHECK(tracks[0].id == id_first);
    CHECK(tracks[0].age == 0);
    return 0;
}

static int test_track_ages_out(void) {
    Track tracks[MAX_TRACKS];
    tracker_init(tracks);
    BBox dets[1] = {{100,100,200,200,0.9f,0}};
    tracker_update(tracks, dets, 1, 1);
    BBox none[1];
    for (int i = 0; i < MAX_AGE + 1; i++)
        tracker_update(tracks, none, 0, 2 + i);
    CHECK(tracks[0].active == 0);
    return 0;
}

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

static int test_new_track_roi_prev_invalid(void) {
    Track tracks[MAX_TRACKS];
    tracker_init(tracks);
    BBox dets[1] = {{100,100,200,200,0.9f,0}};
    tracker_update(tracks, dets, 1, 0);
    /* roi_prev_valid must start at 0 — track not yet confirmed inside ROI */
    CHECK(tracks[0].roi_prev_valid == 0);
    return 0;
}

static int test_new_track_roi_prev_position(void) {
    Track tracks[MAX_TRACKS];
    tracker_init(tracks);
    BBox dets[1] = {{100,100,200,200,0.9f,0}};
    tracker_update(tracks, dets, 1, 0);
    /* roi_prev initialised to creation centroid (150,150) */
    CHECK(tracks[0].roi_prev_cx == tracks[0].cx);
    CHECK(tracks[0].roi_prev_cy == tracks[0].cy);
    return 0;
}

int main(void) {
    RUN(test_iou_perfect_overlap);
    RUN(test_iou_no_overlap);
    RUN(test_iou_partial);
    RUN(test_track_created_on_new_detection);
    RUN(test_track_matches_same_box);
    RUN(test_track_ages_out);
    RUN(test_new_track_hits_is_one);
    RUN(test_track_hits_increments_on_match);
    RUN(test_new_track_roi_prev_invalid);
    RUN(test_new_track_roi_prev_position);
    SUMMARY();
}
```

- [ ] **Step 2: Run tests — expect 2 failures**

```
cd build-release && ninja test_tracker && ctest -R tracker --output-on-failure
```

Expected: `test_new_track_roi_prev_invalid` and `test_new_track_roi_prev_position` FAIL (fields don't exist yet).

- [ ] **Step 3: Replace `src/tracker.h` entirely**

```c
#pragma once
#include "types.h"

#define MAX_TRACKS  32
#define MAX_AGE      8   /* 0.8 s at 10 fps inference */
#define MIN_HITS     2   /* consecutive detections before a track can count */

typedef struct {
    int   id;
    BBox  bbox;
    float cx, cy;
    float prev_cx, prev_cy;
    float roi_prev_cx;    /* last centroid position while inside ROI */
    float roi_prev_cy;
    int   roi_prev_valid; /* 1 once track has been seen inside ROI   */
    int   age;
    int   hits;
    int   active;
} Track;

void  tracker_init(Track tracks[MAX_TRACKS]);
void  tracker_update(Track tracks[MAX_TRACKS],
                     BBox dets[], int n_dets, int frame_num);
float bbox_iou(BBox a, BBox b);
```

- [ ] **Step 4: Update new-track creation block in `src/tracker.c`**

Find the new-track creation block and replace it with:

```c
            tracks[t].active         = 1;
            tracks[t].id             = _next_id++;
            tracks[t].bbox           = dets[d];
            tracks[t].cx             = (dets[d].x1 + dets[d].x2) / 2.0f;
            tracks[t].cy             = (dets[d].y1 + dets[d].y2) / 2.0f;
            tracks[t].prev_cx        = tracks[t].cx;
            tracks[t].prev_cy        = tracks[t].cy;
            tracks[t].roi_prev_cx    = tracks[t].cx;
            tracks[t].roi_prev_cy    = tracks[t].cy;
            tracks[t].roi_prev_valid = 0;
            tracks[t].age            = 0;
            tracks[t].hits           = 1;
            break;
```

- [ ] **Step 5: Build and run all tests — expect all pass**

```
cd build-release && ninja -j4 && ctest --output-on-failure
```

Expected: 4/4 test suites pass, including 2 new `roi_prev` tests.

- [ ] **Step 6: Commit**

```bash
git add src/tracker.h src/tracker.c tests/test_tracker.c
git commit -m "feat: add roi_prev tracking; remove CROSS_COOLDOWN; MIN_HITS 2"
```

---

## Task 2 — SharedState `ovl_jpeg` buffer

**Files:**
- Modify: `src/stream.h`
- Modify: `src/stream.c`

- [ ] **Step 1: Add fields to `SharedState` in `src/stream.h`**

Replace the existing `SharedState` typedef with:

```c
typedef struct {
    /* MJPEG output buffer — written by inference thread */
    uint8_t         frame[MAX_JPEG_BYTES];
    size_t          frame_len;
    pthread_mutex_t frame_lock;
    EventRing       events;
    volatile int    worker_running;
    volatile int    paused;
    /* Producer-consumer BGR slot — capture writes, inference reads */
    uint8_t        *latest_bgr;
    int             latest_bgr_w;
    int             latest_bgr_h;
    volatile int    bgr_ready;
    pthread_mutex_t bgr_lock;
    /* Latest overlaid JPEG — re-broadcast by capture at ~30 fps */
    uint8_t         ovl_jpeg[MAX_JPEG_BYTES];
    size_t          ovl_len;
    pthread_mutex_t ovl_lock;
} SharedState;
```

- [ ] **Step 2: Init `ovl_lock` in `shared_state_init` in `src/stream.c`**

Replace the function with:

```c
void shared_state_init(SharedState *s) {
    memset(s, 0, sizeof(*s));
    pthread_mutex_init(&s->frame_lock, NULL);
    pthread_mutex_init(&s->bgr_lock,   NULL);
    pthread_mutex_init(&s->ovl_lock,   NULL);
    s->latest_bgr = NULL;
    s->ovl_len    = 0;
    event_ring_init(&s->events);
}
```

- [ ] **Step 3: Build**

```
cd build-release && ninja -j4
```

Expected: compiles cleanly; all 4 unit tests still pass (`ctest --output-on-failure`).

- [ ] **Step 4: Commit**

```bash
git add src/stream.h src/stream.c
git commit -m "feat: add ovl_jpeg re-broadcast buffer to SharedState"
```

---

## Task 3 — inference_thread: new crossing block + rolling FPS + ovl_jpeg copy

**Files:**
- Modify: `src/main.c`

This task replaces three sections inside `inference_thread`:
1. The local variable declarations (remove `long t0`, add rolling FPS state)
2. The crossing-detection block (ROI-aware prev, no cooldown)
3. The FPS update + JPEG write block

- [ ] **Step 1: Update local variable declarations**

Find this block near the top of `inference_thread` (after `tracker_init`):

```c
    int   frame_num = 0;
    long  t0 = (long)time(NULL);
    float fps = 0.0f;
    uint8_t jpeg_buf[MAX_JPEG_BYTES];
```

Replace with:

```c
    int   frame_num = 0;
    float fps = 0.0f;
    uint8_t jpeg_buf[MAX_JPEG_BYTES];
    /* Rolling FPS — circular buffer of last 30 frame timestamps */
    struct timespec ft_buf[30];
    int ft_head = 0, ft_count = 0;
```

- [ ] **Step 2: Replace the crossing-detection block**

Find and replace this entire block:

```c
        /* Crossing detection with confirmation + cooldown guards */
        if (!s->paused) {
            for (int t = 0; t < MAX_TRACKS; t++) {
                if (!tracks[t].active)                              continue;
                if (tracks[t].hits < MIN_HITS)                      continue;
                if (!is_inside_roi(tracks[t].cx, tracks[t].cy,
                                    a->profile.roi_polygon))        continue;
                if (frame_num - tracks[t].last_crossed_frame
                        < CROSS_COOLDOWN)                            continue;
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
```

With:

```c
        /* Crossing detection — ROI-aware prev, no cooldown */
        if (!s->paused) {
            for (int t = 0; t < MAX_TRACKS; t++) {
                if (!tracks[t].active)         continue;
                if (tracks[t].hits < MIN_HITS) continue;
                if (!tracks[t].roi_prev_valid) continue;

                int curr_in = is_inside_roi(tracks[t].cx, tracks[t].cy,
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

                /* Advance ROI-aware prev only while inside ROI */
                if (curr_in) {
                    tracks[t].roi_prev_cx    = tracks[t].cx;
                    tracks[t].roi_prev_cy    = tracks[t].cy;
                    tracks[t].roi_prev_valid = 1;
                }
            }
        }
```

- [ ] **Step 3: Replace the FPS update + JPEG write block**

Find and replace this block (near end of the while loop):

```c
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
```

With:

```c
        /* Rolling FPS — update every frame */
        clock_gettime(CLOCK_MONOTONIC, &ft_buf[ft_head % 30]);
        ft_head++;
        if (ft_count < 30) ft_count++;
        if (ft_count >= 2) {
            struct timespec *oldest = &ft_buf[(ft_head - ft_count + 30) % 30];
            struct timespec *newest = &ft_buf[(ft_head - 1 + 30) % 30];
            double elapsed = (newest->tv_sec  - oldest->tv_sec)
                           + (newest->tv_nsec - oldest->tv_nsec) * 1e-9;
            if (elapsed > 0.0)
                fps = (float)(ft_count - 1) / (float)elapsed;
        }

        overlay_draw(local_bgr, w, h,
                     a->profile.roi_polygon, a->profile.line,
                     a->profile.inside_direction, &counter,
                     tracks, MAX_TRACKS, fps);

        int jpeg_len = jpeg_encode_bgr(local_bgr, w, h,
                                        jpeg_buf, MAX_JPEG_BYTES);
        if (jpeg_len > 0) {
            shared_state_write_frame(s, jpeg_buf, (size_t)jpeg_len);
            /* Store for capture thread to re-broadcast at ~30 fps */
            pthread_mutex_lock(&s->ovl_lock);
            memcpy(s->ovl_jpeg, jpeg_buf, (size_t)jpeg_len);
            s->ovl_len = (size_t)jpeg_len;
            pthread_mutex_unlock(&s->ovl_lock);
        }

        frame_num++;
```

- [ ] **Step 4: Build**

```
cd build-release && ninja -j4
```

Expected: compiles cleanly, `doorway-counter.exe` linked.

- [ ] **Step 5: Run all tests**

```
cd build-release && ctest --output-on-failure
```

Expected: 4/4 pass.

- [ ] **Step 6: Commit**

```bash
git add src/main.c
git commit -m "fix: ROI-aware prev crossing detection, rolling FPS, ovl_jpeg copy"
```

---

## Task 4 — capture_thread: 30-fps re-broadcast

**Files:**
- Modify: `src/main.c`

- [ ] **Step 1: Add re-broadcast block inside capture_thread's while loop**

Find the end of the BGR write block inside `capture_thread`'s while loop:

```c
        pthread_mutex_lock(&s->bgr_lock);
        memcpy(s->latest_bgr, bgr, bgr_bytes);
        s->latest_bgr_w = w;
        s->latest_bgr_h = h;
        s->bgr_ready    = 1;
        pthread_mutex_unlock(&s->bgr_lock);
    }
```

Replace with:

```c
        pthread_mutex_lock(&s->bgr_lock);
        memcpy(s->latest_bgr, bgr, bgr_bytes);
        s->latest_bgr_w = w;
        s->latest_bgr_h = h;
        s->bgr_ready    = 1;
        pthread_mutex_unlock(&s->bgr_lock);

        /* Re-broadcast latest overlaid JPEG — keeps stream at ~30 fps
           between inference frames, matching Python asyncio.sleep(1/30) */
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
    }
```

- [ ] **Step 2: Build**

```
cd build-release && ninja -j4
```

Expected: compiles cleanly.

- [ ] **Step 3: Run all tests**

```
cd build-release && ctest --output-on-failure
```

Expected: 4/4 pass.

- [ ] **Step 4: Manual smoke test**

Run `run.bat`, open `http://localhost:8000`, start a counting session.

Verify:
- MJPEG stream no longer shows a static frozen frame between inference updates
- Bounding boxes persist between inference frames (same overlaid JPEG re-broadcast)
- Stream feels smooth, close to Python reference

- [ ] **Step 5: Commit**

```bash
git add src/main.c
git commit -m "feat: capture thread re-broadcasts ovl_jpeg at 30 fps for smooth stream"
```

---

## Task 5 — Overlay improvements

**Files:**
- Modify: `src/overlay.cpp`

- [ ] **Step 1: Add HUMAN DOOR background and COUNT LINE label**

Find and replace the "HUMAN DOOR" label section and counting line section. The current code reads:

```cpp
    /* "HUMAN DOOR" label */
    int min_x = poly[0].x, min_y = poly[0].y;
    for (int i = 1; i < 4; i++) {
        if (poly[i].x < min_x) min_x = poly[i].x;
        if (poly[i].y < min_y) min_y = poly[i].y;
    }
    cv::putText(frame, "HUMAN DOOR", {min_x, std::max(min_y-8, 20)},
                cv::FONT_HERSHEY_SIMPLEX, 0.6, purple, 2);

    /* Counting line */
    cv::line(frame, {(int)line.x1,(int)line.y1},
                    {(int)line.x2,(int)line.y2}, yellow, 3);
    int mx = (int)((line.x1 + line.x2) / 2);
    int my = (int)line.y1;
```

Replace with:

```cpp
    /* "HUMAN DOOR" label — black background for readability on any bg */
    int min_x = poly[0].x, min_y = poly[0].y;
    for (int i = 1; i < 4; i++) {
        if (poly[i].x < min_x) min_x = poly[i].x;
        if (poly[i].y < min_y) min_y = poly[i].y;
    }
    {
        int label_y = std::max(min_y - 8, 20);
        int bl = 0;
        cv::Size ts = cv::getTextSize("HUMAN DOOR",
                          cv::FONT_HERSHEY_SIMPLEX, 0.6, 2, &bl);
        cv::rectangle(frame,
            cv::Point(min_x - 2,            label_y - ts.height - 4),
            cv::Point(min_x + ts.width + 2, label_y + 4),
            black, cv::FILLED);
        cv::putText(frame, "HUMAN DOOR", cv::Point(min_x, label_y),
                    cv::FONT_HERSHEY_SIMPLEX, 0.6, purple, 2);
    }

    /* Counting line + "COUNT LINE" label */
    cv::line(frame, {(int)line.x1,(int)line.y1},
                    {(int)line.x2,(int)line.y2}, yellow, 3);
    int mx = (int)((line.x1 + line.x2) / 2);
    int my = (int)line.y1;
    cv::putText(frame, "COUNT LINE",
                cv::Point(mx - 45, my - 8),
                cv::FONT_HERSHEY_SIMPLEX, 0.45, yellow, 1);
```

- [ ] **Step 2: Build**

```
cd build-release && ninja -j4
```

Expected: compiles cleanly.

- [ ] **Step 3: Manual visual check**

Run `run.bat`, start a counting session, open the stream in a browser.

Verify:
- "HUMAN DOOR" label has a black filled background — readable on all backgrounds
- "COUNT LINE" text appears just above the yellow counting line at its midpoint

- [ ] **Step 4: Run all tests**

```
cd build-release && ctest --output-on-failure
```

Expected: 4/4 pass.

- [ ] **Step 5: Commit**

```bash
git add src/overlay.cpp
git commit -m "feat: HUMAN DOOR label background; COUNT LINE overlay label"
```

---

## Self-Review

**Spec coverage:**
- Remove `CROSS_COOLDOWN` → Task 1 (tracker.h) ✓
- `last_crossed_frame` removed → Task 1 (tracker.h, tracker.c) ✓
- `roi_prev_cx/cy/valid` added → Task 1 ✓
- `MIN_HITS` 3→2 → Task 1 ✓
- `ovl_jpeg / ovl_len / ovl_lock` → Task 2 ✓
- `shared_state_init` init `ovl_lock` → Task 2 ✓
- Crossing block with `roi_prev`, no cooldown → Task 3 ✓
- Rolling FPS → Task 3 ✓
- `ovl_jpeg` copy after encode → Task 3 ✓
- Capture re-broadcast at 30 fps → Task 4 ✓
- HUMAN DOOR background → Task 5 ✓
- COUNT LINE label → Task 5 ✓
- Unit tests for `roi_prev_valid`, `roi_prev_cx/cy` → Task 1 ✓
- Remove obsolete `test_new_track_last_crossed_frame` → Task 1 ✓

**Type consistency:**
- `tracks[t].roi_prev_cx/cy/valid` defined in Task 1 (tracker.h) and used in Task 3 (main.c) ✓
- `s->ovl_jpeg / ovl_len / ovl_lock` defined in Task 2 (stream.h) and used in Task 3 + 4 (main.c) ✓
- `MIN_HITS` changed in Task 1, referenced in Task 3 ✓
- `shared_state_write_frame` signature unchanged ✓
