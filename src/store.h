#ifndef SCRAP_STORE_H
#define SCRAP_STORE_H
#include "game.h"
#include <sqlite3.h>

enum { NAME_SIZE = 36, TEAM_BOOKS = 6 };
typedef struct {
    int active; /* Coach-facing slot numbers run from 1 through TEAM_BOOKS. */
    char label[TEAM_BOOKS][NAME_SIZE];
} BookList;
typedef struct {
    Team team[2];
    char name[2][NAME_SIZE];
    uint32_t seed;
    int rules, retired[2];
    bool computer, home_cpu;
} Fixture;
/* Return SQLite status. Lookups use SQLITE_NOTFOUND for an empty result. */
int read_team(sqlite3_stmt *q,int column,Team *team,int rules);
int open_existing_league(const char *path,sqlite3 **db);
int open_league(const char *path, sqlite3 **db);
int load_coach_at(sqlite3 *db,const char *name,Team *t,sqlite3_int64 now);
int load_coach(sqlite3 *db, const char *name, Team *t);
int save_coach(sqlite3 *db, const char *name, const Team *old, const Team *next, bool publish);
int list_books(sqlite3 *db,const char *coach,BookList *books);
int select_book(sqlite3 *db,const char *coach,int active,int slot,const char *new_name);
int rename_book(sqlite3 *db,const char *coach,int active,const char *label);
int clear_book(sqlite3 *db,const char *coach,int slot,const char *expected_label);
int save_book_edit(sqlite3 *db,const char *coach,int active,const Team *old,const Team *next);
int record_fixture(sqlite3 *db, const Fixture *m);
int fixture_film(sqlite3 *db, sqlite3_int64 id, Fixture *m);
int record_exhibition(sqlite3 *db,const Fixture *m);
int latest_fixture(sqlite3 *db, const char *coach, Fixture *m);
#endif
