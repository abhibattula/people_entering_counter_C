#pragma once
#include "types.h"

typedef struct Detector Detector;

#ifdef __cplusplus
extern "C" {
#endif

Detector *detector_init(const char *onnx_path);
int       detector_run(Detector *d,
                       unsigned char *bgr, int w, int h,
                       BBox dets[MAX_DETECTIONS]);
void      detector_free(Detector *d);
int       detector_is_loaded(void);

#ifdef __cplusplus
}
#endif
