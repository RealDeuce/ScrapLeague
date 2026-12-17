#ifndef SCRAP_CALENDAR_H
#define SCRAP_CALENDAR_H
#include "season.h"
/* Bit zero is the first day of the season week. Existing schedules use
   their originally published rest days until a club-specific row applies. */
enum { ORIGINAL_BYES = (1 << 2) | (1 << 5) };
static inline bool bye_on(int mask,int day) { return (mask & (1 << (day%7))) != 0; }
int coach_byes(sqlite3 *db,int season,const char *coach,int week,int *mask);
int start_odd_draw(sqlite3 *db,Season *season);
int expand_draw(sqlite3 *db,Season season,int club,sqlite3_int64 now);
#endif
