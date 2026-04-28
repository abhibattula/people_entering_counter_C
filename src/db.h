#pragma once
#include <sqlite3.h>

sqlite3 *db_open(const char *path);
void     db_close(sqlite3 *db);
void     db_cleanup_orphans(sqlite3 *db);

char *db_session_start(sqlite3 *db, const char *profile_id);
void  db_session_end(sqlite3 *db, const char *session_id);

void  db_event_insert(sqlite3 *db, const char *session_id,
                      const char *profile_id,
                      const char *direction, int occupancy);
