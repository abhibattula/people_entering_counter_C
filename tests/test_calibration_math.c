#include "test_runner.h"
#include "calibration_math.h"

static int test_order_quad(void) {
    Point2f pts[4] = {{540,380},{100,100},{540,100},{100,380}};
    order_quad(pts);
    CHECK(pts[0].x == 100 && pts[0].y == 100);
    CHECK(pts[1].x == 540 && pts[1].y == 100);
    CHECK(pts[2].x == 540 && pts[2].y == 380);
    CHECK(pts[3].x == 100 && pts[3].y == 380);
    return 0;
}

static int test_midpoint_line(void) {
    Point2f poly[4] = {{100,100},{540,100},{540,380},{100,380}};
    CountingLine l = midpoint_counting_line(poly);
    CHECK(l.y1 == 240 && l.y2 == 240);
    CHECK(l.x1 == 100 && l.x2 == 540);
    return 0;
}

static int test_direction_upper_half(void) {
    Point2f poly[4] = {{100,50},{540,50},{540,200},{100,200}};
    Direction d = infer_inside_direction(poly, 640, 480);
    CHECK(d == DIR_DOWN);
    return 0;
}

static int test_direction_lower_half(void) {
    Point2f poly[4] = {{100,280},{540,280},{540,430},{100,430}};
    Direction d = infer_inside_direction(poly, 640, 480);
    CHECK(d == DIR_UP);
    return 0;
}

int main(void) {
    RUN(test_order_quad);
    RUN(test_midpoint_line);
    RUN(test_direction_upper_half);
    RUN(test_direction_lower_half);
    SUMMARY();
}
