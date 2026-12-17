#include "stats.h"
#include "names.h"
#include <string.h>

void match_stats(const Replay *r, MatchStats stats[BOTS])
{
    memset(stats, 0, BOTS * sizeof *stats);
    for (int n = 1; n <= TURNS; ++n) {
        const Frame *f = &r->turn[n];
        int scorer = f->owner;
        for (int i = 0; i < BOTS; ++i) {
            MatchStats *p = &stats[i];
            p->possession += f->owner == i;
            p->shots += f->outcome[i] == SHOT;
            p->passes += f->outcome[i] == PASSED;
            p->tackles += f->outcome[i] == WON_TACKLE;
            if (f->owner < 0 && (f->outcome[i] == SHOT || f->outcome[i] == PASSED))
                scorer = i;
        }
        if (scorer >= 0 && scorer / SQUAD == f->scored)
            ++stats[scorer].goals;
    }
}
int save_stats(sqlite3 *db, int season, const char *board, const char *coach, int cpu, int retired,
               const MatchStats stats[SQUAD])
{
    sqlite3_stmt *q;
    int rc = sqlite3_prepare_v2(
        db,
        "INSERT INTO player_totals VALUES(?,?,?,?,?,1,?,?,?,?,?)"
        " ON CONFLICT(season,board,coach,cpu,unit) DO UPDATE SET games=games+1,poss=poss+excluded.poss,"
        " shots=shots+excluded.shots,passes=passes+excluded.passes,tackles=tackles+excluded.tackles,"
        " goals=goals+excluded.goals",
        -1, &q, NULL);
    if (rc != SQLITE_OK)
        return rc;
    for (int i = 0; i < SQUAD; ++i) {
        sqlite3_bind_int(q, 1, season);
        sqlite3_bind_text(q, 2, board, -1, SQLITE_STATIC);
        sqlite3_bind_text(q, 3, coach, -1, SQLITE_STATIC);
        sqlite3_bind_int(q, 4, cpu);
        sqlite3_bind_int(q, 5, unit_number(retired,i));
        sqlite3_bind_int(q, 6, stats[i].possession);
        sqlite3_bind_int(q, 7, stats[i].shots);
        sqlite3_bind_int(q, 8, stats[i].passes);
        sqlite3_bind_int(q, 9, stats[i].tackles);
        sqlite3_bind_int(q, 10, stats[i].goals);
        if ((rc = sqlite3_step(q)) != SQLITE_DONE)
            break;
        rc = sqlite3_reset(q);
        if (rc != SQLITE_OK)
            break;
    }
    sqlite3_finalize(q);
    return rc;
}
int player_lines(sqlite3 *db, int season, int offset, PlayerLine rows[], int *count)
{
    sqlite3_stmt *q;
    int rc = sqlite3_prepare_v2(
        db,
        "SELECT board,coach,cpu,unit,games,poss,shots,passes,tackles,goals"
        " FROM player_totals WHERE season=? AND season>=(SELECT max(id)-2 FROM seasons)"
        " ORDER BY board,coach COLLATE NOCASE,cpu,unit LIMIT ? OFFSET ?",
        -1, &q, NULL);
    if (rc != SQLITE_OK)
        return rc;
    sqlite3_bind_int(q, 1, season);
    sqlite3_bind_int(q, 2, PAGE_ROWS + 1);
    sqlite3_bind_int(q, 3, offset);
    *count = 0;
    while ((rc = sqlite3_step(q)) == SQLITE_ROW) {
        PlayerLine *p = &rows[(*count)++];
        sqlite3_snprintf(NAME_SIZE, p->board, "%s", sqlite3_column_text(q, 0));
        sqlite3_snprintf(NAME_SIZE, p->coach, "%s", sqlite3_column_text(q, 1));
        p->cpu = sqlite3_column_int(q, 2);
        p->unit = sqlite3_column_int(q, 3);
        p->games = sqlite3_column_int(q, 4);
        p->poss = sqlite3_column_int(q, 5);
        p->shots = sqlite3_column_int(q, 6);
        p->passes = sqlite3_column_int(q, 7);
        p->tackles = sqlite3_column_int(q, 8);
        p->goals = sqlite3_column_int(q, 9);
    }
    sqlite3_finalize(q);
    return rc == SQLITE_DONE ? SQLITE_OK : rc;
}
int team_history(sqlite3 *db, int offset, TeamLine rows[], int *count)
{
    sqlite3_stmt *q;
    int rc = sqlite3_prepare_v2(
        db,
        "WITH sides(board,coach,g,a,pk,opp) AS ("
        " SELECT hboard,home,hg,ag,hp,ap FROM cup_games UNION ALL SELECT aboard,away,ag,hg,ap,hp FROM "
        "cup_games)"
        ",ex(coach,cpu,g,a) AS (SELECT f.home,f.home_cpu,x.hg,x.ag FROM exhibition_scores x JOIN "
        "fixtures f ON f.id=x.film"
        " UNION ALL SELECT f.away,f.cpu,x.ag,x.hg FROM exhibition_scores x JOIN fixtures f ON "
        "f.id=x.film)"
        " SELECT * FROM (SELECT '' board,name coach,id<=0 cpu,sum(w) w,sum(d) d,sum(l) l,sum(gf) "
        "gf,sum(ga) ga,0 exhibition"
        " FROM league_table GROUP BY id UNION ALL SELECT board,coach,0,sum(g>a OR (g=a AND pk>opp)),0,"
        " sum(g<a OR (g=a AND pk<opp)),sum(g),sum(a),0 FROM sides GROUP BY board,coach COLLATE NOCASE"
        " UNION ALL SELECT '',coach,cpu,sum(g>a),sum(g=a),sum(g<a),sum(g),sum(a),1 FROM ex GROUP BY "
        "coach COLLATE NOCASE,cpu)"
        " ORDER BY board,exhibition,coach COLLATE NOCASE,cpu LIMIT ? OFFSET ?",
        -1, &q, NULL);
    if (rc != SQLITE_OK)
        return rc;
    sqlite3_bind_int(q, 1, PAGE_ROWS + 1);
    sqlite3_bind_int(q, 2, offset);
    *count = 0;
    while ((rc = sqlite3_step(q)) == SQLITE_ROW) {
        TeamLine *p = &rows[(*count)++];
        sqlite3_snprintf(NAME_SIZE, p->board, "%s", sqlite3_column_text(q, 0));
        sqlite3_snprintf(NAME_SIZE, p->coach, "%s", sqlite3_column_text(q, 1));
        p->cpu = sqlite3_column_int(q, 2);
        p->won = sqlite3_column_int(q, 3);
        p->drawn = sqlite3_column_int(q, 4);
        p->lost = sqlite3_column_int(q, 5);
        p->gf = sqlite3_column_int(q, 6);
        p->ga = sqlite3_column_int(q, 7);
        p->exhibition = sqlite3_column_int(q, 8);
    }
    sqlite3_finalize(q);
    return rc == SQLITE_DONE ? SQLITE_OK : rc;
}
