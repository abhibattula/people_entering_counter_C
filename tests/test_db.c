#include "test_runner.h"
#include "db.h"
#include <string.h>
#include <stdlib.h>

static int test_open_inmemory(void) {
    sqlite3 *db = db_open(":memory:");
    CHECK(db != NULL);
    db_close(db);
    return 0;
}

static int test_session_lifecycle(void) {
    sqlite3 *db = db_open(":memory:");
    char *id = db_session_start(db, "profile-abc");
    CHECK(id != NULL);
    CHECK(strlen(id) == 36);
    db_session_end(db, id);
    free(id);
    db_close(db);
    return 0;
}

static int test_event_insert(void) {
    sqlite3 *db = db_open(":memory:");
    char *sid = db_session_start(db, "p1");
    db_event_insert(db, sid, "p1", "in", 1);
    db_event_insert(db, sid, "p1", "out", 0);
    sqlite3_stmt *stmt;
    sqlite3_prepare_v2(db,
        "SELECT COUNT(*) FROM events WHERE session_id=?",
        -1, &stmt, NULL);
    sqlite3_bind_text(stmt, 1, sid, -1, SQLITE_STATIC);
    sqlite3_step(stmt);
    int count = sqlite3_column_int(stmt, 0);
    sqlite3_finalize(stmt);
    CHECK(count == 2);
    free(sid);
    db_close(db);
    return 0;
}

static int test_orphan_cleanup(void) {
    sqlite3 *db = db_open(":memory:");
    sqlite3_exec(db,
        "INSERT INTO sessions(id,profile_id,started_at) "
        "VALUES('orphan-id','p1','2026-01-01T00:00:00')",
        NULL, NULL, NULL);
    db_cleanup_orphans(db);
    sqlite3_stmt *stmt;
    sqlite3_prepare_v2(db,
        "SELECT ended_at FROM sessions WHERE id='orphan-id'",
        -1, &stmt, NULL);
    sqlite3_step(stmt);
    const char *ended = (const char*)sqlite3_column_text(stmt, 0);
    CHECK(ended != NULL && strlen(ended) > 0);
    sqlite3_finalize(stmt);
    db_close(db);
    return 0;
}

int main(void) {
    RUN(test_open_inmemory);
    RUN(test_session_lifecycle);
    RUN(test_event_insert);
    RUN(test_orphan_cleanup);
    SUMMARY();
}
