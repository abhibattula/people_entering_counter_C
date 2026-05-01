#pragma once
#include "types.h"
#include "counter.h"
#include "tracker.h"

#ifdef __cplusplus
extern "C" {
#endif

void overlay_draw(unsigned char *bgr, int w, int h,
                  Point2f roi[4], CountingLine line,
                  Direction dir, Counter *cnt,
                  Track *tracks, int n_tracks, float fps);

int jpeg_encode_bgr(unsigned char *bgr, int w, int h,
                    uint8_t *out, size_t max_out);

#ifdef __cplusplus
}
#endif
