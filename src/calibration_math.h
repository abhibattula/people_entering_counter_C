#pragma once
#include "types.h"

#ifdef __cplusplus
extern "C" {
#endif

void         order_quad(Point2f pts[4]);
CountingLine midpoint_counting_line(Point2f polygon[4]);
Direction    infer_inside_direction(Point2f polygon[4],
                                    int frame_w, int frame_h);

#ifdef __cplusplus
}
#endif
