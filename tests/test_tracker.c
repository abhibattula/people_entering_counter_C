#include "test_runner.h"
#include "tracker.h"

static int test_iou_perfect_overlap(void) {
    BBox a = {0,0,100,100,1.0f,0};
    CHECK(bbox_iou(a, a) > 0.999f);
    return 0;
}

static int test_iou_no_overlap(void) {
    BBox a = {0,0,50,50,1.0f,0};
    BBox b = {100,100,150,150,1.0f,0};
    CHECK(bbox_iou(a, b) == 0.0f);
    return 0;
}

static int test_iou_partial(void) {
    BBox a = {0,0,100,100,1.0f,0};
    BBox b = {50,50,150,150,1.0f,0};
    float iou = bbox_iou(a, b);
    CHECK(iou > 0.14f && iou < 0.15f);
    return 0;
}

static int test_track_created_on_new_detection(void) {
    Track tracks[MAX_TRACKS];
    tracker_init(tracks);
    BBox dets[1] = {{100,100,200,200,0.9f,0}};
    tracker_update(tracks, dets, 1, 1);
    CHECK(tracks[0].active == 1);
    CHECK(tracks[0].id == 1);
    CHECK(tracks[0].prev_cx == tracks[0].cx);
    CHECK(tracks[0].prev_cy == tracks[0].cy);
    return 0;
}

static int test_track_matches_same_box(void) {
    Track tracks[MAX_TRACKS];
    tracker_init(tracks);
    BBox dets[1] = {{100,100,200,200,0.9f,0}};
    tracker_update(tracks, dets, 1, 1);
    int id_first = tracks[0].id;
    tracker_update(tracks, dets, 1, 2);
    CHECK(tracks[0].id == id_first);
    CHECK(tracks[0].age == 0);
    return 0;
}

static int test_track_ages_out(void) {
    Track tracks[MAX_TRACKS];
    tracker_init(tracks);
    BBox dets[1] = {{100,100,200,200,0.9f,0}};
    tracker_update(tracks, dets, 1, 1);
    BBox none[1];
    for (int i = 0; i < MAX_AGE + 1; i++)
        tracker_update(tracks, none, 0, 2 + i);
    CHECK(tracks[0].active == 0);
    return 0;
}

static int test_new_track_hits_is_one(void) {
    Track tracks[MAX_TRACKS];
    tracker_init(tracks);
    BBox dets[1] = {{100,100,200,200,0.9f,0}};
    tracker_update(tracks, dets, 1, 0);
    CHECK(tracks[0].hits == 1);
    return 0;
}

static int test_track_hits_increments_on_match(void) {
    Track tracks[MAX_TRACKS];
    tracker_init(tracks);
    BBox dets[1] = {{100,100,200,200,0.9f,0}};
    tracker_update(tracks, dets, 1, 0);
    tracker_update(tracks, dets, 1, 1);
    tracker_update(tracks, dets, 1, 2);
    CHECK(tracks[0].hits == 3);
    return 0;
}

static int test_new_track_roi_prev_invalid(void) {
    Track tracks[MAX_TRACKS];
    tracker_init(tracks);
    BBox dets[1] = {{100,100,200,200,0.9f,0}};
    tracker_update(tracks, dets, 1, 0);
    /* roi_prev_valid must start at 0 — track not yet confirmed inside ROI */
    CHECK(tracks[0].roi_prev_valid == 0);
    return 0;
}

static int test_new_track_roi_prev_position(void) {
    Track tracks[MAX_TRACKS];
    tracker_init(tracks);
    BBox dets[1] = {{100,100,200,200,0.9f,0}};
    tracker_update(tracks, dets, 1, 0);
    /* roi_prev initialised to creation centroid (150,150) */
    CHECK(tracks[0].roi_prev_cx == tracks[0].cx);
    CHECK(tracks[0].roi_prev_cy == tracks[0].cy);
    return 0;
}

int main(void) {
    RUN(test_iou_perfect_overlap);
    RUN(test_iou_no_overlap);
    RUN(test_iou_partial);
    RUN(test_track_created_on_new_detection);
    RUN(test_track_matches_same_box);
    RUN(test_track_ages_out);
    RUN(test_new_track_hits_is_one);
    RUN(test_track_hits_increments_on_match);
    RUN(test_new_track_roi_prev_invalid);
    RUN(test_new_track_roi_prev_position);
    SUMMARY();
}
