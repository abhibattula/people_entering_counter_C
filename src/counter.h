#pragma once
#include "types.h"

typedef enum { CROSS_NONE, CROSS_IN, CROSS_OUT } CrossResult;
typedef struct { int total_in, total_out, occupancy; } Counter;
typedef struct {
    CrossResult direction;
    int         occupancy;
    time_t      timestamp;
} Event;

#define EVENT_RING_SIZE 256
typedef struct {
    Event           buf[EVENT_RING_SIZE];
    int             head, tail;
    pthread_mutex_t lock;
} EventRing;

CrossResult detect_crossing(float prev_cx, float prev_cy,
                             float cx, float cy,
                             CountingLine line, Direction dir);
int  is_inside_roi(float cx, float cy, Point2f polygon[4]);
void counter_update(Counter *c, CrossResult r);
void event_ring_init(EventRing *ring);
void event_ring_push(EventRing *ring, Event e);
int  event_ring_pop(EventRing *ring, Event *out);
