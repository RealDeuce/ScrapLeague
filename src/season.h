#ifndef SCRAP_SEASON_H
#define SCRAP_SEASON_H
#include "store.h"
enum { DAY_SECONDS = 86400, SEASON_DAYS = 14, SEASON_SECONDS = SEASON_DAYS * DAY_SECONDS, PAGE_ROWS = 8 };
typedef struct {
    int id;
    sqlite3_int64 start;
    int days;
} Season;
typedef struct {
    char name[NAME_SIZE];
    int cpu, won, drawn, lost, gf, ga, pts;
} Standing;
typedef struct {
    char home[NAME_SIZE], away[NAME_SIZE], hboard[NAME_SIZE], aboard[NAME_SIZE];
    int home_cpu, away_cpu, hg, ag, round, hp, ap;
    sqlite3_int64 kickoff, film;
} GameListing;
typedef struct {
    int available, played, scheduled, first, second;
} Training;
typedef struct {
    sqlite3_int64 id, kickoff;
    int opponent, cpu;
    char name[NAME_SIZE];
} OrderGame;
int opening_available(sqlite3 *db,const char *coach,sqlite3_int64 now,bool *available);
int choose_opening(sqlite3 *db,const char *coach,int opponent,sqlite3_int64 now);
int next_league_game(sqlite3 *db,const char *coach,sqlite3_int64 now,OrderGame *game);
int training_progress(sqlite3 *db, const char *coach, Training *progress);
int train_player(sqlite3 *db, const char *coach, int unit, enum TrainingSkill skill,
                 sqlite3_int64 now, Team *updated);
int season_schema(sqlite3 *db);
int force_season_locked(sqlite3 *db,sqlite3_int64 now,int expected,bool cancel_cups);
int season_tick(sqlite3 *db, sqlite3_int64 now, Season *current);
/* Called inside the same write transaction as lineup and fixture changes. */
int admit_coach_locked(sqlite3 *db,const char *coach,sqlite3_int64 now);
int season_update_locked(sqlite3 *db, sqlite3_int64 now, Season *current);
int season_standings(sqlite3 *db, int season, int offset, Standing rows[], int *count);
int season_games(sqlite3 *db, int season, int offset, char tab, GameListing rows[], int *count);
int roster_info(sqlite3 *db, const char *coach, int *retired, bool *playing);
#endif
