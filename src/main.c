#ifdef _WIN32
#include <direct.h>
#define make_dir(p) _mkdir(p)
#else
#include <sys/stat.h>
#define make_dir(p) mkdir(p, 0755)
#endif

#include "config.h"
#include "camera.h"
#include "detector.h"
#include "tracker.h"
#include "counter.h"
#include "overlay.h"
#include "stream.h"
#include "db.h"
#include "profile.h"
#include "mongoose.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <signal.h>
#include <pthread.h>
#include <time.h>

static volatile int g_quit = 0;
static void on_signal(int s) { (void)s; g_quit = 1; }

typedef struct {
    SharedState *state;
    Profile      profile;
    sqlite3     *db;
    char         session_id[37];
    Detector    *det;
} WorkerArgs;

static void *worker_thread(void *arg) {
    WorkerArgs *a = (WorkerArgs *)arg;
    SharedState *s = a->state;

    Camera *cam = camera_open(a->profile.camera_index,
                               a->profile.frame_width,
                               a->profile.frame_height);
    if (!cam) { s->worker_running = 0; return NULL; }

    Track   tracks[MAX_TRACKS];
    Counter counter = {0, 0, 0};
    BBox    dets[MAX_DETECTIONS];
    tracker_init(tracks);

    int   frame_num = 0, retry = 0;
    long  t0 = (long)time(NULL);
    float fps = 0.0f;

    while (s->worker_running && !g_quit) {
        unsigned char *bgr; int w, h;
        if (!camera_read(cam, &bgr, &w, &h)) {
            if (++retry >= 5) {
                camera_close(cam);
                struct timespec ts = {2, 0}; nanosleep(&ts, NULL);
                cam = camera_open(a->profile.camera_index,
                                  a->profile.frame_width,
                                  a->profile.frame_height);
                tracker_init(tracks); retry = 0;
            }
            continue;
        }
        retry = 0;

        int n_dets = 0;
        if (!s->paused && a->det)
            n_dets = detector_run(a->det, bgr, w, h, dets);

        tracker_update(tracks, dets, n_dets, frame_num++);

        if (!s->paused) {
            for (int t = 0; t < MAX_TRACKS; t++) {
                if (!tracks[t].active) continue;
                if (!is_inside_roi(tracks[t].cx, tracks[t].cy,
                                   a->profile.roi_polygon)) continue;
                CrossResult r = detect_crossing(
                    tracks[t].prev_cx, tracks[t].prev_cy,
                    tracks[t].cx,      tracks[t].cy,
                    a->profile.line, a->profile.inside_direction);
                if (r == CROSS_NONE) continue;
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

        if (frame_num % 30 == 0) {
            long t1 = (long)time(NULL);
            if (t1 > t0) { fps = 30.0f / (float)(t1 - t0); t0 = t1; }
        }

        overlay_draw(bgr, w, h, a->profile.roi_polygon, a->profile.line,
                     a->profile.inside_direction, &counter,
                     tracks, MAX_TRACKS, fps);

        uint8_t jpeg_buf[MAX_JPEG_BYTES];
        int jpeg_len = jpeg_encode_bgr(bgr, w, h, jpeg_buf, MAX_JPEG_BYTES);
        if (jpeg_len > 0)
            shared_state_write_frame(s, jpeg_buf, (size_t)jpeg_len);
    }
    camera_close(cam);
    return NULL;
}

int main(int argc, char **argv) {
    (void)argc; (void)argv;
    signal(SIGINT,  on_signal);
    signal(SIGTERM, on_signal);

    config_load();

    /* Create runtime directories */
    make_dir("data");
    make_dir(CFG_PROFILES_DIR);

    sqlite3 *db = db_open(CFG_DB_PATH);
    if (!db) { fprintf(stderr, "Cannot open DB: %s\n", CFG_DB_PATH); return 1; }
    db_cleanup_orphans(db);

    Detector *det = detector_init(CFG_MODEL_PATH);
    if (!det) {
        fprintf(stderr, "Warning: model not loaded from %s\n", CFG_MODEL_PATH);
        /* Allow startup without model — health endpoint will report degraded */
    }

    SharedState *state = calloc(1, sizeof(SharedState));
    if (!state) { fprintf(stderr, "OOM: SharedState\n"); return 1; }
    shared_state_init(state);
    stream_set_globals(state, db);

    struct mg_mgr mgr; mg_mgr_init(&mgr);
    char addr[32]; snprintf(addr, sizeof(addr), "http://0.0.0.0:%d", CFG_PORT);
    if (!mg_http_listen(&mgr, addr, stream_event_handler, NULL)) {
        fprintf(stderr, "Cannot bind port %d\n", CFG_PORT); return 1;
    }
    printf("Doorway counter running at http://localhost:%d\n", CFG_PORT);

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
    mg_mgr_free(&mgr);
    if (det) detector_free(det);
    db_cleanup_orphans(db); db_close(db);
    free(state->latest_bgr);
    free(state);
    printf("Shutdown complete.\n");
    return 0;
}
