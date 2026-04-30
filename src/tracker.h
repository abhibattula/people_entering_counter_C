#pragma once
#include "types.h"

#define MAX_TRACKS      32
#define MAX_AGE          8   /* was 30; 0.8 s at 10 fps inference */
#define MIN_HITS         3   /* detections needed before a track can count */
#define CROSS_COOLDOWN  45   /* inference frames min between crossings per track */

typedef struct {
    int   id;
    BBox  bbox;
    float cx, cy;
    float prev_cx, prev_cy;
    int   age;
    int   hits;                /* matched-frame counter */
    int   last_crossed_frame;  /* frame_num of last firing crossing event */
    int   active;
} Track;

void  tracker_init(Track tracks[MAX_TRACKS]);
void  tracker_update(Track tracks[MAX_TRACKS],
                     BBox dets[], int n_dets, int frame_num);
float bbox_iou(BBox a, BBox b);
