#include "quality.h"
#include <opencv2/imgproc.hpp>
#include <opencv2/imgcodecs.hpp>
#include <cstring>

/* Decode a frame: h==0 means JPEG-encoded with byte length w. */
static cv::Mat qa_decode(unsigned char *data, int w, int h) {
    if (h == 0) {
        std::vector<uchar> buf(data, data + w);
        return cv::imdecode(buf, cv::IMREAD_COLOR);
    }
    return cv::Mat(h, w, CV_8UC3, data).clone();
}

int quality_assess(unsigned char **bgr_frames,
                   int *widths, int *heights,
                   int n_frames, QualityResult *out)
{
    memset(out, 0, sizeof(*out));
    int valid = 0;

    /* Lighting: LAB L-channel mean 60-230 */
    double lab_sum = 0;
    for (int i = 0; i < n_frames; i++) {
        cv::Mat frame = qa_decode(bgr_frames[i], widths[i], heights[i]);
        if (frame.empty()) continue;
        cv::Mat lab;
        cv::cvtColor(frame, lab, cv::COLOR_BGR2Lab);
        std::vector<cv::Mat> ch;
        cv::split(lab, ch);
        lab_sum += cv::mean(ch[0])[0];
        valid++;
    }
    double avg_l = valid ? lab_sum / valid : 128;
    out->lighting_acceptable = (avg_l >= 60 && avg_l <= 230) ? 1 : 0;

    /* Door visibility: edges > 0.3% of frame */
    int vis_ok = 0, vis_total = 0;
    for (int i = 0; i < n_frames; i++) {
        cv::Mat frame = qa_decode(bgr_frames[i], widths[i], heights[i]);
        if (frame.empty()) continue;
        vis_total++;
        cv::Mat gray, edges;
        cv::cvtColor(frame, gray, cv::COLOR_BGR2GRAY);
        cv::Canny(gray, edges, 50, 150);
        double frame_area = (double)(frame.cols * frame.rows);
        if (cv::countNonZero(edges) > frame_area * 0.003) vis_ok++;
    }
    out->door_fully_visible = (vis_total > 0 && vis_ok > vis_total / 2) ? 1 : 0;

    /* Crowding: stub = "low" (YOLO not called here) */
    strncpy(out->crowding_risk, "low", 7);

    /* Camera adjustment: Otsu threshold largest contour */
    double ratio_sum = 0; int ratio_cnt = 0;
    for (int i = 0; i < n_frames; i++) {
        cv::Mat frame = qa_decode(bgr_frames[i], widths[i], heights[i]);
        if (frame.empty()) continue;
        cv::Mat gray, thresh;
        cv::cvtColor(frame, gray, cv::COLOR_BGR2GRAY);
        cv::threshold(gray, thresh, 0, 255,
                      cv::THRESH_BINARY | cv::THRESH_OTSU);
        std::vector<std::vector<cv::Point>> cnts;
        cv::findContours(thresh, cnts, cv::RETR_EXTERNAL,
                         cv::CHAIN_APPROX_SIMPLE);
        if (cnts.empty()) continue;
        double mx = 0;
        for (auto &c : cnts) { double a = cv::contourArea(c); if (a > mx) mx = a; }
        ratio_sum += mx / (double)(frame.cols * frame.rows);
        ratio_cnt++;
    }
    double avg_ratio = ratio_cnt ? ratio_sum / ratio_cnt : 0.4;
    if      (avg_ratio < 0.15) strncpy(out->camera_adjustment, "closer",  8);
    else if (avg_ratio > 0.65) strncpy(out->camera_adjustment, "farther", 8);
    else                       strncpy(out->camera_adjustment, "keep",    8);
    return 0;
}
