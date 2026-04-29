#include "calibration.h"
#include "calibration_math.h"
#include <opencv2/imgproc.hpp>
#include <opencv2/imgcodecs.hpp>
#include <cstring>
#include <cstdlib>
#include <algorithm>

void calib_result_free(CalibResult *r) {
    free(r->annotated_jpeg);
    r->annotated_jpeg = nullptr;
    r->annotated_len  = 0;
}

/* Decode a frame: if h==0 the data is JPEG-encoded with byte length w;
   otherwise it is raw BGR pixels. Returns empty Mat on failure. */
static cv::Mat decode_frame(unsigned char *data, int w, int h) {
    if (h == 0) {
        std::vector<uchar> buf(data, data + w);
        return cv::imdecode(buf, cv::IMREAD_COLOR);
    }
    return cv::Mat(h, w, CV_8UC3, data).clone();
}

static int pick_best_frame(unsigned char **bgr, int *ws, int *hs, int n) {
    int best = 0; double best_std = 0;
    for (int i = 0; i < n; i++) {
        cv::Mat f = decode_frame(bgr[i], ws[i], hs[i]);
        if (f.empty()) continue;
        cv::Mat g;
        cv::cvtColor(f, g, cv::COLOR_BGR2GRAY);
        cv::Scalar mean, sd;
        cv::meanStdDev(g, mean, sd);
        if (sd[0] > best_std) { best_std = sd[0]; best = i; }
    }
    return best;
}

int calibration_run(unsigned char **bgr_frames,
                                int *widths, int *heights,
                                int n_frames, CalibResult *out)
{
    memset(out, 0, sizeof(*out));

    /* Resolve frame dimensions from the first successfully decoded frame */
    int w = 640, h = 480;
    for (int i = 0; i < n_frames; i++) {
        cv::Mat tmp = decode_frame(bgr_frames[i], widths[i], heights[i]);
        if (!tmp.empty()) { w = tmp.cols; h = tmp.rows; break; }
    }

    /* Canny + contour scoring */
    double best_score = 0;
    std::vector<cv::Point> best_cnt;
    float confidence = 0.3f;

    for (int fi = 0; fi < n_frames; fi++) {
        cv::Mat frame = decode_frame(bgr_frames[fi], widths[fi], heights[fi]);
        if (frame.empty()) continue;
        cv::Mat gray, edges;
        cv::cvtColor(frame, gray, cv::COLOR_BGR2GRAY);
        cv::GaussianBlur(gray, gray, {5,5}, 0);
        cv::Canny(gray, edges, 30, 100);
        cv::dilate(edges, edges, cv::Mat(), {-1,-1}, 2);

        std::vector<std::vector<cv::Point>> contours;
        cv::findContours(edges, contours, cv::RETR_EXTERNAL,
                         cv::CHAIN_APPROX_SIMPLE);
        for (auto &cnt : contours) {
            double area  = cv::contourArea(cnt);
            double ratio = area / (w * h);
            if (ratio < 0.10 || ratio > 0.80) continue;
            if (ratio > best_score) {
                best_score = ratio;
                best_cnt   = cnt;
                confidence = (float)std::min(0.95, 0.5 + ratio);
            }
        }
    }

    Point2f roi[4];
    if (!best_cnt.empty()) {
        cv::RotatedRect rect = cv::minAreaRect(best_cnt);
        cv::Point2f corners[4]; rect.points(corners);
        for (int i = 0; i < 4; i++) {
            roi[i].x = corners[i].x;
            roi[i].y = corners[i].y;
        }
        order_quad(roi);
        out->success = 1;
    } else {
        int mx = (int)(w * 0.25f), my = (int)(h * 0.15f);
        roi[0] = {(float)mx,      (float)my};
        roi[1] = {(float)(w-mx),  (float)my};
        roi[2] = {(float)(w-mx),  (float)(h-my)};
        roi[3] = {(float)mx,      (float)(h-my)};
        confidence = 0.3f;
    }

    memcpy(out->roi_polygon, roi, sizeof(roi));
    out->line             = midpoint_counting_line(roi);
    out->inside_direction = infer_inside_direction(roi, w, h);
    out->confidence       = confidence;

    /* Annotate best frame */
    int bi = pick_best_frame(bgr_frames, widths, heights, n_frames);
    cv::Mat annotated = decode_frame(bgr_frames[bi], widths[bi], heights[bi]);
    if (annotated.empty()) annotated = cv::Mat::zeros(h, w, CV_8UC3);

    cv::Point poly[4];
    for (int i = 0; i < 4; i++)
        poly[i] = {(int)roi[i].x, (int)roi[i].y};
    const cv::Point *pp = poly; int nc = 4;
    cv::polylines(annotated, &pp, &nc, 1, true, {128,0,128}, 2);
    cv::line(annotated,
             {(int)out->line.x1, (int)out->line.y1},
             {(int)out->line.x2, (int)out->line.y2},
             {0,255,255}, 2);
    int mx2 = (int)((out->line.x1 + out->line.x2) / 2);
    int my2 = (int)out->line.y1;
    int ddx = 0, ddy = (out->inside_direction == DIR_UP) ? -30 : 30;
    if (out->inside_direction == DIR_LEFT)  { ddx = -30; ddy = 0; }
    if (out->inside_direction == DIR_RIGHT) { ddx =  30; ddy = 0; }
    cv::arrowedLine(annotated, {mx2, my2}, {mx2+ddx, my2+ddy},
                    {0,200,0}, 2, cv::LINE_8, 0, 0.4);

    std::vector<uchar> buf;
    cv::imencode(".jpg", annotated, buf);
    out->annotated_jpeg = (unsigned char*)malloc(buf.size());
    memcpy(out->annotated_jpeg, buf.data(), buf.size());
    out->annotated_len  = buf.size();
    return 0;
}
