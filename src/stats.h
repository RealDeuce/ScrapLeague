#ifndef SCRAP_STATS_H
#define SCRAP_STATS_H
#include "season.h"
typedef struct {
    uint8_t possession, shots, passes, tackles, goals;
} MatchStats;
void match_stats(const Replay *r, MatchStats stats[BOTS]);
int save_stats(sqlite3 *db, int season, const char *board, const char *coach, int cpu, int retired,
               const MatchStats stats[SQUAD]);
typedef struct {
    char board[NAME_SIZE], coach[NAME_SIZE];
    int cpu, unit, games, poss, shots, passes, tackles, goals;
} PlayerLine;
typedef struct {
    char board[NAME_SIZE], coach[NAME_SIZE];
    int cpu, won, drawn, lost, gf, ga, exhibition;
} TeamLine;
int player_lines(sqlite3 *db, int season, int offset, PlayerLine rows[], int *count);
int team_history(sqlite3 *db, int offset, TeamLine rows[], int *count);
#endif
