#pragma once

extern int         CFG_PORT;
extern int         CFG_CAMERA_INDEX;
extern const char *CFG_MODEL_PATH;
extern const char *CFG_DB_PATH;
extern const char *CFG_WEB_DIR;
extern const char *CFG_PROFILES_DIR;

void config_load(void);
