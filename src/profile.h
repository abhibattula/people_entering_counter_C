#pragma once
#include "types.h"

typedef struct {
    char         id[37];
    char         name[101];
    int          camera_index;
    Point2f      roi_polygon[4];
    CountingLine line;
    Direction    inside_direction;
    int          door_randomly_opens;
    int          frame_width, frame_height;
} Profile;

int  profile_load(const char *path, Profile *out);
int  profile_save(const Profile *p, const char *dir);
int  profile_delete(const char *id, const char *dir);
void profile_flip_direction(Profile *p);
void uuid4_gen(char out[37]);
