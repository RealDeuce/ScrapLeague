#include "cup.h"
#include <string.h>

static uint32_t cup_draw(uint32_t *s)
{
    *s = *s * UINT32_C(1664525) + UINT32_C(1013904223);
    return *s;
}
void cup_shootout(uint32_t seed, uint8_t pens[2])
{
    pens[0] = pens[1] = 0;
    for (int i = 0; i < 10; ++i)
        pens[i % 2] += (cup_draw(&seed) >> 16) % 4 != 0;
    /* Skip level sudden-death pairs and resolve the deciding pair. */
    if (pens[0] == pens[1])
        ++pens[cup_draw(&seed) >> 31];
}
void cup_trace(const Fixture *m,Replay *r,int side)
{
    for (int n = 1; n <= TURNS; ++n) {
        Frame before = r->turn[n - 1];
        if (before.scored >= 0) {
            before.owner = -1;
            before.ball = (Point){WIDTH/2, HEIGHT/2};
            for (int i = 0; i < SQUAD; ++i) {
                Point home = m->team[side].bot[i].home;
                if (side)
                    home.x = WIDTH - 1 - home.x;
                before.pos[side * SQUAD + i] = home;
            }
        }
        for (int i = 0; i < SQUAD; ++i) {
            int bot = side * SQUAD + i;
            r->turn[n].slot[bot] = select_rule(&before, &m->team[side].bot[i], bot, r->turn[n].read[bot]);
        }
    }
}
int cup_champion(sqlite3 *db, int season, char event[NAME_SIZE], char coach[NAME_SIZE],
                 char board[NAME_SIZE])
{
    sqlite3_stmt *q;
    int rc = sqlite3_prepare_v2(
        db,
        "SELECT 'Season '||g.season||' cup',g.home,g.away,g.hboard,g.aboard,(hg>ag OR hp>ap)"
        " FROM cup_games g JOIN net_final f ON f.film=g.id WHERE g.season=?",
        -1, &q, NULL);
    if (rc != SQLITE_OK)
        return rc;
    sqlite3_bind_int(q, 1, season);
    rc = sqlite3_step(q);
    if (rc == SQLITE_ROW) {
        int side = sqlite3_column_int(q, 5) ? 0 : 1;
        sqlite3_snprintf(NAME_SIZE, event, "%s", sqlite3_column_text(q, 0));
        sqlite3_snprintf(NAME_SIZE, coach, "%s", sqlite3_column_text(q, 1 + side));
        sqlite3_snprintf(NAME_SIZE, board, "%s", sqlite3_column_text(q, 3 + side));
        rc = SQLITE_OK;
    } else if (rc == SQLITE_DONE)
        rc = SQLITE_NOTFOUND;
    sqlite3_finalize(q);
    return rc;
}
