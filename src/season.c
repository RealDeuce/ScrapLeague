#include "network.h"
#include "calendar.h"
#include "stats.h"
#include "names.h"
#include "computer.h"
#include <stdlib.h>
#include <string.h>

static int exec(sqlite3 *db, const char *sql) { return sqlite3_exec(db, sql, NULL, NULL, NULL); }
static int prepare(sqlite3 *db, sqlite3_stmt **q, const char *sql)
{
    return sqlite3_prepare_v2(db, sql, -1, q, NULL);
}
static int done(sqlite3_stmt *q)
{
    int rc = sqlite3_step(q);
    sqlite3_finalize(q);
    return rc == SQLITE_DONE ? SQLITE_OK : rc;
}
static int seed_computers(sqlite3 *db)
{
    sqlite3_stmt *q;
    int rc = prepare(db,&q,"INSERT INTO clubs(id,cpu_name,cpu_team) VALUES(?,?,?)"
        " ON CONFLICT(id) DO NOTHING");
    if (rc != SQLITE_OK) return rc;
    for (int i = 0; i < COMPUTER_TEAMS; ++i) {
        Team team = computer_team(i);
        sqlite3_bind_int(q,1,-i);
        sqlite3_bind_text(q,2,computer_accounts[i],-1,SQLITE_STATIC);
        sqlite3_bind_blob(q,3,&team,sizeof team,SQLITE_TRANSIENT);
        rc = sqlite3_step(q);
        if (rc != SQLITE_DONE) break;
        rc = sqlite3_reset(q);
        if (rc != SQLITE_OK) break;
    }
    sqlite3_finalize(q);
    return rc;
}
int season_schema(sqlite3 *db)
{
    int rc = exec(db, "BEGIN IMMEDIATE");
    if (rc != SQLITE_OK)
        return rc;
    rc = exec(
        db,
        "CREATE TABLE IF NOT EXISTS names(board TEXT NOT NULL,account TEXT COLLATE NOCASE NOT NULL,"
        " kind INTEGER NOT NULL CHECK(kind>=-1),label BLOB NOT NULL,PRIMARY KEY(board,account,kind));"
        "CREATE TABLE IF NOT EXISTS seasons(id INTEGER PRIMARY KEY,start INTEGER NOT NULL,days INTEGER NOT NULL DEFAULT 14);"
        "CREATE TABLE IF NOT EXISTS clubs(id INTEGER PRIMARY KEY, coach TEXT UNIQUE COLLATE NOCASE,"
        " retired INTEGER NOT NULL DEFAULT 0,cpu_team BLOB,cpu_name TEXT);"
        "CREATE TABLE IF NOT EXISTS training_spent(club INTEGER NOT NULL,unit INTEGER NOT NULL,"
        " skill INTEGER NOT NULL,PRIMARY KEY(club,unit,skill));"
        "CREATE TABLE IF NOT EXISTS exhibition_scores(film INTEGER PRIMARY KEY,hg INTEGER NOT "
        "NULL,ag INTEGER NOT NULL);"
        "CREATE TABLE IF NOT EXISTS player_totals(season INTEGER,board TEXT,coach TEXT COLLATE "
        "NOCASE,"
        " cpu INTEGER,unit INTEGER,games INTEGER,poss INTEGER,shots INTEGER,passes INTEGER,tackles "
        "INTEGER,goals INTEGER,"
        " PRIMARY KEY(season,board,coach,cpu,unit));"
        "CREATE TABLE IF NOT EXISTS finalists(season INTEGER,place INTEGER,coach TEXT COLLATE "
        "NOCASE,"
        " team BLOB NOT NULL,retired INTEGER,rules INTEGER,PRIMARY KEY(season,place));"
        "CREATE TABLE IF NOT EXISTS cup_games(id INTEGER PRIMARY KEY,season INTEGER,round INTEGER,"
        " home TEXT,away TEXT,hboard TEXT,aboard TEXT,hg INTEGER,ag INTEGER,hp INTEGER,ap INTEGER,"
        " seed INTEGER);"
        "CREATE INDEX IF NOT EXISTS cup_schedule ON cup_games(season,id);"
        "CREATE TABLE IF NOT EXISTS entries(season INTEGER,club INTEGER,PRIMARY KEY(season,club));"
        "CREATE TABLE IF NOT EXISTS season_games(id INTEGER PRIMARY KEY,season INTEGER NOT NULL,"
        " kickoff INTEGER NOT NULL,home INTEGER NOT NULL,away INTEGER NOT NULL,seed INTEGER NOT "
        "NULL,"
        " film INTEGER UNIQUE,hg INTEGER,ag INTEGER,kind INTEGER NOT NULL DEFAULT 0);"
        "CREATE INDEX IF NOT EXISTS season_due ON season_games(season,kickoff,id) WHERE film IS "
        "NULL;"
        "CREATE INDEX IF NOT EXISTS films_by_season ON fixtures(season,id);");
    if(rc==SQLITE_OK) rc=exec(db,
        "CREATE TABLE IF NOT EXISTS void_games(game INTEGER PRIMARY KEY);"
        "CREATE VIEW IF NOT EXISTS live_games AS SELECT * FROM season_games WHERE id NOT IN (SELECT game FROM void_games);"
        "CREATE VIEW IF NOT EXISTS active_clubs AS SELECT * FROM clubs WHERE id<=0 OR coach NOT IN (SELECT team FROM removed_teams);"
        "CREATE TABLE IF NOT EXISTS early_close(season INTEGER PRIMARY KEY,stamp INTEGER NOT NULL);"
        "CREATE TABLE IF NOT EXISTS training_floor(season INTEGER,club INTEGER,earned INTEGER,PRIMARY KEY(season,club));"
        "CREATE TABLE IF NOT EXISTS club_byes(season INTEGER NOT NULL,club INTEGER NOT NULL,week INTEGER NOT NULL,"
        " mask INTEGER NOT NULL CHECK(mask BETWEEN 0 AND 127),PRIMARY KEY(season,club,week));"
        "CREATE TABLE IF NOT EXISTS late_entries(season INTEGER,club INTEGER,opening INTEGER NOT NULL,"
        " choice INTEGER,film INTEGER,PRIMARY KEY(season,club));"
        "CREATE TABLE IF NOT EXISTS game_orders(game INTEGER,club INTEGER,"
        " PRIMARY KEY(game,club));"
        "CREATE INDEX IF NOT EXISTS orders_by_club ON game_orders(club,game);");
    if (rc == SQLITE_OK) rc = seed_computers(db);
    if (rc == SQLITE_OK)
        rc = exec(db,
            "CREATE VIEW IF NOT EXISTS league_table AS WITH results(s,c,g,a) AS ("
            " SELECT season,home,hg,ag FROM season_games WHERE film IS NOT NULL UNION ALL"
            " SELECT season,away,ag,hg FROM season_games WHERE film IS NOT NULL)"
            " SELECT e.season,c.id,coalesce(c.coach,c.cpu_name) name,"
            " count(CASE WHEN g>a THEN 1 END) w,count(CASE WHEN g=a THEN 1 END) d,"
            " count(CASE WHEN g<a THEN 1 END) l,coalesce(sum(g),0) gf,coalesce(sum(a),0) ga"
            " FROM entries e JOIN clubs c ON c.id=e.club LEFT JOIN results r ON r.s=e.season AND "
            "r.c=e.club"
            " GROUP BY e.season,e.club;");
    if (rc == SQLITE_OK)
        rc = exec(db, "COMMIT");
    if (rc != SQLITE_OK)
        exec(db, "ROLLBACK");
    return rc;
}
int coach_byes(sqlite3 *db,int season,const char *coach,int week,int *mask)
{
    sqlite3_stmt *q;
    int rc=prepare(db,&q,"SELECT coalesce((SELECT b.mask FROM club_byes b WHERE b.club=e.club"
        " AND b.season=e.season AND b.week IN (-1,?3) ORDER BY b.week DESC LIMIT 1),?4)"
        " FROM entries e JOIN clubs c ON c.id=e.club WHERE e.season=?1 AND c.coach=?2");
    if(rc!=SQLITE_OK) return rc;
    sqlite3_bind_int(q,1,season);
    sqlite3_bind_text(q,2,coach,-1,SQLITE_STATIC);
    sqlite3_bind_int(q,3,week);
    sqlite3_bind_int(q,4,ORIGINAL_BYES);
    rc=sqlite3_step(q);
    if(rc==SQLITE_ROW) *mask=sqlite3_column_int(q,0);
    sqlite3_finalize(q);
    return rc==SQLITE_ROW ? SQLITE_OK : rc==SQLITE_DONE ? SQLITE_NOTFOUND : rc;
}
static int latest(sqlite3 *db, Season *s)
{
    sqlite3_stmt *q;
    int rc = prepare(db, &q, "SELECT id,start,days FROM seasons WHERE id=(SELECT max(id) FROM seasons) AND id NOT IN (SELECT season FROM early_close)");
    if (rc != SQLITE_OK)
        return rc;
    *s = (Season){0};
    rc = sqlite3_step(q);
    if (rc == SQLITE_ROW) {
        s->id = sqlite3_column_int(q, 0);
        s->start = sqlite3_column_int64(q, 1);
        s->days = sqlite3_column_int(q,2);
        rc = SQLITE_OK;
    } else if (rc == SQLITE_DONE)
        rc = SQLITE_OK;
    sqlite3_finalize(q);
    return rc;
}
/* The even-field draw rotates around a fixed first slot. */
static int start_season(sqlite3 *db, Season *s, sqlite3_int64 start)
{
    sqlite3_stmt *q;
    int rc = prepare(db,&q,"SELECT count(*) FROM active_clubs WHERE id>0");
    if (rc != SQLITE_OK) return rc;
    rc = sqlite3_step(q);
    int humans = sqlite3_column_int(q, 0);
    sqlite3_finalize(q);
    if (rc != SQLITE_ROW)
        return rc;
    if (!humans) { *s=(Season){0}; return SQLITE_OK; }
    rc = prepare(db, &q, "INSERT INTO seasons(start) VALUES(?)");
    if (rc != SQLITE_OK)
        return rc;
    sqlite3_bind_int64(q, 1, start);
    if ((rc = done(q)) != SQLITE_OK)
        return rc;
    s->id = (int)sqlite3_last_insert_rowid(db);
    s->start = start;
    rc = prepare(db, &q, "INSERT INTO entries SELECT ?1,id FROM active_clubs WHERE id>0 UNION ALL"
                  " SELECT ?1,id FROM (SELECT id FROM clubs WHERE id<=0 ORDER BY random() LIMIT ?2)");
    if (rc != SQLITE_OK)
        return rc;
    int computers = humans <= COMPUTER_TEAMS ? COMPUTER_TEAMS + 1 - humans : 0;
    sqlite3_bind_int(q,2,computers);
    sqlite3_bind_int(q, 1, s->id);
    if ((rc = done(q)) != SQLITE_OK)
        return rc;
    int seats = humans + computers;
    if(seats%2) return start_odd_draw(db,s);
    int *ring = calloc(seats, sizeof *ring);
    if (!ring)
        return SQLITE_NOMEM;
    rc = prepare(db, &q, "SELECT club FROM entries WHERE season=? ORDER BY random()");
    if (rc == SQLITE_OK) {
        sqlite3_bind_int(q,1,s->id);
        int n = 0;
        while ((rc = sqlite3_step(q)) == SQLITE_ROW)
            ring[n++] = sqlite3_column_int(q, 0);
        if (rc==SQLITE_DONE && n!=seats) rc=SQLITE_CORRUPT;
        sqlite3_finalize(q);
    }
    if (rc == SQLITE_DONE)
        rc = prepare(db, &q,
                     "INSERT INTO season_games(season,kickoff,home,away,seed)"
                     " VALUES(?,?,?,?,?)");
    if (rc == SQLITE_OK) {
        int rounds = 2 * (seats - 1);
        int day=0;
        for (int r = 0; r < rounds && rc == SQLITE_OK; ++r) {
            while(bye_on(ORIGINAL_BYES,day)) ++day;
            sqlite3_int64 due = start + (sqlite3_int64)day++*DAY_SECONDS+DAY_SECONDS/2;
            for (int i = 0; i < seats / 2; ++i) {
                int a = ring[i], b = ring[seats - 1 - i];
                bool reverse = (r / (seats - 1) + i) % 2;
                uint32_t seed;
                sqlite3_randomness(sizeof seed, &seed);
                sqlite3_bind_int(q, 1, s->id);
                sqlite3_bind_int64(q, 2, due);
                sqlite3_bind_int(q, 3, reverse ? b : a);
                sqlite3_bind_int(q, 4, reverse ? a : b);
                sqlite3_bind_int64(q, 5, seed);
                if ((rc = sqlite3_step(q)) != SQLITE_DONE)
                    break;
                rc = sqlite3_reset(q);
            }
            int last = ring[seats - 1];
            memmove(ring + 2, ring + 1, (seats - 2) * sizeof *ring);
            ring[1] = last;
        }
        sqlite3_finalize(q);
        s->days=day<SEASON_DAYS ? SEASON_DAYS : day;
        if(rc==SQLITE_OK) rc=prepare(db,&q,"UPDATE seasons SET days=? WHERE id=?");
        if(rc==SQLITE_OK) {
            sqlite3_bind_int(q,1,s->days);
            sqlite3_bind_int(q,2,s->id);
            rc=done(q);
        }
    }
    free(ring);
    return rc;
}
static int lineup(sqlite3 *db,int club, char name[NAME_SIZE], Team *t, int *retired)
{
    sqlite3_stmt *q;
    int rc = prepare(db, &q,
                     "SELECT coalesce(c.coach,c.cpu_name),coalesce(c.cpu_team,p.published),c.retired"
                     " FROM clubs c LEFT JOIN coaches_v1 p ON p.name=c.coach WHERE c.id=?1");
    if (rc != SQLITE_OK)
        return rc;
    sqlite3_bind_int(q, 1, club);
    rc = sqlite3_step(q);
    if (rc == SQLITE_ROW) {
        sqlite3_snprintf(NAME_SIZE, name, "%s", sqlite3_column_text(q, 0));
        rc = read_team(q, 1, t, RULESET);
        *retired = sqlite3_column_int(q, 2);
    }
    sqlite3_finalize(q);
    return rc;
}
static int settle(sqlite3 *db, int season, sqlite3_int64 now)
{
    /* Fetch one pending ID at a time; never mutate a table with an active
       cursor over its outstanding games. */
    for (;;) {
        sqlite3_stmt *q;
        int rc = prepare(db, &q,
                         "SELECT id,home,away,seed FROM live_games WHERE season=?"
                         " AND kickoff<=? AND film IS NULL ORDER BY kickoff,id LIMIT 1");
        if (rc != SQLITE_OK)
            return rc;
        sqlite3_bind_int(q, 1, season);
        sqlite3_bind_int64(q, 2, now);
        rc = sqlite3_step(q);
        if (rc != SQLITE_ROW) {
            sqlite3_finalize(q);
            return rc == SQLITE_DONE ? SQLITE_OK : rc;
        }
        sqlite3_int64 id = sqlite3_column_int64(q, 0);
        int home = sqlite3_column_int(q, 1), away = sqlite3_column_int(q, 2);
        Fixture m = {.rules = RULESET,
                     .home_cpu = home <= 0,
                     .computer = away <= 0,
                     .seed = (uint32_t)sqlite3_column_int64(q, 3)};
        sqlite3_finalize(q);
        if ((rc = lineup(db,home, m.name[0], &m.team[0], &m.retired[0])) != SQLITE_OK ||
            (rc = lineup(db,away, m.name[1], &m.team[1], &m.retired[1])) != SQLITE_OK)
            return rc;
        Replay replay;
        simulate(m.team, m.seed, &replay);
        MatchStats stats[BOTS];
        match_stats(&replay, stats);
        for (int i = 0; i < 2; ++i) {
            rc = save_stats(db, season, "", m.name[i], i ? m.computer : m.home_cpu, m.retired[i],
                            stats + i * SQUAD);
            if (rc != SQLITE_OK)
                return rc;
        }
        if ((rc = record_fixture(db, &m)) != SQLITE_OK)
            return rc;
        sqlite3_int64 film = sqlite3_last_insert_rowid(db);
        if(network_mode(db)==HUB && (rc=network_store_replay(db,film,id,&replay))!=SQLITE_OK)
            return rc;
        rc = prepare(db, &q, "UPDATE season_games SET film=?,hg=?,ag=? WHERE id=?");
        if (rc != SQLITE_OK)
            return rc;
        sqlite3_bind_int64(q, 1, film);
        sqlite3_bind_int(q, 2, replay.turn[TURNS].score[0]);
        sqlite3_bind_int(q, 3, replay.turn[TURNS].score[1]);
        sqlite3_bind_int64(q, 4, id);
        if ((rc = done(q)) != SQLITE_OK)
            return rc;
    }
}
static int settle_openings(sqlite3 *db,const Season *s,sqlite3_int64 now)
{
    for(;;) {
        sqlite3_stmt *q;
        int rc=prepare(db,&q,"SELECT club,choice FROM late_entries WHERE season=? AND film IS NULL"
            " AND choice IS NOT NULL AND ?2>=min(?3+opening*86400+43200,?4) ORDER BY club LIMIT 1");
        if(rc!=SQLITE_OK) return rc;
        sqlite3_bind_int(q,1,s->id);
        sqlite3_bind_int64(q,2,now);
        sqlite3_bind_int64(q,3,s->start);
        sqlite3_bind_int64(q,4,s->start+(sqlite3_int64)s->days*DAY_SECONDS);
        rc=sqlite3_step(q);
        int home=sqlite3_column_int(q,0),away=sqlite3_column_int(q,1);
        sqlite3_finalize(q);
        if(rc!=SQLITE_ROW) return rc==SQLITE_DONE ? SQLITE_OK : rc;
        Fixture match={.rules=RULESET,.computer=away<=0};
        sqlite3_randomness(sizeof match.seed,&match.seed);
        rc=lineup(db,home,match.name[0],match.team,match.retired);
        if(rc==SQLITE_OK) rc=lineup(db,away,match.name[1],match.team+1,match.retired+1);
        if(rc==SQLITE_OK) rc=record_exhibition(db,&match);
        if(rc!=SQLITE_OK) return rc;
        rc=prepare(db,&q,"UPDATE late_entries SET film=(SELECT max(id) FROM fixtures) WHERE season=? AND club=?");
        if(rc!=SQLITE_OK) return rc;
        sqlite3_bind_int(q,1,s->id);
        sqlite3_bind_int(q,2,home);
        if((rc=done(q))!=SQLITE_OK) return rc;
    }
}

int opening_available(sqlite3 *db,const char *coach,sqlite3_int64 now,bool *available)
{
    sqlite3_stmt *q;
    int rc=prepare(db,&q,"SELECT EXISTS(SELECT 1 FROM late_entries l JOIN seasons s ON s.id=l.season"
        " JOIN clubs c ON c.id=l.club WHERE c.coach=?1 AND choice IS NULL AND s.id=(SELECT max(id) FROM seasons)"
        " AND ?2<min(s.start+l.opening*86400+43200,s.start+s.days*86400)) OR"
        " (EXISTS(SELECT 1 FROM net_site WHERE local<>hub) AND NOT EXISTS(SELECT 1 FROM clubs WHERE coach=?1))");
    if(rc!=SQLITE_OK) return rc;
    sqlite3_bind_text(q,1,coach,-1,SQLITE_STATIC);
    sqlite3_bind_int64(q,2,now);
    rc=sqlite3_step(q);
    *available=rc==SQLITE_ROW && sqlite3_column_int(q,0);
    sqlite3_finalize(q);
    return rc==SQLITE_ROW ? SQLITE_OK : rc;
}
int choose_opening(sqlite3 *db,const char *coach,int opponent,sqlite3_int64 now)
{
    int mode=network_mode(db);
    sqlite3_stmt *q;
    int rc=prepare(db,&q,mode==MEMBER ?
        "INSERT INTO net_jobs(kind,team,welcome_opponent) SELECT 'welcome',?1,id FROM active_clubs WHERE id=?2 AND coach IS NOT ?1" :
        "UPDATE late_entries SET choice=?2 WHERE club=(SELECT id FROM clubs WHERE coach=?1) AND club<>?2"
        " AND EXISTS(SELECT 1 FROM active_clubs WHERE id=?2) AND choice IS NULL AND season=(SELECT max(id) FROM seasons)"
        " AND ?3<(SELECT min(start+opening*86400+43200,start+days*86400) FROM seasons WHERE id=late_entries.season)");
    if(rc!=SQLITE_OK) return rc;
    sqlite3_bind_text(q,1,coach,-1,SQLITE_STATIC);
    sqlite3_bind_int(q,2,opponent);
    if(mode!=MEMBER) sqlite3_bind_int64(q,3,now);
    rc=done(q);
    return rc==SQLITE_OK && !sqlite3_changes(db) ? SQLITE_NOTFOUND : rc;
}
static void rookie(Team *t, int slot)
{
    t->bot[slot].drive_and_training = SKIDS;
    t->bot[slot].magnet_and_training = STOCK_MAGNET;
}
static int freeze_finalists(sqlite3 *db, int season)
{
    sqlite3_stmt *q;
    int rc = prepare(db, &q,
                     "SELECT t.name,p.published,c.retired FROM league_table t JOIN coaches_v1 p ON "
                     "p.name=t.name JOIN active_clubs c ON c.id=t.id"
                     " WHERE t.season=? AND t.id>0 ORDER BY (3*w+d) DESC,(gf-ga) DESC,gf DESC,t.name "
                     "COLLATE NOCASE,t.id");
    if (rc != SQLITE_OK)
        return rc;
    sqlite3_bind_int(q, 1, season);
    int place = 0;
    while ((rc = sqlite3_step(q)) == SQLITE_ROW) {
        sqlite3_stmt *save;
        rc = prepare(db, &save, "INSERT INTO finalists(season,place,coach,team,retired,rules)"
                                " VALUES(?,?,?,?,?,?)");
        if (rc != SQLITE_OK)
            break;
        sqlite3_bind_int(save, 1, season);
        sqlite3_bind_int(save, 2, ++place);
        sqlite3_bind_value(save, 3, sqlite3_column_value(q, 0));
        sqlite3_bind_value(save, 4, sqlite3_column_value(q, 1));
        sqlite3_bind_value(save, 5, sqlite3_column_value(q, 2));
        sqlite3_bind_int(save, 6, RULESET);
        if ((rc = done(save)) != SQLITE_OK)
            break;
    }
    sqlite3_finalize(q);
    return rc == SQLITE_DONE ? SQLITE_OK : rc;
}
static int retire(sqlite3 *db, int season)
{
    sqlite3_stmt *entries;
    int rc = prepare(db, &entries, "SELECT club FROM entries JOIN active_clubs ON id=club WHERE season=? ORDER BY club");
    if (rc != SQLITE_OK)
        return rc;
    sqlite3_bind_int(entries, 1, season);
    while ((rc = sqlite3_step(entries)) == SQLITE_ROW) {
        int club = sqlite3_column_int(entries, 0);
        sqlite3_stmt *q;
        rc = prepare(db, &q,
                     "SELECT c.retired,p.draft,coalesce(c.cpu_team,p.published)"
                     " FROM clubs c LEFT JOIN coaches_v1 p ON p.name=c.coach WHERE c.id=?");
        if (rc != SQLITE_OK)
            break;
        sqlite3_bind_int(q, 1, club);
        rc = sqlite3_step(q);
        Team draft, published;
        int slot = 0;
        if (rc == SQLITE_ROW) {
            slot = sqlite3_column_int(q, 0) % SQUAD;
            rc = read_team(q, 2, &published, RULESET);
            if (rc == SQLITE_OK && club > 0)
                rc = read_team(q, 1, &draft, RULESET);
        }
        sqlite3_finalize(q);
        if (rc != SQLITE_OK)
            break;
        if (club > 0) {
            rookie(&published, slot);
            rookie(&draft, slot);
            rc = prepare(db, &q,
                         "UPDATE coaches_v1 SET draft=?,published=? WHERE name=(SELECT coach FROM clubs "
                         "WHERE id=?)");
            if (rc != SQLITE_OK)
                break;
            sqlite3_bind_blob(q, 1, &draft, sizeof draft, SQLITE_STATIC);
            sqlite3_bind_blob(q, 2, &published, sizeof published, SQLITE_STATIC);
            sqlite3_bind_int(q, 3, club);
            if ((rc = done(q)) != SQLITE_OK)
                break;
        }
        rc = prepare(db, &q,
                     "UPDATE clubs SET retired=retired+1 WHERE id=?");
        if (rc != SQLITE_OK)
            break;
        sqlite3_bind_int(q, 1, club);
        if ((rc = done(q)) != SQLITE_OK)
            break;
    }
    sqlite3_finalize(entries);
    return rc == SQLITE_DONE ? SQLITE_OK : rc;
}
int season_update_locked(sqlite3 *db, sqlite3_int64 now, Season *s)
{
    int rc = latest(db, s);
    int mode=network_mode(db);
    if(mode<0) return SQLITE_ERROR;
    if(mode==MEMBER) return rc;
    if (rc == SQLITE_OK && !s->id)
        rc = start_season(db, s, now);
    while (rc == SQLITE_OK && s->id) {
        rc = settle_openings(db,s,now);
        if(rc==SQLITE_OK) rc = settle(db, s->id, now);
        if (rc != SQLITE_OK || now < s->start + (sqlite3_int64)s->days*DAY_SECONDS)
            break;
        if(mode==HUB) rc = freeze_finalists(db, s->id);
        if (rc == SQLITE_OK)
            rc = retire(db, s->id);
        if (rc == SQLITE_OK)
            rc = exec(db,"INSERT INTO early_close SELECT id,start+days*86400 FROM seasons WHERE id=(SELECT max(id) FROM seasons)"
                         " AND NOT EXISTS(SELECT 1 FROM active_clubs WHERE id>0)");
        if (rc == SQLITE_OK)
            rc = start_season(db, s, s->start + (sqlite3_int64)s->days*DAY_SECONDS);
    }
    return rc;
}
/* The sysop holds a write transaction. Settle only this season's due games;
   a normal tick would qualify its teams if the clock had passed its end. */
int force_season_locked(sqlite3 *db,sqlite3_int64 now,int expected,bool cancel_cups)
{
    Season s;
    int mode=network_mode(db);
    if(mode!=HUB && mode!=STANDALONE) return SQLITE_AUTH;
    int rc=latest(db,&s);
    if(rc!=SQLITE_OK) return rc;
    if(!s.id || s.id!=expected) return SQLITE_NOTFOUND;
    rc=settle_openings(db,&s,now);
    if(rc==SQLITE_OK) rc=settle(db,s.id,now);
    if(rc==SQLITE_OK) rc=exec(db,
        "INSERT INTO training_floor SELECT g.season,c.id,(count(film)*3>=count(*))+(count(film)*3>=2*count(*))"
        " FROM live_games g JOIN active_clubs c ON c.id IN (g.home,g.away) WHERE c.id>0"
        " AND g.season=(SELECT max(id) FROM seasons) GROUP BY g.season,c.id"
        " ON CONFLICT(season,club) DO UPDATE SET earned=max(earned,excluded.earned);"
        "INSERT INTO void_games SELECT id FROM live_games WHERE film IS NULL AND season=(SELECT max(id) FROM seasons);"
        "DELETE FROM late_entries WHERE film IS NULL AND season=(SELECT max(id) FROM seasons);");
    sqlite3_stmt *q;
    if(rc==SQLITE_OK) rc=prepare(db,&q,"INSERT INTO early_close VALUES(?,?)");
    if(rc==SQLITE_OK) {
        sqlite3_bind_int(q,1,s.id);
        sqlite3_bind_int64(q,2,now);
        rc=done(q);
    }
    if(rc==SQLITE_OK && cancel_cups)
        rc=exec(db,"DELETE FROM finalists WHERE season NOT IN (SELECT season FROM net_final)");
    if(rc==SQLITE_OK) rc=retire(db,s.id);
    if(rc==SQLITE_OK) rc=start_season(db,&s,now);
    return rc;
}
/* Registration and every adjustment to the draw share the caller’s transaction. */
int admit_coach_locked(sqlite3 *db,const char *name,sqlite3_int64 now)
{
    Season season;
    int rc = season_update_locked(db,now,&season);
    if (rc != SQLITE_OK) return rc;
    sqlite3_stmt *q;
    rc = prepare(db,&q,"INSERT INTO clubs(coach) VALUES(?) ON CONFLICT(coach) DO NOTHING");
    if (rc != SQLITE_OK) return rc;
    sqlite3_bind_text(q,1,name,-1,SQLITE_STATIC);
    if ((rc = done(q)) != SQLITE_OK || !sqlite3_changes(db)) return rc;
    int club = (int)sqlite3_last_insert_rowid(db);
    if (!season.id) return start_season(db,&season,now);

    return expand_draw(db,season,club,now);
}
int season_tick(sqlite3 *db, sqlite3_int64 now, Season *s)
{
    int rc = exec(db, "BEGIN IMMEDIATE");
    if (rc != SQLITE_OK)
        return rc;
    rc = season_update_locked(db, now, s);
    if (rc == SQLITE_OK)
        rc = exec(db, "COMMIT");
    if (rc != SQLITE_OK)
        exec(db, "ROLLBACK");
    return rc;
}
int next_league_game(sqlite3 *db,const char *coach,sqlite3_int64 now,OrderGame *game)
{
    sqlite3_stmt *q;
    int rc=prepare(db,&q,"SELECT g.id,g.kickoff,p.id,coalesce(p.coach,p.cpu_name)"
        " FROM clubs c JOIN live_games g ON c.id IN (g.home,g.away)"
        " JOIN clubs p ON p.id=CASE c.id WHEN g.home THEN g.away ELSE g.home END"
        " WHERE c.coach=? AND g.film IS NULL AND g.kickoff>?2 ORDER BY g.kickoff,g.id LIMIT 1");
    if(rc!=SQLITE_OK) return rc;
    sqlite3_bind_text(q,1,coach,-1,SQLITE_STATIC);
    sqlite3_bind_int64(q,2,now);
    rc=sqlite3_step(q);
    if(rc==SQLITE_ROW) {
        game->id=sqlite3_column_int64(q,0);
        game->kickoff=sqlite3_column_int64(q,1);
        game->opponent=sqlite3_column_int(q,2);
        game->cpu=game->opponent<=0;
        sqlite3_snprintf(NAME_SIZE,game->name,"%s",sqlite3_column_text(q,3));
        rc=SQLITE_OK;
    } else if(rc==SQLITE_DONE) rc=SQLITE_NOTFOUND;
    sqlite3_finalize(q);
    return rc;
}
int roster_info(sqlite3 *db, const char *coach, int *retired, bool *playing)
{
    sqlite3_stmt *q;
    int rc = prepare(db, &q, "SELECT retired,EXISTS(SELECT 1 FROM entries WHERE club=clubs.id AND season=(SELECT max(id) FROM seasons)) FROM clubs WHERE coach=?");
    if (rc != SQLITE_OK)
        return rc;
    sqlite3_bind_text(q, 1, coach, -1, SQLITE_STATIC);
    rc = sqlite3_step(q);
    *playing = rc == SQLITE_ROW && sqlite3_column_int(q,1);
    *retired = rc == SQLITE_ROW ? sqlite3_column_int(q, 0) : 0;
    sqlite3_finalize(q);
    return rc == SQLITE_DONE || rc == SQLITE_ROW ? SQLITE_OK : rc;
}
int training_progress(sqlite3 *db, const char *coach, Training *p)
{
    /* All scheduled games settle before a season closes. Each past entry
       therefore earned two credits, including seasons completed offline. */
    sqlite3_stmt *q;
    int rc = prepare(db, &q,
        "WITH club AS (SELECT id FROM clubs WHERE coach=?), current AS (SELECT max(id) id FROM seasons)"
        " SELECT count(film),count(*),"
        " (SELECT coalesce(sum(CASE WHEN ec.season IS NULL THEN 2 ELSE coalesce(tf.earned,0) END),0) FROM entries e"
        " LEFT JOIN early_close ec ON ec.season=e.season LEFT JOIN training_floor tf ON tf.season=e.season AND tf.club=e.club,"
        " club,current WHERE e.club=club.id AND e.season<current.id),"
        " (SELECT count(*) FROM training_spent,club WHERE training_spent.club=club.id),"
        " coalesce((SELECT earned FROM training_floor,club,current WHERE training_floor.club=club.id AND training_floor.season=current.id),0)"
        " FROM live_games,club,current WHERE season=current.id AND (home=club.id OR away=club.id)");
    if (rc != SQLITE_OK) return rc;
    sqlite3_bind_text(q, 1, coach, -1, SQLITE_STATIC);
    rc = sqlite3_step(q);
    if (rc == SQLITE_ROW) {
        p->played = sqlite3_column_int(q, 0);
        p->scheduled = sqlite3_column_int(q, 1);
        p->first = (p->scheduled + 2) / 3;
        p->second = (2 * p->scheduled + 2) / 3;
        p->available = sqlite3_column_int(q, 2) - sqlite3_column_int(q, 3);
        int earned=p->scheduled ? (p->played>=p->first)+(p->played>=p->second) : 0;
        int floor=sqlite3_column_int(q,4);
        p->available+=earned>floor ? earned : floor;
        rc = SQLITE_OK;
    }
    sqlite3_finalize(q);
    return rc;
}

static int spend_training(sqlite3 *db, const char *coach, int unit, enum TrainingSkill skill, Team *updated)
{
    Training progress;
    int rc = training_progress(db, coach, &progress);
    if (rc != SQLITE_OK) return rc;
    if (progress.available < 1) return SQLITE_CONSTRAINT;
    sqlite3_stmt *q;
    rc = prepare(db, &q, "SELECT c.id,c.retired,p.draft FROM clubs c"
                         " JOIN coaches_v1 p ON p.name=c.coach WHERE c.coach=?");
    if (rc != SQLITE_OK) return rc;
    sqlite3_bind_text(q, 1, coach, -1, SQLITE_STATIC);
    rc = sqlite3_step(q);
    int club = 0, slot = (unit-1) % SQUAD;
    Team draft;
    if (rc == SQLITE_ROW) {
        club = sqlite3_column_int(q, 0);
        rc = unit_number(sqlite3_column_int(q, 1),slot) == unit ? SQLITE_OK : SQLITE_BUSY;
        if (rc == SQLITE_OK) rc = read_team(q, 2, &draft, RULESET);
    }
    sqlite3_finalize(q);
    if (rc != SQLITE_OK) return rc;
    int prerequisite = 0;
    if (skill == SIXTH_SLOT) prerequisite = FIFTH_SLOT;
    if (skill == OFF_READ_3) prerequisite = OFF_READ_2;
    if (skill == DEF_READ_3) prerequisite = DEF_READ_2;
    int learned=skills(&draft.bot[slot]);
    if((learned & prerequisite)!=prerequisite || (learned & skill)) return SQLITE_CONSTRAINT;
    rc = prepare(db, &q, "INSERT INTO training_spent(club,unit,skill) VALUES(?,?,?)");
    if (rc != SQLITE_OK) return rc;
    sqlite3_bind_int(q, 1, club);
    sqlite3_bind_int(q, 2, unit);
    sqlite3_bind_int(q, 3, skill);
    rc = done(q);
    if (rc != SQLITE_OK) return rc;
    teach(&draft.bot[slot],skill);
    rc = prepare(db, &q, "UPDATE coaches_v1 SET draft=? WHERE name=?");
    if (rc != SQLITE_OK) return rc;
    sqlite3_bind_blob(q, 1, &draft, sizeof draft, SQLITE_STATIC);
    sqlite3_bind_text(q, 2, coach, -1, SQLITE_STATIC);
    rc = done(q);
    if (rc == SQLITE_OK) *updated = draft;
    return rc;
}

int train_player(sqlite3 *db, const char *coach, int unit, enum TrainingSkill skill,
                 sqlite3_int64 now, Team *updated)
{
    if (unit < 1 || !(skill & TRAINING_MASK) || (skill & (skill-1))) return SQLITE_CONSTRAINT;
    int rc = exec(db, "BEGIN IMMEDIATE");
    if (rc != SQLITE_OK) return rc;
    Season current;
    Team draft;
    rc = season_update_locked(db, now, &current);
    if (rc == SQLITE_OK) rc = spend_training(db, coach, unit, skill, &draft);
    if (rc == SQLITE_OK) rc = exec(db, "COMMIT");
    if (rc == SQLITE_OK) *updated = draft;
    else exec(db, "ROLLBACK");
    return rc;
}

int season_standings(sqlite3 *db, int season, int offset, Standing rows[], int *count)
{
    sqlite3_stmt *q;
    int rc = prepare(db, &q,
                     "SELECT name,id<=0,w,d,l,gf,ga,w*3+d pts FROM league_table"
                     " WHERE season=? ORDER BY pts DESC,(gf-ga) DESC,gf DESC,name COLLATE NOCASE,id "
                     "LIMIT ? OFFSET ?");
    if (rc != SQLITE_OK)
        return rc;
    sqlite3_bind_int(q, 1, season);
    sqlite3_bind_int(q, 2, PAGE_ROWS + 1);
    sqlite3_bind_int(q, 3, offset);
    *count = 0;
    while ((rc = sqlite3_step(q)) == SQLITE_ROW) {
        Standing *r = &rows[(*count)++];
        sqlite3_snprintf(NAME_SIZE, r->name, "%s", sqlite3_column_text(q, 0));
        r->cpu = sqlite3_column_int(q, 1);
        r->won = sqlite3_column_int(q, 2);
        r->drawn = sqlite3_column_int(q, 3);
        r->lost = sqlite3_column_int(q, 4);
        r->gf = sqlite3_column_int(q, 5);
        r->ga = sqlite3_column_int(q, 6);
        r->pts = sqlite3_column_int(q, 7);
    }
    sqlite3_finalize(q);
    return rc == SQLITE_DONE ? SQLITE_OK : rc;
}
int season_games(sqlite3 *db, int season, int offset, char tab, GameListing rows[], int *count)
{
    sqlite3_stmt *q;
    const char *sql;
    if (tab == 'C')
        sql = "SELECT home,away,0,0,hg,ag,0,id,round,hp,ap,hboard,aboard FROM cup_games WHERE season=?"
              " ORDER BY id LIMIT ? OFFSET ?";
    else if (tab == 'F')
        sql = "SELECT home,away,hcpu,acpu,hg,ag,kickoff,film,round,hp,ap,hboard,aboard FROM ("
              " SELECT f.home,f.away,f.home_cpu hcpu,f.cpu acpu,coalesce(g.hg,x.hg) "
              "hg,coalesce(g.ag,x.ag) ag,g.kickoff,f.id film,"
              " 0 round,0 hp,0 ap,'' hboard,'' aboard FROM fixtures f LEFT JOIN season_games g ON "
              "g.film=f.id LEFT JOIN exhibition_scores x ON x.film=f.id WHERE f.season=?1"
              " AND NOT EXISTS(SELECT 1 FROM net_site JOIN cup_games cg ON cg.id=f.id)"
              " UNION ALL SELECT home,away,0,0,hg,ag,0,id,round,hp,ap,hboard,aboard FROM cup_games "
              "WHERE season=?1 AND EXISTS(SELECT 1 FROM net_site))"
              " WHERE ?1>=coalesce((SELECT max(id)-2 FROM seasons),1)"
              " ORDER BY (round>0) DESC,film DESC LIMIT ?2 OFFSET ?3";
    else
        sql = "SELECT coalesce(h.coach,h.cpu_name),coalesce(a.coach,a.cpu_name),h.id<=0,a.id<=0,"
              " g.hg,g.ag,g.kickoff,g.film,0,0,0,'','' FROM live_games g JOIN clubs h ON h.id=g.home"
              " JOIN clubs a ON a.id=g.away WHERE g.season=? ORDER BY kickoff,g.id LIMIT ? OFFSET ?";
    int rc = prepare(db, &q, sql);
    if (rc != SQLITE_OK)
        return rc;
    sqlite3_bind_int(q, 1, season);
    sqlite3_bind_int(q, 2, PAGE_ROWS + 1);
    sqlite3_bind_int(q, 3, offset);
    *count = 0;
    while ((rc = sqlite3_step(q)) == SQLITE_ROW) {
        GameListing *g = &rows[(*count)++];
        sqlite3_snprintf(NAME_SIZE, g->home, "%s", sqlite3_column_text(q, 0));
        sqlite3_snprintf(NAME_SIZE, g->away, "%s", sqlite3_column_text(q, 1));
        g->home_cpu = sqlite3_column_int(q, 2);
        g->away_cpu = sqlite3_column_int(q, 3);
        g->hg = sqlite3_column_int(q, 4);
        g->ag = sqlite3_column_int(q, 5);
        g->kickoff = sqlite3_column_int64(q, 6);
        g->film = sqlite3_column_int64(q, 7);
        g->round = sqlite3_column_int(q, 8);
        g->hp = sqlite3_column_int(q, 9);
        g->ap = sqlite3_column_int(q, 10);
        sqlite3_snprintf(NAME_SIZE, g->hboard, "%s", sqlite3_column_text(q, 11));
        sqlite3_snprintf(NAME_SIZE, g->aboard, "%s", sqlite3_column_text(q, 12));
    }
    sqlite3_finalize(q);
    return rc == SQLITE_DONE ? SQLITE_OK : rc;
}
