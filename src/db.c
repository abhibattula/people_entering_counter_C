/* Must appear before any stdlib.h include to expose rand_s on Windows */
#ifdef _WIN32
#define _CRT_RAND_S
#endif

#include "db.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

static const char *SCHEMA =
    "CREATE TABLE IF NOT EXISTS sessions("
    "  id TEXT PRIMARY KEY,"
    "  profile_id TEXT NOT NULL,"
    "  started_at DATETIME NOT NULL,"
    "  ended_at   DATETIME);"
    "CREATE TABLE IF NOT EXISTS events("
    "  id INTEGER PRIMARY KEY AUTOINCREMENT,"
    "  session_id TEXT NOT NULL REFERENCES sessions(id),"
    "  profile_id TEXT NOT NULL,"
    "  timestamp  DATETIME NOT NULL,"
    "  direction  TEXT NOT NULL CHECK(direction IN ('in','out')),"
    "  occupancy  INTEGER NOT NULL CHECK(occupancy >= 0));"
    "CREATE INDEX IF NOT EXISTS idx_events_session ON events(session_id);"
    "CREATE INDEX IF NOT EXISTS idx_events_ts ON events(timestamp);";

static void iso_now(char buf[32]) {
    time_t t = time(NULL);
    struct tm *tm = gmtime(&t);
    strftime(buf, 32, "%Y-%m-%dT%H:%M:%SZ", tm);
}

static void make_uuid(char out[37]) {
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

sqlite3 *db_open(const char *path) {
    sqlite3 *db;
    if (sqlite3_open(path, &db) != SQLITE_OK) {
        fprintf(stderr, "db_open: %s\n", sqlite3_errmsg(db));
        sqlite3_close(db);
        return NULL;
    }
    sqlite3_exec(db, SCHEMA, NULL, NULL, NULL);
    return db;
}

void db_close(sqlite3 *db) { sqlite3_close(db); }

void db_cleanup_orphans(sqlite3 *db) {
    char now[32]; iso_now(now);
    sqlite3_stmt *s;
    sqlite3_prepare_v2(db,
        "UPDATE sessions SET ended_at=? WHERE ended_at IS NULL",
        -1, &s, NULL);
    sqlite3_bind_text(s, 1, now, -1, SQLITE_TRANSIENT);
    sqlite3_step(s);
    sqlite3_finalize(s);
}

char *db_session_start(sqlite3 *db, const char *profile_id) {
    char *id = malloc(37);
    make_uuid(id);
    char now[32]; iso_now(now);
    sqlite3_stmt *s;
    sqlite3_prepare_v2(db,
        "INSERT INTO sessions(id,profile_id,started_at) VALUES(?,?,?)",
        -1, &s, NULL);
    sqlite3_bind_text(s, 1, id,         -1, SQLITE_STATIC);
    sqlite3_bind_text(s, 2, profile_id, -1, SQLITE_STATIC);
    sqlite3_bind_text(s, 3, now,        -1, SQLITE_TRANSIENT);
    sqlite3_step(s);
    sqlite3_finalize(s);
    return id;
}

void db_session_end(sqlite3 *db, const char *session_id) {
    char now[32]; iso_now(now);
    sqlite3_stmt *s;
    sqlite3_prepare_v2(db,
        "UPDATE sessions SET ended_at=? WHERE id=?", -1, &s, NULL);
    sqlite3_bind_text(s, 1, now,        -1, SQLITE_TRANSIENT);
    sqlite3_bind_text(s, 2, session_id, -1, SQLITE_STATIC);
    sqlite3_step(s);
    sqlite3_finalize(s);
}

void db_event_insert(sqlite3 *db, const char *session_id,
                     const char *profile_id,
                     const char *direction, int occupancy) {
    char now[32]; iso_now(now);
    sqlite3_stmt *s;
    sqlite3_prepare_v2(db,
        "INSERT INTO events(session_id,profile_id,timestamp,direction,occupancy)"
        " VALUES(?,?,?,?,?)", -1, &s, NULL);
    sqlite3_bind_text(s, 1, session_id, -1, SQLITE_STATIC);
    sqlite3_bind_text(s, 2, profile_id, -1, SQLITE_STATIC);
    sqlite3_bind_text(s, 3, now,        -1, SQLITE_TRANSIENT);
    sqlite3_bind_text(s, 4, direction,  -1, SQLITE_STATIC);
    sqlite3_bind_int (s, 5, occupancy);
    sqlite3_step(s);
    sqlite3_finalize(s);
}
