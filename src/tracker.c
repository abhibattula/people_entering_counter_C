#include "tracker.h"
#include <string.h>

static int _next_id = 1;

void tracker_init(Track tracks[MAX_TRACKS])
{
    memset(tracks, 0, sizeof(Track) * MAX_TRACKS);
    _next_id = 1;
}

float bbox_iou(BBox a, BBox b)
{
    float ix1 = a.x1 > b.x1 ? a.x1 : b.x1;
    float iy1 = a.y1 > b.y1 ? a.y1 : b.y1;
    float ix2 = a.x2 < b.x2 ? a.x2 : b.x2;
    float iy2 = a.y2 < b.y2 ? a.y2 : b.y2;
    if (ix2 <= ix1 || iy2 <= iy1) return 0.0f;
    float inter  = (ix2 - ix1) * (iy2 - iy1);
    float area_a = (a.x2 - a.x1) * (a.y2 - a.y1);
    float area_b = (b.x2 - b.x1) * (b.y2 - b.y1);
    return inter / (area_a + area_b - inter);
}

void tracker_update(Track tracks[MAX_TRACKS],
                    BBox dets[], int n_dets, int frame_num)
{
    (void)frame_num;
    int matched_track[MAX_TRACKS]   = {0};
    int matched_det[MAX_DETECTIONS] = {0};

    /* greedy IoU matching */
    for (;;) {
        int   best_t = -1, best_d = -1;
        float best_iou = 0.30f;
        for (int t = 0; t < MAX_TRACKS; t++) {
            if (!tracks[t].active || matched_track[t]) continue;
            for (int d = 0; d < n_dets; d++) {
                if (matched_det[d]) continue;
                float iou = bbox_iou(tracks[t].bbox, dets[d]);
                if (iou > best_iou) { best_iou = iou; best_t = t; best_d = d; }
            }
        }
        if (best_t < 0) break;
        matched_track[best_t] = 1;
        matched_det[best_d]   = 1;
        Track *tr = &tracks[best_t];
        tr->prev_cx = tr->cx;
        tr->prev_cy = tr->cy;
        tr->bbox    = dets[best_d];
        tr->cx      = (dets[best_d].x1 + dets[best_d].x2) / 2.0f;
        tr->cy      = (dets[best_d].y1 + dets[best_d].y2) / 2.0f;
        tr->age     = 0;
        tr->hits++;
        if (tr->hits > 1000) tr->hits = MIN_HITS;
    }

    /* age out unmatched active tracks */
    for (int t = 0; t < MAX_TRACKS; t++) {
        if (!tracks[t].active || matched_track[t]) continue;
        tracks[t].age++;
        if (tracks[t].age > MAX_AGE) tracks[t].active = 0;
    }

    /* create new tracks for unmatched detections */
    for (int d = 0; d < n_dets; d++) {
        if (matched_det[d]) continue;
        for (int t = 0; t < MAX_TRACKS; t++) {
            if (tracks[t].active) continue;
            tracks[t].active         = 1;
            tracks[t].id             = _next_id++;
            tracks[t].bbox           = dets[d];
            tracks[t].cx             = (dets[d].x1 + dets[d].x2) / 2.0f;
            tracks[t].cy             = (dets[d].y1 + dets[d].y2) / 2.0f;
            tracks[t].prev_cx        = tracks[t].cx;
            tracks[t].prev_cy        = tracks[t].cy;
            tracks[t].roi_prev_cx    = tracks[t].cx;
            tracks[t].roi_prev_cy    = tracks[t].cy;
            tracks[t].roi_prev_valid = 0;
            tracks[t].age            = 0;
            tracks[t].hits           = 1;
            break;
        }
    }
}
