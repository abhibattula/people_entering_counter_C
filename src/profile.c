/* Must appear before any stdlib.h include to expose rand_s on Windows */
#ifdef _WIN32
#define _CRT_RAND_S
#endif

#include "profile.h"
#include <cJSON.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

void uuid4_gen(char out[37]) {
    unsigned char b[16];
#ifdef _WIN32
    unsigned int r;
    for (int i = 0; i < 4; i++) {
        rand_s(&r);
        b[i*4+0] = (unsigned char)(r);
        b[i*4+1] = (unsigned char)(r >> 8);
        b[i*4+2] = (unsigned char)(r >> 16);
        b[i*4+3] = (unsigned char)(r >> 24);
    }
#else
    FILE *f = fopen("/dev/urandom", "rb");
    if (f) { fread(b, 1, 16, f); fclose(f); }
    else   { srand((unsigned)time(NULL)); for (int i=0;i<16;i++) b[i]=(unsigned char)rand(); }
#endif
    b[6] = (b[6] & 0x0f) | 0x40;
    b[8] = (b[8] & 0x3f) | 0x80;
    snprintf(out, 37,
        "%02x%02x%02x%02x-%02x%02x-%02x%02x-%02x%02x-"
        "%02x%02x%02x%02x%02x%02x",
        b[0],b[1],b[2],b[3],b[4],b[5],b[6],b[7],
        b[8],b[9],b[10],b[11],b[12],b[13],b[14],b[15]);
}

static const char *dir_str(Direction d) {
    switch (d) {
        case DIR_UP:    return "up";
        case DIR_DOWN:  return "down";
        case DIR_LEFT:  return "left";
        case DIR_RIGHT: return "right";
    }
    return "down";
}

static Direction dir_from_str(const char *s) {
    if (!s) return DIR_DOWN;
    if (strcmp(s, "up")    == 0) return DIR_UP;
    if (strcmp(s, "left")  == 0) return DIR_LEFT;
    if (strcmp(s, "right") == 0) return DIR_RIGHT;
    return DIR_DOWN;
}

int profile_from_json(cJSON *j, Profile *out) {
    cJSON *jid   = cJSON_GetObjectItem(j, "id");
    cJSON *jname = cJSON_GetObjectItem(j, "name");
    if (!jid || !jname) return -1;

    strncpy(out->id,   jid->valuestring,   36);   out->id[36]   = 0;
    strncpy(out->name, jname->valuestring, 100);  out->name[100] = 0;

    cJSON *cat = cJSON_GetObjectItem(j, "created_at");
    if (cat && cat->valuestring)
        strncpy(out->created_at, cat->valuestring, 31);
    else
        out->created_at[0] = 0;
    out->created_at[31] = 0;

    cJSON *ci = cJSON_GetObjectItem(j, "camera_index");
    out->camera_index = ci ? ci->valueint : 0;

    cJSON *dr = cJSON_GetObjectItem(j, "door_randomly_opens");
    out->door_randomly_opens = (dr && cJSON_IsTrue(dr)) ? 1 : 0;

    cJSON *fw = cJSON_GetObjectItem(j, "frame_width");
    cJSON *fh = cJSON_GetObjectItem(j, "frame_height");
    out->frame_width  = fw ? fw->valueint : 640;
    out->frame_height = fh ? fh->valueint : 480;

    cJSON *idir = cJSON_GetObjectItem(j, "inside_direction");
    out->inside_direction = idir ? dir_from_str(idir->valuestring) : DIR_DOWN;

    cJSON *roi = cJSON_GetObjectItem(j, "roi_polygon");
    if (roi && cJSON_GetArraySize(roi) == 4) {
        for (int i = 0; i < 4; i++) {
            cJSON *pt = cJSON_GetArrayItem(roi, i);
            out->roi_polygon[i].x = (float)cJSON_GetArrayItem(pt, 0)->valuedouble;
            out->roi_polygon[i].y = (float)cJSON_GetArrayItem(pt, 1)->valuedouble;
        }
    }

    cJSON *ln = cJSON_GetObjectItem(j, "counting_line");
    if (ln) {
        cJSON *x1 = cJSON_GetObjectItem(ln, "x1");
        cJSON *y1 = cJSON_GetObjectItem(ln, "y1");
        cJSON *x2 = cJSON_GetObjectItem(ln, "x2");
        cJSON *y2 = cJSON_GetObjectItem(ln, "y2");
        out->line.x1 = x1 ? (float)x1->valuedouble : 0;
        out->line.y1 = y1 ? (float)y1->valuedouble : 0;
        out->line.x2 = x2 ? (float)x2->valuedouble : 0;
        out->line.y2 = y2 ? (float)y2->valuedouble : 0;
    }

    return 0;
}

int profile_load(const char *path, Profile *out) {
    FILE *f = fopen(path, "rb");
    if (!f) return -1;
    fseek(f, 0, SEEK_END); long sz = ftell(f); rewind(f);
    char *buf = malloc((size_t)sz + 1);
    fread(buf, 1, (size_t)sz, f); fclose(f); buf[sz] = 0;

    cJSON *j = cJSON_Parse(buf); free(buf);
    if (!j) return -1;

    int ret = profile_from_json(j, out);
    cJSON_Delete(j);
    return ret;
}

int profile_save(const Profile *p, const char *dir) {
    cJSON *j = cJSON_CreateObject();
    cJSON_AddStringToObject(j, "id",   p->id);
    cJSON_AddStringToObject(j, "name", p->name);

    /* Use stored created_at or generate a fresh timestamp */
    char ts[32];
    if (p->created_at[0] != '\0') {
        strncpy(ts, p->created_at, 31); ts[31] = 0;
    } else {
        time_t now = time(NULL);
        struct tm *tm = gmtime(&now);
        strftime(ts, sizeof(ts), "%Y-%m-%dT%H:%M:%SZ", tm);
    }
    cJSON_AddStringToObject(j, "created_at", ts);

    cJSON_AddNumberToObject(j, "camera_index", p->camera_index);
    cJSON_AddBoolToObject(j,   "door_randomly_opens", p->door_randomly_opens);
    cJSON_AddNumberToObject(j, "frame_width",  p->frame_width);
    cJSON_AddNumberToObject(j, "frame_height", p->frame_height);
    cJSON_AddStringToObject(j, "inside_direction", dir_str(p->inside_direction));

    cJSON *roi = cJSON_AddArrayToObject(j, "roi_polygon");
    for (int i = 0; i < 4; i++) {
        cJSON *pt = cJSON_CreateArray();
        cJSON_AddItemToArray(pt, cJSON_CreateNumber(p->roi_polygon[i].x));
        cJSON_AddItemToArray(pt, cJSON_CreateNumber(p->roi_polygon[i].y));
        cJSON_AddItemToArray(roi, pt);
    }

    cJSON *ln = cJSON_AddObjectToObject(j, "counting_line");
    cJSON_AddNumberToObject(ln, "x1", p->line.x1);
    cJSON_AddNumberToObject(ln, "y1", p->line.y1);
    cJSON_AddNumberToObject(ln, "x2", p->line.x2);
    cJSON_AddNumberToObject(ln, "y2", p->line.y2);

    char path[512];
    snprintf(path, sizeof(path), "%s/%s.json", dir, p->id);
    char *str = cJSON_Print(j); cJSON_Delete(j);
    FILE *f = fopen(path, "w");
    if (!f) { free(str); return -1; }
    fputs(str, f); fclose(f); free(str);
    return 0;
}

int profile_delete(const char *id, const char *dir) {
    char path[512];
    snprintf(path, sizeof(path), "%s/%s.json", dir, id);
    return remove(path);
}

void profile_flip_direction(Profile *p) {
    switch (p->inside_direction) {
        case DIR_UP:    p->inside_direction = DIR_DOWN;  break;
        case DIR_DOWN:  p->inside_direction = DIR_UP;    break;
        case DIR_LEFT:  p->inside_direction = DIR_RIGHT; break;
        case DIR_RIGHT: p->inside_direction = DIR_LEFT;  break;
    }
}
