#pragma once
#include "types.h"

#define MAX_TRACKS  32
#define MAX_AGE      8   /* 0.8 s at 10 fps inference */
#define MIN_HITS     2   /* consecutive detections before a track can count */

typedef struct {
    int   id;
    BBox  bbox;
    float cx, cy;
    float prev_cx, prev_cy;
    float roi_prev_cx;    /* last centroid position while inside ROI */
    float roi_prev_cy;
    int   roi_prev_valid; /* 1 once track has been seen inside ROI   */
    int   age;
    int   hits;
    int   active;
} Track;

void  tracker_init(Track tracks[MAX_TRACKS]);
void  tracker_update(Track tracks[MAX_TRACKS],
                     BBox dets[], int n_dets, int frame_num);
float bbox_iou(BBox a, BBox b);
