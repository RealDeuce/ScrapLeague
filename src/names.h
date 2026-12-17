#ifndef SCRAP_NAMES_H
#define SCRAP_NAMES_H
#include "store.h"

/* An empty board identifies the local BBS. Keys -1 and 0 name the coach and
   team. Positive keys are permanent unit numbers, independent of pitch slot. */
enum { COACH_NAME = -1, TEAM_NAME = 0 };
typedef struct {
    char coach[NAME_SIZE], team[NAME_SIZE], player[SQUAD][NAME_SIZE];
} RosterNames;
int team_name_schema(sqlite3 *db);
int unit_number(int retired,int slot);
bool valid_label(const char value[NAME_SIZE]);
int read_names(sqlite3 *db,const char *board,const char *account,int retired,RosterNames *names);
int set_name_once(sqlite3 *db,const char *board,const char *account,int key,const char value[NAME_SIZE]);
#endif
