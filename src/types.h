#pragma once
#include <stdint.h>
#include <stddef.h>
#include <time.h>
#include <pthread.h>

typedef struct { float x, y; } Point2f;
typedef struct { float x1, y1, x2, y2; } CountingLine;
typedef enum { DIR_UP, DIR_DOWN, DIR_LEFT, DIR_RIGHT } Direction;

typedef struct {
    float x1, y1, x2, y2;
    float confidence;
    int   class_id;
} BBox;
#define MAX_DETECTIONS 64
