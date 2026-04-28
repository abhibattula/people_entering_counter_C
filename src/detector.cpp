#include "detector.h"
#include <opencv2/dnn.hpp>
#include <opencv2/imgproc.hpp>
#include <cstring>
#include <cstdio>
#include <algorithm>

static const float CONF_THRESH = 0.45f;
static const float NMS_THRESH  = 0.45f;
static const int   INPUT_SIZE  = 640;
static int _loaded = 0;

struct Detector { cv::dnn::Net net; };

Detector *detector_init(const char *onnx_path) {
    Detector *d = new Detector();
    d->net = cv::dnn::readNetFromONNX(onnx_path);
    if (d->net.empty()) {
        fprintf(stderr, "detector_init: cannot load %s\n", onnx_path);
        delete d; return nullptr;
    }
    _loaded = 1;
    return d;
}

int detector_run(Detector *d,
                 unsigned char *bgr, int w, int h,
                 BBox dets[MAX_DETECTIONS]) {
    cv::Mat frame(h, w, CV_8UC3, bgr);
    cv::Mat blob;
    cv::dnn::blobFromImage(frame, blob, 1.0/255.0,
        cv::Size(INPUT_SIZE, INPUT_SIZE),
        cv::Scalar(), true /*swapRB*/, false);
    d->net.setInput(blob);

    std::vector<cv::Mat> outs;
    d->net.forward(outs, d->net.getUnconnectedOutLayersNames());

    /* YOLOv8 output: [1, 84, 8400] -> transpose to [8400, 84] */
    cv::Mat out = outs[0].reshape(1, outs[0].size[1]);
    cv::transpose(out, out);

    float sx = (float)w / INPUT_SIZE;
    float sy = (float)h / INPUT_SIZE;

    std::vector<cv::Rect2d> boxes;
    std::vector<float>      scores;

    for (int i = 0; i < out.rows; i++) {
        float *row = out.ptr<float>(i);
        /* columns 4..83 are class scores; col 4 = person (class 0) */
        int   max_cls = 0;
        float max_scr = row[4];
        for (int c = 1; c < 80; c++) {
            if (row[4+c] > max_scr) { max_scr = row[4+c]; max_cls = c; }
        }
        if (max_cls != 0 || max_scr < CONF_THRESH) continue;

        double cx = row[0]*sx, cy = row[1]*sy;
        double bw = row[2]*sx, bh = row[3]*sy;
        boxes.push_back({cx - bw/2, cy - bh/2, bw, bh});
        scores.push_back(max_scr);
    }

    std::vector<int> idx;
    cv::dnn::NMSBoxes(boxes, scores, CONF_THRESH, NMS_THRESH, idx);

    int n = 0;
    for (int i : idx) {
        if (n >= MAX_DETECTIONS) break;
        dets[n].x1 = (float)boxes[i].x;
        dets[n].y1 = (float)boxes[i].y;
        dets[n].x2 = (float)(boxes[i].x + boxes[i].width);
        dets[n].y2 = (float)(boxes[i].y + boxes[i].height);
        dets[n].confidence = scores[i];
        dets[n].class_id   = 0;
        n++;
    }
    return n;
}

void detector_free(Detector *d) { delete d; _loaded = 0; }
int  detector_is_loaded(void)   { return _loaded; }
