#include "camera.h"
#include <opencv2/videoio.hpp>
#include <cstdlib>

struct Camera {
    cv::VideoCapture cap;
    cv::Mat          frame;
};

Camera *camera_open(int index, int width, int height) {
    Camera *c = new Camera();
#ifdef _WIN32
    c->cap.open(index, cv::CAP_DSHOW);
#elif defined(__linux__)
    c->cap.open(index, cv::CAP_V4L2);
#else
    c->cap.open(index, cv::CAP_ANY);
#endif
    if (!c->cap.isOpened()) { delete c; return nullptr; }
    c->cap.set(cv::CAP_PROP_FRAME_WIDTH,  width);
    c->cap.set(cv::CAP_PROP_FRAME_HEIGHT, height);
    return c;
}

int camera_read(Camera *cam, unsigned char **bgr_data,
                int *width, int *height) {
    if (!cam->cap.read(cam->frame)) return 0;
    *bgr_data = cam->frame.data;
    *width    = cam->frame.cols;
    *height   = cam->frame.rows;
    return 1;
}

void camera_close(Camera *cam) {
    if (cam) { cam->cap.release(); delete cam; }
}
