#include "test_runner.h"
#include "counter.h"

static int test_crossing_dir_down(void) {
    /* inside=down: crossing downward (increasing Y) = IN */
    CountingLine line = {0, 100, 640, 100};
    CHECK(detect_crossing(320,90,  320,110, line, DIR_DOWN) == CROSS_IN);
    CHECK(detect_crossing(320,110, 320,90,  line, DIR_DOWN) == CROSS_OUT);
    CHECK(detect_crossing(320,80,  320,90,  line, DIR_DOWN) == CROSS_NONE);
    return 0;
}

static int test_crossing_dir_up(void) {
    CountingLine line = {0, 100, 640, 100};
    CHECK(detect_crossing(320,110, 320,90,  line, DIR_UP) == CROSS_IN);
    CHECK(detect_crossing(320,90,  320,110, line, DIR_UP) == CROSS_OUT);
    return 0;
}

static int test_crossing_dir_right(void) {
    CountingLine line = {320, 0, 320, 480};
    CHECK(detect_crossing(300,240, 340,240, line, DIR_RIGHT) == CROSS_IN);
    CHECK(detect_crossing(340,240, 300,240, line, DIR_RIGHT) == CROSS_OUT);
    return 0;
}

static int test_crossing_dir_left(void) {
    CountingLine line = {320, 0, 320, 480};
    CHECK(detect_crossing(340,240, 300,240, line, DIR_LEFT) == CROSS_IN);
    CHECK(detect_crossing(300,240, 340,240, line, DIR_LEFT) == CROSS_OUT);
    return 0;
}

static int test_is_inside_roi(void) {
    Point2f poly[4] = {{100,100},{540,100},{540,380},{100,380}};
    CHECK(is_inside_roi(320, 240, poly) == 1);
    CHECK(is_inside_roi(50,  240, poly) == 0);
    CHECK(is_inside_roi(600, 240, poly) == 0);
    return 0;
}

static int test_occupancy_floor(void) {
    Counter c = {0,0,0};
    counter_update(&c, CROSS_OUT);
    CHECK(c.occupancy == 0);
    counter_update(&c, CROSS_IN);
    counter_update(&c, CROSS_IN);
    CHECK(c.occupancy == 1);
    return 0;
}

static int test_event_ring(void) {
    EventRing ring;
    event_ring_init(&ring);
    Event e = {CROSS_IN, 1, 0};
    event_ring_push(&ring, e);
    Event out;
    CHECK(event_ring_pop(&ring, &out) == 1);
    CHECK(out.direction == CROSS_IN);
    CHECK(event_ring_pop(&ring, &out) == 0);
    return 0;
}

int main(void) {
    RUN(test_crossing_dir_down);
    RUN(test_crossing_dir_up);
    RUN(test_crossing_dir_right);
    RUN(test_crossing_dir_left);
    RUN(test_is_inside_roi);
    RUN(test_occupancy_floor);
    RUN(test_event_ring);
    SUMMARY();
}
