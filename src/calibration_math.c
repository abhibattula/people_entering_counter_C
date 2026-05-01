#include "calibration_math.h"
#include <stdlib.h>

static int cmp_y(const void *a, const void *b) {
    float ya = ((const Point2f*)a)->y, yb = ((const Point2f*)b)->y;
    return (ya > yb) - (ya < yb);
}
static int cmp_x(const void *a, const void *b) {
    float xa = ((const Point2f*)a)->x, xb = ((const Point2f*)b)->x;
    return (xa > xb) - (xa < xb);
}

void order_quad(Point2f pts[4])
{
    qsort(pts, 4, sizeof(Point2f), cmp_y);
    Point2f top[2]    = {pts[0], pts[1]};
    Point2f bottom[2] = {pts[2], pts[3]};
    qsort(top,    2, sizeof(Point2f), cmp_x);
    qsort(bottom, 2, sizeof(Point2f), cmp_x);
    pts[0] = top[0];
    pts[1] = top[1];
    pts[2] = bottom[1];
    pts[3] = bottom[0];
}

CountingLine midpoint_counting_line(Point2f polygon[4])
{
    float min_x = polygon[0].x, max_x = polygon[0].x;
    float min_y = polygon[0].y, max_y = polygon[0].y;
    for (int i = 1; i < 4; i++) {
        if (polygon[i].x < min_x) min_x = polygon[i].x;
        if (polygon[i].x > max_x) max_x = polygon[i].x;
        if (polygon[i].y < min_y) min_y = polygon[i].y;
        if (polygon[i].y > max_y) max_y = polygon[i].y;
    }
    float mid_y = (float)(int)((min_y + max_y) / 2.0f);
    CountingLine l = {min_x, mid_y, max_x, mid_y};
    return l;
}

Direction infer_inside_direction(Point2f polygon[4],
                                  int frame_w, int frame_h)
{
    (void)frame_w;
    float min_y = polygon[0].y, max_y = polygon[0].y;
    for (int i = 1; i < 4; i++) {
        if (polygon[i].y < min_y) min_y = polygon[i].y;
        if (polygon[i].y > max_y) max_y = polygon[i].y;
    }
    float cy = (min_y + max_y) / 2.0f;
    return (cy < frame_h / 2.0f) ? DIR_DOWN : DIR_UP;
}
