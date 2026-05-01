#pragma once
#include "counter.h"
#include "tracker.h"
#include <sqlite3.h>
#include <stdint.h>

#define MAX_JPEG_BYTES (512 * 1024)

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

void shared_state_init(SharedState *s);
void shared_state_write_frame(SharedState *s,
                               const uint8_t *jpeg, size_t len);

/* mongoose forward declaration — include mongoose.h before stream.h in .c files */
struct mg_connection;
struct mg_http_message;
void stream_event_handler(struct mg_connection *c, int ev, void *ev_data);
void stream_set_globals(SharedState *state, sqlite3 *db);

extern char g_active_session_id[37];
extern char g_active_profile_id[37];
