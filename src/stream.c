#include "stream.h"
#include "config.h"
#include "profile.h"
#include "db.h"
#include "calibration.h"
#include "quality.h"
#include "detector.h"
#include "mongoose.h"
#include <cJSON.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <dirent.h>
#include <time.h>

/* ── Globals set by stream_set_globals() ─────────────────────────── */
static SharedState *g_state = NULL;
static sqlite3     *g_db    = NULL;
char g_active_session_id[37] = {0};
char g_active_profile_id[37] = {0};

/* ── memmem fallback (not available on MinGW) ────────────────────── */
static void *local_memmem(const void *haystack, size_t hlen,
                           const void *needle,   size_t nlen) {
    if (nlen == 0) return (void *)haystack;
    if (hlen < nlen) return NULL;
    const char *h = (const char *)haystack;
    const char *n = (const char *)needle;
    for (size_t i = 0; i <= hlen - nlen; i++) {
        if (memcmp(h + i, n, nlen) == 0)
            return (void *)(h + i);
    }
    return NULL;
}

/* ── SharedState helpers ─────────────────────────────────────────── */
void shared_state_init(SharedState *s) {
    memset(s, 0, sizeof(*s));
    pthread_mutex_init(&s->frame_lock, NULL);
    pthread_mutex_init(&s->bgr_lock,   NULL);
    pthread_mutex_init(&s->ovl_lock,   NULL);
    s->latest_bgr = NULL;
    s->ovl_len    = 0;
    event_ring_init(&s->events);
}

void shared_state_write_frame(SharedState *s,
                               const uint8_t *jpeg, size_t len) {
    if (len > MAX_JPEG_BYTES) len = MAX_JPEG_BYTES;
    pthread_mutex_lock(&s->frame_lock);
    memcpy(s->frame, jpeg, len);
    s->frame_len = len;
    pthread_mutex_unlock(&s->frame_lock);
}

void stream_set_globals(SharedState *state, sqlite3 *db) {
    g_state = state;
    g_db    = db;
}

/* ── Multipart frame extractor ───────────────────────────────────── */
static int parse_multipart_frames(const char *body, size_t body_len,
                                   const char *boundary,
                                   unsigned char ***frames_out,
                                   int **widths_out, int **heights_out)
{
    char delim[128];
    snprintf(delim, sizeof(delim), "--%s", boundary);
    size_t dlen = strlen(delim);
    int cap = 16, count = 0;
    unsigned char **frames = malloc((size_t)cap * sizeof(void*));
    int *ws = malloc((size_t)cap * sizeof(int));
    int *hs = malloc((size_t)cap * sizeof(int));
    const char *p = body, *end = body + body_len;

    while (p < end) {
        const char *found = (const char*)local_memmem(p, (size_t)(end-p), delim, dlen);
        if (!found) break;
        p = found + dlen;
        const char *hdr_end = (const char*)local_memmem(p, (size_t)(end-p), "\r\n\r\n", 4);
        if (!hdr_end) break;
        /* Skip text fields (no filename= means it's not a file upload, e.g. mode) */
        size_t hdr_len = (size_t)(hdr_end - p);
        if (!local_memmem(p, hdr_len, "filename=", 9)) { p = hdr_end + 4; continue; }
        const char *data = hdr_end + 4;
        const char *next = (const char*)local_memmem(data, (size_t)(end-data), delim, dlen);
        if (!next) next = end;
        size_t dlen2 = (size_t)(next - data);
        if (dlen2 >= 2 && data[dlen2-2]=='\r' && data[dlen2-1]=='\n') dlen2 -= 2;
        if (dlen2 == 0) { p = next; continue; }
        if (count >= cap) {
            cap *= 2;
            frames = realloc(frames, (size_t)cap * sizeof(void*));
            ws     = realloc(ws,     (size_t)cap * sizeof(int));
            hs     = realloc(hs,     (size_t)cap * sizeof(int));
        }
        frames[count] = malloc(dlen2);
        memcpy(frames[count], data, dlen2);
        /* ws = JPEG byte length; hs = 0 signals "JPEG-encoded, use imdecode" */
        ws[count] = (int)dlen2;
        hs[count] = 0;
        count++; p = next;
    }
    *frames_out = frames; *widths_out = ws; *heights_out = hs;
    return count;
}

/* ── JSON / error helpers ────────────────────────────────────────── */
static void send_json(struct mg_connection *c, int status, const char *s) {
    mg_http_reply(c, status, "Content-Type: application/json\r\n", "%s\n", s);
}
static void send_error(struct mg_connection *c, int code, const char *msg) {
    char buf[256];
    snprintf(buf, sizeof(buf), "{\"detail\":\"%s\"}", msg);
    send_json(c, code, buf);
}

/* ── MJPEG push ──────────────────────────────────────────────────── */
static void push_mjpeg_frame(struct mg_connection *c) {
    if (!g_state || g_state->frame_len == 0) return;
    uint8_t tmp[MAX_JPEG_BYTES]; size_t len;
    pthread_mutex_lock(&g_state->frame_lock);
    memcpy(tmp, g_state->frame, g_state->frame_len);
    len = g_state->frame_len;
    pthread_mutex_unlock(&g_state->frame_lock);
    mg_printf(c, "--frame\r\nContent-Type: image/jpeg\r\n"
                 "Content-Length: %zu\r\n\r\n", len);
    mg_send(c, tmp, len);
    mg_printf(c, "\r\n");
}

/* ── WebSocket event drain ───────────────────────────────────────── */
static void drain_ws_events(struct mg_connection *c) {
    if (!g_state) return;
    Event e;
    while (event_ring_pop(&g_state->events, &e)) {
        char ts[32]; struct tm *tm = gmtime(&e.timestamp);
        strftime(ts, sizeof(ts), "%Y-%m-%dT%H:%M:%SZ", tm);
        char json[256];
        snprintf(json, sizeof(json),
            "{\"direction\":\"%s\",\"occupancy\":%d,\"timestamp\":\"%s\"}",
            e.direction == CROSS_IN ? "in" : "out", e.occupancy, ts);
        mg_ws_send(c, json, strlen(json), WEBSOCKET_OP_TEXT);
    }
}

/* ── Profile API ─────────────────────────────────────────────────── */
static void handle_profiles(struct mg_connection *c,
                              struct mg_http_message *hm) {
    /* GET /api/profiles */
    if (mg_match(hm->method, mg_str("GET"), NULL) &&
        mg_match(hm->uri,    mg_str("/api/profiles"), NULL)) {
        cJSON *arr = cJSON_CreateArray();
        DIR *d = opendir(CFG_PROFILES_DIR);
        if (d) {
            struct dirent *de;
            while ((de = readdir(d))) {
                if (!strstr(de->d_name, ".json")) continue;
                char path[512];
                snprintf(path, sizeof(path), "%s/%s", CFG_PROFILES_DIR, de->d_name);
                Profile p;
                if (profile_load(path, &p) == 0) {
                    cJSON *o = cJSON_CreateObject();
                    cJSON_AddStringToObject(o, "id",   p.id);
                    cJSON_AddStringToObject(o, "name", p.name);
                    cJSON_AddStringToObject(o, "created_at", p.created_at);
                    /* Aggregate session stats from DB */
                    int sc = 0, ti = 0, to = 0;
                    if (g_db) {
                        sqlite3_stmt *st2;
                        sqlite3_prepare_v2(g_db,
                            "SELECT COUNT(DISTINCT s.id),"
                            " COALESCE(SUM(CASE WHEN e.direction='in'  THEN 1 ELSE 0 END),0),"
                            " COALESCE(SUM(CASE WHEN e.direction='out' THEN 1 ELSE 0 END),0)"
                            " FROM sessions s LEFT JOIN events e ON e.session_id=s.id"
                            " WHERE s.profile_id=?", -1, &st2, NULL);
                        sqlite3_bind_text(st2, 1, p.id, -1, SQLITE_STATIC);
                        if (sqlite3_step(st2) == SQLITE_ROW) {
                            sc = sqlite3_column_int(st2, 0);
                            ti = sqlite3_column_int(st2, 1);
                            to = sqlite3_column_int(st2, 2);
                        }
                        sqlite3_finalize(st2);
                    }
                    cJSON_AddNumberToObject(o, "session_count", sc);
                    cJSON_AddNumberToObject(o, "total_in",      ti);
                    cJSON_AddNumberToObject(o, "total_out",     to);
                    cJSON_AddItemToArray(arr, o);
                }
            }
            closedir(d);
        }
        char *s = cJSON_PrintUnformatted(arr); cJSON_Delete(arr);
        send_json(c, 200, s); free(s); return;
    }

    /* POST /api/profiles/import — multipart JSON file */
    if (mg_match(hm->method, mg_str("POST"), NULL) &&
        mg_match(hm->uri,    mg_str("/api/profiles/import"), NULL)) {
        struct mg_str *icth = mg_http_get_header(hm, "Content-Type");
        if (!icth) { send_error(c, 400, "Missing Content-Type"); return; }
        char ict[256] = {0};
        snprintf(ict, sizeof(ict), "%.*s", (int)icth->len, icth->buf);
        char *ibp = strstr(ict, "boundary=");
        if (!ibp) { send_error(c, 400, "No boundary"); return; }
        unsigned char **iframes = NULL; int *iws = NULL, *ihs = NULL;
        int ni = parse_multipart_frames(hm->body.buf, hm->body.len,
                                         ibp + 9, &iframes, &iws, &ihs);
        if (ni == 0) { send_error(c, 400, "No file"); return; }
        /* First part is the JSON file — null-terminate and parse */
        char *jstr = malloc((size_t)iws[0] + 1);
        memcpy(jstr, iframes[0], (size_t)iws[0]);
        jstr[iws[0]] = 0;
        for (int i2 = 0; i2 < ni; i2++) free(iframes[i2]);
        free(iframes); free(iws); free(ihs);
        cJSON *ij = cJSON_Parse(jstr); free(jstr);
        if (!ij) { send_error(c, 422, "Invalid JSON"); return; }
        Profile ip = {0};
        if (profile_from_json(ij, &ip) != 0) {
            cJSON_Delete(ij); send_error(c, 422, "Missing id/name"); return;
        }
        cJSON_Delete(ij);
        if (profile_save(&ip, CFG_PROFILES_DIR) != 0)
            { send_error(c, 500, "Save failed"); return; }
        char iresp[80]; snprintf(iresp, sizeof(iresp), "{\"id\":\"%s\"}", ip.id);
        send_json(c, 201, iresp); return;
    }

    /* POST /api/profiles */
    if (mg_match(hm->method, mg_str("POST"), NULL) &&
        mg_match(hm->uri,    mg_str("/api/profiles"), NULL)) {
        cJSON *b = cJSON_ParseWithLength(hm->body.buf, hm->body.len);
        if (!b) { send_error(c, 422, "Invalid JSON"); return; }
        Profile p = {0};
        uuid4_gen(p.id);
        cJSON *jname = cJSON_GetObjectItem(b, "name");
        if (!jname) { cJSON_Delete(b); send_error(c,422,"Missing name"); return; }
        strncpy(p.name, jname->valuestring, 100);
        cJSON *ci = cJSON_GetObjectItem(b, "camera_index");
        p.camera_index = ci ? ci->valueint : 0;
        cJSON *fw = cJSON_GetObjectItem(b, "frame_width");
        cJSON *fh = cJSON_GetObjectItem(b, "frame_height");
        p.frame_width  = fw ? fw->valueint : 640;
        p.frame_height = fh ? fh->valueint : 480;
        cJSON *dr = cJSON_GetObjectItem(b, "door_randomly_opens");
        p.door_randomly_opens = (dr && cJSON_IsTrue(dr)) ? 1 : 0;
        cJSON *idir = cJSON_GetObjectItem(b, "inside_direction");
        const char *ds = idir ? idir->valuestring : "down";
        if      (!strcmp(ds,"up"))    p.inside_direction = DIR_UP;
        else if (!strcmp(ds,"left"))  p.inside_direction = DIR_LEFT;
        else if (!strcmp(ds,"right")) p.inside_direction = DIR_RIGHT;
        else                           p.inside_direction = DIR_DOWN;
        cJSON *roi = cJSON_GetObjectItem(b, "roi_polygon");
        if (roi && cJSON_GetArraySize(roi) == 4) {
            for (int i = 0; i < 4; i++) {
                cJSON *pt = cJSON_GetArrayItem(roi, i);
                p.roi_polygon[i].x = (float)cJSON_GetArrayItem(pt,0)->valuedouble;
                p.roi_polygon[i].y = (float)cJSON_GetArrayItem(pt,1)->valuedouble;
            }
        }
        cJSON *ln = cJSON_GetObjectItem(b, "counting_line");
        if (ln) {
            p.line.x1 = (float)cJSON_GetObjectItem(ln,"x1")->valuedouble;
            p.line.y1 = (float)cJSON_GetObjectItem(ln,"y1")->valuedouble;
            p.line.x2 = (float)cJSON_GetObjectItem(ln,"x2")->valuedouble;
            p.line.y2 = (float)cJSON_GetObjectItem(ln,"y2")->valuedouble;
        }
        cJSON_Delete(b);
        /* Stamp created_at on first save */
        {
            time_t now2 = time(NULL);
            struct tm *tm2 = gmtime(&now2);
            strftime(p.created_at, sizeof(p.created_at),
                     "%Y-%m-%dT%H:%M:%SZ", tm2);
        }
        profile_save(&p, CFG_PROFILES_DIR);
        char resp[80]; snprintf(resp, sizeof(resp), "{\"id\":\"%s\"}", p.id);
        send_json(c, 201, resp); return;
    }

    /* PATCH /api/profiles/:id/direction */
    if (mg_match(hm->method, mg_str("PATCH"), NULL)) {
        char pid[37] = {0};
        if (sscanf(hm->uri.buf, "/api/profiles/%36[^/]/direction", pid) == 1) {
            char path[512];
            snprintf(path, sizeof(path), "%s/%s.json", CFG_PROFILES_DIR, pid);
            Profile p;
            if (profile_load(path, &p) != 0) { send_error(c,404,"Not found"); return; }
            profile_flip_direction(&p);
            profile_save(&p, CFG_PROFILES_DIR);
            const char *dirs[] = {"up","down","left","right"};
            char resp[64];
            snprintf(resp, sizeof(resp), "{\"inside_direction\":\"%s\"}",
                     dirs[p.inside_direction]);
            send_json(c, 200, resp); return;
        }
    }

    /* DELETE /api/profiles/:id */
    if (mg_match(hm->method, mg_str("DELETE"), NULL)) {
        char pid[37] = {0};
        if (sscanf(hm->uri.buf, "/api/profiles/%36s", pid) == 1) {
            if (profile_delete(pid, CFG_PROFILES_DIR) == 0)
                mg_http_reply(c, 204, "", "");
            else
                send_error(c, 404, "Not found");
            return;
        }
    }

    /* GET /api/profiles/:id */
    if (mg_match(hm->method, mg_str("GET"), NULL)) {
        char pid[37] = {0};
        if (sscanf(hm->uri.buf, "/api/profiles/%36s", pid) == 1) {
            char path[512];
            snprintf(path, sizeof(path), "%s/%s.json", CFG_PROFILES_DIR, pid);
            Profile p;
            if (profile_load(path, &p) != 0) { send_error(c,404,"Not found"); return; }
            cJSON *j = cJSON_CreateObject();
            cJSON_AddStringToObject(j, "id",   p.id);
            cJSON_AddStringToObject(j, "name", p.name);
            cJSON_AddNumberToObject(j, "camera_index",  p.camera_index);
            cJSON_AddNumberToObject(j, "frame_width",   p.frame_width);
            cJSON_AddNumberToObject(j, "frame_height",  p.frame_height);
            const char *dirs[] = {"up","down","left","right"};
            cJSON_AddStringToObject(j, "inside_direction", dirs[p.inside_direction]);
            cJSON_AddBoolToObject(j, "door_randomly_opens", p.door_randomly_opens);
            cJSON *roi_arr = cJSON_AddArrayToObject(j, "roi_polygon");
            for (int i = 0; i < 4; i++) {
                cJSON *pt = cJSON_CreateArray();
                cJSON_AddItemToArray(pt, cJSON_CreateNumber(p.roi_polygon[i].x));
                cJSON_AddItemToArray(pt, cJSON_CreateNumber(p.roi_polygon[i].y));
                cJSON_AddItemToArray(roi_arr, pt);
            }
            cJSON *ln = cJSON_AddObjectToObject(j, "counting_line");
            cJSON_AddNumberToObject(ln, "x1", p.line.x1);
            cJSON_AddNumberToObject(ln, "y1", p.line.y1);
            cJSON_AddNumberToObject(ln, "x2", p.line.x2);
            cJSON_AddNumberToObject(ln, "y2", p.line.y2);
            char *s = cJSON_PrintUnformatted(j); cJSON_Delete(j);
            send_json(c, 200, s); free(s); return;
        }
    }
    send_error(c, 404, "Not found");
}

/* ── Session API ─────────────────────────────────────────────────── */
static void handle_sessions(struct mg_connection *c,
                              struct mg_http_message *hm) {
    /* POST /api/sessions/start */
    if (mg_match(hm->uri, mg_str("/api/sessions/start"), NULL) &&
        mg_match(hm->method, mg_str("POST"), NULL)) {
        cJSON *b = cJSON_ParseWithLength(hm->body.buf, hm->body.len);
        if (!b) { send_error(c, 422, "Invalid JSON"); return; }
        cJSON *pid_j = cJSON_GetObjectItem(b, "profile_id");
        if (!pid_j) { cJSON_Delete(b); send_error(c,422,"Missing profile_id"); return; }
        const char *pid = pid_j->valuestring;
        char *sid = db_session_start(g_db, pid);
        strncpy(g_active_session_id, sid, 36);
        strncpy(g_active_profile_id, pid, 36);
        if (g_state) g_state->worker_running = 1;
        /* Build started_at timestamp (ISO-8601 UTC) for the timer in count.js */
        char started_at[32] = {0};
        time_t now = time(NULL);
        struct tm *tm = gmtime(&now);
        strftime(started_at, sizeof(started_at), "%Y-%m-%dT%H:%M:%SZ", tm);
        char resp[192];
        snprintf(resp, sizeof(resp),
                 "{\"session_id\":\"%s\",\"started_at\":\"%s\"}", sid, started_at);
        free(sid); cJSON_Delete(b);
        send_json(c, 201, resp); return;
    }

    /* POST /api/sessions/:id/end|pause|resume */
    char sid[37] = {0};
    if (mg_match(hm->method, mg_str("POST"), NULL)) {
        if (sscanf(hm->uri.buf, "/api/sessions/%36[^/]/end",    sid) == 1) {
            db_session_end(g_db, sid);
            if (g_state) g_state->worker_running = 0;
            mg_http_reply(c, 204, "", ""); return;
        }
        if (sscanf(hm->uri.buf, "/api/sessions/%36[^/]/pause",  sid) == 1) {
            if (g_state) g_state->paused = 1;
            mg_http_reply(c, 204, "", ""); return;
        }
        if (sscanf(hm->uri.buf, "/api/sessions/%36[^/]/resume", sid) == 1) {
            if (g_state) g_state->paused = 0;
            mg_http_reply(c, 204, "", ""); return;
        }
    }

    /* GET /api/sessions?profile_id=... */
    if (mg_match(hm->method, mg_str("GET"), NULL) &&
        mg_match(hm->uri, mg_str("/api/sessions"), NULL)) {
        char pid[64] = {0};
        mg_http_get_var(&hm->query, "profile_id", pid, sizeof(pid));
        sqlite3_stmt *st;
        sqlite3_prepare_v2(g_db,
            "SELECT s.id, s.started_at, s.ended_at,"
            " COALESCE(SUM(CASE WHEN e.direction='in'  THEN 1 ELSE 0 END),0),"
            " COALESCE(SUM(CASE WHEN e.direction='out' THEN 1 ELSE 0 END),0)"
            " FROM sessions s LEFT JOIN events e ON e.session_id=s.id"
            " WHERE s.profile_id=? GROUP BY s.id ORDER BY s.rowid DESC",
            -1, &st, NULL);
        sqlite3_bind_text(st, 1, pid, -1, SQLITE_STATIC);
        cJSON *arr = cJSON_CreateArray();
        while (sqlite3_step(st) == SQLITE_ROW) {
            cJSON *o = cJSON_CreateObject();
            cJSON_AddStringToObject(o, "id",
                (const char*)sqlite3_column_text(st, 0));
            cJSON_AddStringToObject(o, "started_at",
                (const char*)sqlite3_column_text(st, 1));
            const char *ea = (const char*)sqlite3_column_text(st, 2);
            cJSON_AddStringToObject(o, "ended_at", ea ? ea : "");
            cJSON_AddNumberToObject(o, "total_in",  sqlite3_column_int(st, 3));
            cJSON_AddNumberToObject(o, "total_out", sqlite3_column_int(st, 4));
            cJSON_AddItemToArray(arr, o);
        }
        sqlite3_finalize(st);
        char *s = cJSON_PrintUnformatted(arr); cJSON_Delete(arr);
        send_json(c, 200, s); free(s); return;
    }

    /* GET /api/sessions/:id/export → CSV */
    if (mg_match(hm->method, mg_str("GET"), NULL)) {
        char esid[37] = {0};
        if (sscanf(hm->uri.buf, "/api/sessions/%36[^/]/export", esid) == 1) {
            sqlite3_stmt *st;
            sqlite3_prepare_v2(g_db,
                "SELECT id,timestamp,direction,occupancy FROM events"
                " WHERE session_id=? ORDER BY timestamp ASC", -1, &st, NULL);
            sqlite3_bind_text(st, 1, esid, -1, SQLITE_STATIC);
            mg_printf(c, "HTTP/1.1 200 OK\r\nContent-Type: text/csv\r\n"
                "Content-Disposition: attachment; filename=\"session.csv\"\r\n\r\n"
                "id,timestamp,direction,occupancy\n");
            while (sqlite3_step(st) == SQLITE_ROW)
                mg_printf(c, "%d,%s,%s,%d\n",
                    sqlite3_column_int(st, 0),
                    sqlite3_column_text(st, 1),
                    sqlite3_column_text(st, 2),
                    sqlite3_column_int(st, 3));
            sqlite3_finalize(st); return;
        }
        /* GET /api/sessions/:id/events */
        if (sscanf(hm->uri.buf, "/api/sessions/%36[^/]/events", esid) == 1) {
            sqlite3_stmt *st;
            sqlite3_prepare_v2(g_db,
                "SELECT id,timestamp,direction,occupancy FROM events"
                " WHERE session_id=? ORDER BY timestamp ASC", -1, &st, NULL);
            sqlite3_bind_text(st, 1, esid, -1, SQLITE_STATIC);
            cJSON *arr = cJSON_CreateArray();
            while (sqlite3_step(st) == SQLITE_ROW) {
                cJSON *o = cJSON_CreateObject();
                cJSON_AddNumberToObject(o, "id", sqlite3_column_int(st,0));
                cJSON_AddStringToObject(o, "timestamp",
                    (const char*)sqlite3_column_text(st,1));
                cJSON_AddStringToObject(o, "direction",
                    (const char*)sqlite3_column_text(st,2));
                cJSON_AddNumberToObject(o, "occupancy", sqlite3_column_int(st,3));
                cJSON_AddItemToArray(arr, o);
            }
            sqlite3_finalize(st);
            char *s = cJSON_PrintUnformatted(arr); cJSON_Delete(arr);
            send_json(c, 200, s); free(s); return;
        }
    }
    send_error(c, 404, "Not found");
}

/* ── Calibration API ─────────────────────────────────────────────── */
static void handle_calibrate(struct mg_connection *c,
                               struct mg_http_message *hm) {
    struct mg_str *cth = mg_http_get_header(hm, "Content-Type");
    if (!cth) { send_error(c, 400, "Missing Content-Type"); return; }
    char ct[256] = {0};
    snprintf(ct, sizeof(ct), "%.*s", (int)cth->len, cth->buf);
    char *bp = strstr(ct, "boundary=");
    if (!bp) { send_error(c, 400, "No boundary"); return; }
    const char *boundary = bp + 9;

    unsigned char **frames = NULL; int *ws = NULL, *hs = NULL;
    int n = parse_multipart_frames(hm->body.buf, hm->body.len,
                                    boundary, &frames, &ws, &hs);
    if (n == 0) { send_error(c, 400, "No frames"); return; }

    /* Run quality assessment and calibration on the same frames */
    QualityResult qr = {0};
    quality_assess(frames, ws, hs, n, &qr);

    CalibResult res;
    calibration_run(frames, ws, hs, n, &res);
    for (int i = 0; i < n; i++) free(frames[i]);
    free(frames); free(ws); free(hs);

    /* Base64-encode annotated JPEG */
    size_t b64len = ((res.annotated_len + 2) / 3) * 4 + 1;
    char *b64 = malloc(b64len);
    mg_base64_encode(res.annotated_jpeg, res.annotated_len, b64, b64len);

    /* Build response matching what calibrate.js expects:
       { quality_check: {...}, proposal: {...} } */
    cJSON *root = cJSON_CreateObject();

    /* quality_check object */
    cJSON *qobj = cJSON_AddObjectToObject(root, "quality_check");
    cJSON_AddBoolToObject(qobj, "door_fully_visible",   qr.door_fully_visible);
    cJSON_AddBoolToObject(qobj, "lighting_acceptable",  qr.lighting_acceptable);
    cJSON_AddStringToObject(qobj, "crowding_risk",      qr.crowding_risk);
    cJSON_AddStringToObject(qobj, "camera_adjustment",  qr.camera_adjustment);

    /* proposal object */
    const char *dirs[] = {"up","down","left","right"};
    cJSON *prop = cJSON_AddObjectToObject(root, "proposal");
    cJSON *roi = cJSON_AddArrayToObject(prop, "roi_polygon");
    for (int i = 0; i < 4; i++) {
        cJSON *pt = cJSON_CreateArray();
        cJSON_AddItemToArray(pt, cJSON_CreateNumber(res.roi_polygon[i].x));
        cJSON_AddItemToArray(pt, cJSON_CreateNumber(res.roi_polygon[i].y));
        cJSON_AddItemToArray(roi, pt);
    }
    cJSON *ln = cJSON_AddObjectToObject(prop, "counting_line");
    cJSON_AddNumberToObject(ln, "x1", res.line.x1);
    cJSON_AddNumberToObject(ln, "y1", res.line.y1);
    cJSON_AddNumberToObject(ln, "x2", res.line.x2);
    cJSON_AddNumberToObject(ln, "y2", res.line.y2);
    cJSON_AddStringToObject(prop, "inside_direction",       dirs[res.inside_direction]);
    cJSON_AddNumberToObject(prop, "confidence",             res.confidence);
    cJSON_AddStringToObject(prop, "best_frame_b64",         b64);
    /* Always offer manual draw: show the button when auto-detection wasn't
       high-confidence so the user can correct a wrong ROI proposal. */
    int manual_avail = (!res.success || res.confidence < 0.75f) ? 1 : 0;
    cJSON_AddBoolToObject(prop, "manual_fallback_available", manual_avail);

    calib_result_free(&res); free(b64);

    char *s = cJSON_PrintUnformatted(root); cJSON_Delete(root);
    send_json(c, 200, s); free(s);
}

/* ── Main mongoose event handler ─────────────────────────────────── */
void stream_event_handler(struct mg_connection *c, int ev, void *ev_data) {
    if (ev == MG_EV_HTTP_MSG) {
        struct mg_http_message *hm = (struct mg_http_message *)ev_data;

        if (mg_match(hm->uri, mg_str("/ws/counts"), NULL)) {
            mg_ws_upgrade(c, hm, NULL);
            c->data[0] = 'W'; return;
        }
        if (mg_match(hm->uri, mg_str("/stream"), NULL)) {
            mg_printf(c, "HTTP/1.1 200 OK\r\n"
                "Content-Type: multipart/x-mixed-replace; boundary=frame\r\n\r\n");
            c->data[0] = 'M'; return;
        }
        if (mg_match(hm->uri, mg_str("/api/cameras"), NULL)) {
            send_json(c, 200, "[{\"index\":0,\"name\":\"Camera 0\"}]"); return;
        }
        if (mg_match(hm->uri, mg_str("/api/health"), NULL)) {
            char buf[128];
            snprintf(buf, sizeof(buf),
                "{\"status\":\"ok\",\"model_loaded\":%s,\"camera_available\":true}",
                detector_is_loaded() ? "true" : "false");
            send_json(c, 200, buf); return;
        }
        if (mg_match(hm->uri, mg_str("/api/calibrate#"), NULL))
            { handle_calibrate(c, hm); return; }
        if (mg_match(hm->uri, mg_str("/api/profiles#"), NULL))
            { handle_profiles(c, hm); return; }
        if (mg_match(hm->uri, mg_str("/api/sessions#"), NULL))
            { handle_sessions(c, hm); return; }

        /* Static files */
        struct mg_http_serve_opts opts = {.root_dir = CFG_WEB_DIR};
        mg_http_serve_dir(c, hm, &opts);

    } else if (ev == MG_EV_POLL) {
        if (c->data[0] == 'M') push_mjpeg_frame(c);
        if (c->data[0] == 'W') drain_ws_events(c);
    }
}
