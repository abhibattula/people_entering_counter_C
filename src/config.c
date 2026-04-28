#include "config.h"
#include <stdlib.h>
#include <stdio.h>

int         CFG_PORT         = 8000;
int         CFG_CAMERA_INDEX = 0;
const char *CFG_MODEL_PATH   = "models/yolov8n.onnx";
const char *CFG_DB_PATH      = "data/counts.db";
const char *CFG_WEB_DIR      = "web";
const char *CFG_PROFILES_DIR = "profiles";

void config_load(void) {
    const char *v;
    if ((v = getenv("PORT")))         CFG_PORT         = atoi(v);
    if ((v = getenv("CAMERA_INDEX"))) CFG_CAMERA_INDEX = atoi(v);
    if ((v = getenv("MODEL_PATH")))   CFG_MODEL_PATH   = v;
    if ((v = getenv("DB_PATH")))      CFG_DB_PATH      = v;
    if ((v = getenv("WEB_DIR")))      CFG_WEB_DIR      = v;
    if ((v = getenv("PROFILES_DIR"))) CFG_PROFILES_DIR = v;
}
