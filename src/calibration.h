#pragma once
#include "types.h"
#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    Point2f       roi_polygon[4];
    CountingLine  line;
    Direction     inside_direction;
    float         confidence;
    unsigned char *annotated_jpeg;
    size_t         annotated_len;
    int            success;
} CalibResult;

void calib_result_free(CalibResult *r);
int  calibration_run(unsigned char **bgr_frames,
                     int *widths, int *heights,
                     int n_frames, CalibResult *out);

#ifdef __cplusplus
}
#endif
