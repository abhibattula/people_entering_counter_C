#include "counter.h"
#include <string.h>
#include <time.h>

CrossResult detect_crossing(float prev_cx, float prev_cy,
                             float cx, float cy,
                             CountingLine line, Direction dir)
{
    float mid;
    int was_inside, now_inside;

    if (dir == DIR_UP || dir == DIR_DOWN) {
        mid = (line.y1 + line.y2) / 2.0f;
        was_inside = (dir == DIR_UP) ? (prev_cy < mid) : (prev_cy > mid);
        now_inside = (dir == DIR_UP) ? (cy      < mid) : (cy      > mid);
    } else {
        mid = (line.x1 + line.x2) / 2.0f;
        was_inside = (dir == DIR_LEFT) ? (prev_cx < mid) : (prev_cx > mid);
        now_inside = (dir == DIR_LEFT) ? (cx      < mid) : (cx      > mid);
    }
    if (!was_inside && now_inside)  return CROSS_IN;
    if ( was_inside && !now_inside) return CROSS_OUT;
    return CROSS_NONE;
}

/* Ray-casting point-in-polygon — no OpenCV needed */
int is_inside_roi(float px, float py, Point2f polygon[4])
{
    int inside = 0;
    for (int i = 0, j = 3; i < 4; j = i++) {
        float xi = polygon[i].x, yi = polygon[i].y;
        float xj = polygon[j].x, yj = polygon[j].y;
        if (((yi > py) != (yj > py)) &&
            (px < (xj - xi) * (py - yi) / (yj - yi) + xi))
            inside = !inside;
    }
    return inside;
}

void counter_update(Counter *c, CrossResult r)
{
    if (r == CROSS_IN)  c->total_in++;
    if (r == CROSS_OUT) c->total_out++;
    c->occupancy = c->total_in - c->total_out;
    if (c->occupancy < 0) c->occupancy = 0;
}

void event_ring_init(EventRing *ring)
{
    memset(ring, 0, sizeof(*ring));
    pthread_mutex_init(&ring->lock, NULL);
}

void event_ring_push(EventRing *ring, Event e)
{
    pthread_mutex_lock(&ring->lock);
    ring->buf[ring->head % EVENT_RING_SIZE] = e;
    ring->head++;
    if (ring->head - ring->tail > EVENT_RING_SIZE)
        ring->tail = ring->head - EVENT_RING_SIZE;
    pthread_mutex_unlock(&ring->lock);
}

int event_ring_pop(EventRing *ring, Event *out)
{
    pthread_mutex_lock(&ring->lock);
    if (ring->tail == ring->head) {
        pthread_mutex_unlock(&ring->lock);
        return 0;
    }
    *out = ring->buf[ring->tail % EVENT_RING_SIZE];
    ring->tail++;
    pthread_mutex_unlock(&ring->lock);
    return 1;
}
