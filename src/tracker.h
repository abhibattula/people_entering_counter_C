#pragma once
#include "types.h"

#define MAX_TRACKS 32
#define MAX_AGE    30

typedef struct {
    int   id;
    BBox  bbox;
    float cx, cy;
    float prev_cx, prev_cy;
    int   age;
    int   active;
} Track;

void  tracker_init(Track tracks[MAX_TRACKS]);
void  tracker_update(Track tracks[MAX_TRACKS],
                     BBox dets[], int n_dets, int frame_num);
float bbox_iou(BBox a, BBox b);
