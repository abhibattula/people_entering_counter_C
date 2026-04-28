#pragma once
#include <stddef.h>

typedef struct Camera Camera;

Camera *camera_open(int index, int width, int height);
int     camera_read(Camera *cam, unsigned char **bgr_data,
                    int *width, int *height);
void    camera_close(Camera *cam);
