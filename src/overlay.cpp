#include "overlay.h"
#include <opencv2/imgproc.hpp>
#include <opencv2/imgcodecs.hpp>
#include <cstdio>
#include <cstring>
#include <algorithm>

void overlay_draw(unsigned char *bgr, int w, int h,
                              Point2f roi[4], CountingLine line,
                              Direction dir, Counter *cnt,
                              Track *tracks, int n_tracks, float fps)
{
    cv::Mat frame(h, w, CV_8UC3, bgr);
    cv::Scalar purple(128,0,128), yellow(0,255,255);
    cv::Scalar green(0,200,0), white(255,255,255);
    cv::Scalar black(0,0,0), red(100,100,255);

    /* ROI polygon */
    cv::Point poly[4];
    for (int i = 0; i < 4; i++)
        poly[i] = {(int)roi[i].x, (int)roi[i].y};
    const cv::Point *pp = poly; int nc = 4;
    cv::polylines(frame, &pp, &nc, 1, true, purple, 2, cv::LINE_AA);

    /* "HUMAN DOOR" label — black background for readability on any bg */
    int min_x = poly[0].x, min_y = poly[0].y;
    for (int i = 1; i < 4; i++) {
        if (poly[i].x < min_x) min_x = poly[i].x;
        if (poly[i].y < min_y) min_y = poly[i].y;
    }
    {
        int label_y = std::max(min_y - 8, 20);
        int bl = 0;
        cv::Size ts = cv::getTextSize("HUMAN DOOR",
                          cv::FONT_HERSHEY_SIMPLEX, 0.6, 2, &bl);
        cv::rectangle(frame,
            cv::Point(min_x - 2,            label_y - ts.height - 4),
            cv::Point(min_x + ts.width + 2, label_y + 4),
            black, cv::FILLED);
        cv::putText(frame, "HUMAN DOOR", cv::Point(min_x, label_y),
                    cv::FONT_HERSHEY_SIMPLEX, 0.6, purple, 2);
    }

    /* Counting line + "COUNT LINE" label */
    cv::line(frame, {(int)line.x1,(int)line.y1},
                    {(int)line.x2,(int)line.y2}, yellow, 3);
    int mx = (int)((line.x1 + line.x2) / 2);
    int my = (int)line.y1;
    cv::putText(frame, "COUNT LINE",
                cv::Point(mx - 45, my - 8),
                cv::FONT_HERSHEY_SIMPLEX, 0.45, yellow, 1);

    /* Direction arrow */
    int dx = 0, dy = 0;
    switch (dir) {
        case DIR_UP:    dy = -25; break;
        case DIR_DOWN:  dy =  25; break;
        case DIR_LEFT:  dx = -25; break;
        case DIR_RIGHT: dx =  25; break;
    }
    cv::arrowedLine(frame, {mx,my}, {mx+dx,my+dy},
                    green, 2, cv::LINE_8, 0, 0.4);

    /* IN/OUT labels */
    const char *in_lbl, *out_lbl;
    switch (dir) {
        case DIR_UP:    in_lbl="^ IN";  out_lbl="v OUT"; break;
        case DIR_DOWN:  in_lbl="v IN";  out_lbl="^ OUT"; break;
        case DIR_LEFT:  in_lbl="< IN";  out_lbl="> OUT"; break;
        default:        in_lbl="> IN";  out_lbl="< OUT"; break;
    }
    int off = (dir == DIR_DOWN || dir == DIR_UP) ? 20 : 0;
    cv::putText(frame, in_lbl,  {mx+12, my + off},
                cv::FONT_HERSHEY_SIMPLEX, 0.45, green, 1);
    cv::putText(frame, out_lbl, {mx+12, my - off},
                cv::FONT_HERSHEY_SIMPLEX, 0.45, red, 1);

    /* Track bounding boxes */
    for (int i = 0; i < n_tracks; i++) {
        if (!tracks[i].active) continue;
        cv::rectangle(frame,
            {(int)tracks[i].bbox.x1, (int)tracks[i].bbox.y1},
            {(int)tracks[i].bbox.x2, (int)tracks[i].bbox.y2},
            green, 2);
        char lbl[16]; snprintf(lbl, 16, "ID:%d", tracks[i].id);
        cv::putText(frame, lbl,
            {(int)tracks[i].bbox.x1, (int)tracks[i].bbox.y1 - 5},
            cv::FONT_HERSHEY_SIMPLEX, 0.5, green, 1);
    }

    /* FPS + occupancy HUD */
    char buf[80];
    snprintf(buf, 80, "%.1f fps  IN:%d OUT:%d OCC:%d",
             fps, cnt->total_in, cnt->total_out, cnt->occupancy);
    cv::putText(frame, buf, {11,26},
                cv::FONT_HERSHEY_SIMPLEX, 0.6, black, 3);
    cv::putText(frame, buf, {10,25},
                cv::FONT_HERSHEY_SIMPLEX, 0.6, white, 2);
}

int jpeg_encode_bgr(unsigned char *bgr, int w, int h,
                                uint8_t *out, size_t max_out) {
    cv::Mat frame(h, w, CV_8UC3, bgr);
    std::vector<int> params = {cv::IMWRITE_JPEG_QUALITY, 70};
    std::vector<uchar> buf;
    if (!cv::imencode(".jpg", frame, buf, params)) return 0;
    size_t len = buf.size() < max_out ? buf.size() : max_out;
    memcpy(out, buf.data(), len);
    return (int)len;
}
