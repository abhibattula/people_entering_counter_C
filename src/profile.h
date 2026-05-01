#pragma once
#include "types.h"
#include <cJSON.h>

typedef struct {
    char         id[37];
    char         name[101];
    char         created_at[32];   /* ISO-8601 UTC, e.g. "2026-04-29T12:00:00Z" */
    int          camera_index;
    Point2f      roi_polygon[4];
    CountingLine line;
    Direction    inside_direction;
    int          door_randomly_opens;
    int          frame_width, frame_height;
} Profile;

int  profile_from_json(cJSON *j, Profile *out);
int  profile_load(const char *path, Profile *out);
int  profile_save(const Profile *p, const char *dir);
int  profile_delete(const char *id, const char *dir);
void profile_flip_direction(Profile *p);
void uuid4_gen(char out[37]);
