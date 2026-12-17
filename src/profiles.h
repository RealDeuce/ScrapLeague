#ifndef SCRAP_PROFILES_H
#define SCRAP_PROFILES_H
#include "store.h"

/* Open the board-local league directory, shared by the door and sysop utility. */
#define DEFAULT_LEAGUE_FILENAME "scrap-league.db"
const char *default_league_path(void);
bool default_league_filename(const char *path);
int open_directory(sqlite3 **db);
int remember_route(sqlite3 *directory,sqlite3 *league);
int open_door_league(const char *league,const char *login,char key[NAME_SIZE],sqlite3 **game);
#endif
