#include "network.h"
#include "computer.h"
#include <string.h>
#include <time.h>

int network_schema(sqlite3 *db)
{
    return sqlite3_exec(db,
        "CREATE TABLE IF NOT EXISTS removed_teams(team TEXT PRIMARY KEY COLLATE NOCASE,banned INTEGER NOT NULL);"
        "CREATE TABLE IF NOT EXISTS net_channel(id TEXT PRIMARY KEY);"
        "CREATE TABLE IF NOT EXISTS net_site(local TEXT PRIMARY KEY,hub TEXT NOT NULL);"
        "CREATE TABLE IF NOT EXISTS net_login(login TEXT PRIMARY KEY COLLATE NOCASE,team TEXT UNIQUE,"
        " last_team BLOB,last_names INTEGER,last_retired INTEGER,rev INTEGER NOT NULL DEFAULT 0);"
        "CREATE TABLE IF NOT EXISTS net_final(season INTEGER PRIMARY KEY,film INTEGER UNIQUE NOT NULL);"
        "CREATE TABLE IF NOT EXISTS net_jobs(id INTEGER PRIMARY KEY AUTOINCREMENT,kind TEXT,team TEXT,"
        " rev INTEGER,lineup BLOB,retired INTEGER,practice_opponent TEXT,welcome_opponent INTEGER,game INTEGER);"
        "CREATE TABLE IF NOT EXISTS net_job_skills(job INTEGER,unit INTEGER,skill INTEGER,PRIMARY KEY(job,unit,skill));"
        "CREATE TABLE IF NOT EXISTS net_published_skills(team TEXT,unit INTEGER,skill INTEGER,PRIMARY KEY(team,unit,skill));"
        "CREATE TRIGGER IF NOT EXISTS net_snapshot AFTER INSERT ON net_jobs BEGIN"
        " INSERT INTO net_job_skills SELECT new.id,unit,skill FROM training_spent JOIN clubs ON club=clubs.id"
        " WHERE coach=new.team;"
        " DELETE FROM net_published_skills WHERE team=new.team AND new.kind IN ('join','config');"
        " INSERT INTO net_published_skills SELECT new.team,unit,skill FROM net_job_skills"
        " WHERE job=new.id AND new.kind IN ('join','config'); END;"
        "CREATE TRIGGER IF NOT EXISTS net_clean_job AFTER DELETE ON net_jobs BEGIN"
        " DELETE FROM net_job_skills WHERE job=old.id; END;"
        "CREATE INDEX IF NOT EXISTS net_game_by_team ON net_jobs(team);"
        "CREATE TABLE IF NOT EXISTS net_film(id INTEGER PRIMARY KEY,game INTEGER,data BLOB,hg INTEGER,ag INTEGER);"
        "CREATE UNIQUE INDEX IF NOT EXISTS net_game_film ON net_film(game) WHERE game IS NOT NULL;",
        NULL,NULL,NULL);
}
int network_mode(sqlite3 *db)
{
    sqlite3_stmt *q;
    int rc=sqlite3_prepare_v2(db,"SELECT CASE WHEN local=hub THEN 1 ELSE 2 END FROM net_site",-1,&q,NULL);
    if(rc!=SQLITE_OK) return -1;
    rc=sqlite3_step(q);
    int mode=rc==SQLITE_ROW ? sqlite3_column_int(q,0) : rc==SQLITE_DONE ? STANDALONE : -1;
    sqlite3_finalize(q);
    return mode;
}
static int keyed(sqlite3 *db,const char *sql,const char *key)
{
    sqlite3_stmt *q;
    int rc=sqlite3_prepare_v2(db,sql,-1,&q,NULL);
    if(rc!=SQLITE_OK) return rc;
    sqlite3_bind_text(q,1,key,-1,SQLITE_STATIC);
    rc=sqlite3_step(q);
    sqlite3_finalize(q);
    return rc==SQLITE_DONE ? SQLITE_OK : rc;
}
int network_identity(sqlite3 *db,const char *login,char key[NAME_SIZE])
{
    int rc=keyed(db,"INSERT INTO net_login(login,team) VALUES(?,lower(hex(randomblob(16))))"
        " ON CONFLICT(login) DO UPDATE SET team=excluded.team,last_team=NULL,last_names=NULL,last_retired=NULL,rev=0"
        " WHERE EXISTS(SELECT 1 FROM removed_teams WHERE team=net_login.team AND banned=0)",login);
    if(rc!=SQLITE_OK) return rc;
    sqlite3_stmt *q;
    rc=sqlite3_prepare_v2(db,"SELECT team FROM net_login WHERE login=?",-1,&q,NULL);
    if(rc!=SQLITE_OK) return rc;
    sqlite3_bind_text(q,1,login,-1,SQLITE_STATIC);
    rc=sqlite3_step(q);
    if(rc==SQLITE_ROW) sqlite3_snprintf(NAME_SIZE,key,"%s",sqlite3_column_text(q,0));
    sqlite3_finalize(q);
    return rc==SQLITE_ROW ? SQLITE_OK : rc;
}
/* The schedule uses these rows only to recognize active coaches. Kickoff
   always reads the club's single published lineup. */
static int note_submission(sqlite3 *db,const char *key,sqlite3_int64 now,sqlite3_int64 job)
{
    OrderGame game;
    int rc=next_league_game(db,key,now,&game);
    if(rc==SQLITE_NOTFOUND) return SQLITE_OK;
    if(rc!=SQLITE_OK || game.kickoff>now+DAY_SECONDS) return rc;
    sqlite3_stmt *q;
    rc=sqlite3_prepare_v2(db,"INSERT OR IGNORE INTO game_orders(game,club) SELECT ?,id FROM clubs WHERE coach=?",-1,&q,NULL);
    if(rc!=SQLITE_OK) return rc;
    sqlite3_bind_int64(q,1,game.id);
    sqlite3_bind_text(q,2,key,-1,SQLITE_STATIC);
    rc=sqlite3_step(q);
    sqlite3_finalize(q);
    if(rc!=SQLITE_DONE) return rc;
    if(!job) return SQLITE_OK;
    rc=sqlite3_prepare_v2(db,"UPDATE net_jobs SET game=? WHERE id=?",-1,&q,NULL);
    if(rc!=SQLITE_OK) return rc;
    sqlite3_bind_int64(q,1,game.id);
    sqlite3_bind_int64(q,2,job);
    rc=sqlite3_step(q);
    sqlite3_finalize(q);
    return rc==SQLITE_DONE ? SQLITE_OK : rc;
}

static int send_network_lineup(sqlite3 *db,const char *key,enum Submission action,sqlite3_int64 now,int mode)
{
    sqlite3_stmt *q;
    int rc=sqlite3_prepare_v2(db,action==REGISTER_TEAM ?
        "INSERT INTO net_jobs(kind,team,rev,lineup,retired) SELECT 'join',team,rev+1,draft,coalesce(retired,0)"
        " FROM net_login JOIN coaches_v1 ON name=team LEFT JOIN clubs ON coach=team WHERE team=?1 AND (rev=0 OR last_names IS NULL)"
        " AND EXISTS(SELECT 1 FROM team_claims WHERE account=team)" :
        "INSERT INTO net_jobs(kind,team,rev,lineup,retired) SELECT 'config',team,rev+1,draft,coalesce(retired,0)"
        " FROM net_login JOIN coaches_v1 ON name=team LEFT JOIN clubs ON coach=team WHERE team=?1"
        " AND EXISTS(SELECT 1 FROM team_claims WHERE account=team)"
        " AND (?2 OR last_team IS NOT draft OR last_retired IS NOT coalesce(retired,0) OR last_names IS NOT"
        " (SELECT count(*) FROM names WHERE board='' AND account=team))",-1,&q,NULL);
    if(rc!=SQLITE_OK) return rc;
    sqlite3_bind_text(q,1,key,-1,SQLITE_STATIC);
    if(action!=REGISTER_TEAM) sqlite3_bind_int(q,2,action==SEND_LINEUP);
    rc=sqlite3_step(q);
    sqlite3_finalize(q);
    if(rc!=SQLITE_DONE) return rc;
    if(!sqlite3_changes(db)) return action==SEND_LINEUP ? SQLITE_NOTFOUND : SQLITE_OK;
    sqlite3_int64 job=sqlite3_last_insert_rowid(db);
    rc=keyed(db,"UPDATE net_login SET rev=rev+1,last_team=(SELECT draft FROM coaches_v1 WHERE name=team),"
        "last_retired=coalesce((SELECT retired FROM clubs WHERE coach=team),0),"
        "last_names=(SELECT count(*) FROM names WHERE board='' AND account=team) WHERE team=?",key);
    if(rc==SQLITE_OK) rc=keyed(db,"UPDATE coaches_v1 SET published=draft WHERE name=?",key);
    if(rc==SQLITE_OK && action!=REGISTER_TEAM) rc=note_submission(db,key,now,job);
    if(rc==SQLITE_OK && mode==HUB) rc=keyed(db,"DELETE FROM net_jobs WHERE kind IN ('join','config') AND team=?",key);
    return rc;
}
int submit_lineup(sqlite3 *db,const char *key,enum Submission action,sqlite3_int64 now)
{
    int rc=sqlite3_exec(db,"BEGIN IMMEDIATE",NULL,NULL,NULL);
    if(rc!=SQLITE_OK) return rc;
    Season s;
    rc=season_update_locked(db,now,&s);
    if(rc==SQLITE_OK) {
        int mode=network_mode(db);
        if(mode==STANDALONE) {
            rc=keyed(db,action==SEND_CHANGES ?
                "UPDATE coaches_v1 SET published=draft WHERE name=? AND published IS NOT draft" :
                "UPDATE coaches_v1 SET published=draft WHERE name=?",key);
            if(rc==SQLITE_OK && sqlite3_changes(db)) rc=note_submission(db,key,now,0);
        } else if(mode<0) rc=SQLITE_ERROR;
        else rc=send_network_lineup(db,key,action,now,mode);
    }
    if(rc==SQLITE_OK) rc=sqlite3_exec(db,"COMMIT",NULL,NULL,NULL);
    if(rc!=SQLITE_OK) sqlite3_exec(db,"ROLLBACK",NULL,NULL,NULL);
    return rc;
}
int network_practice(sqlite3 *db,const char *key,int opponent)
{
    if(opponent<0 || opponent>=COMPUTER_TEAMS) return SQLITE_CONSTRAINT;
    sqlite3_stmt *q;
    int rc=sqlite3_prepare_v2(db,"INSERT INTO net_jobs(kind,team,lineup,retired,practice_opponent)"
        " SELECT 'play',name,draft,coalesce(retired,0),?2 FROM coaches_v1 LEFT JOIN clubs ON coach=name WHERE name=?1",-1,&q,NULL);
    if(rc!=SQLITE_OK) return rc;
    sqlite3_bind_text(q,1,key,-1,SQLITE_STATIC);
    sqlite3_bind_text(q,2,computer_accounts[opponent],-1,SQLITE_STATIC);
    rc=sqlite3_step(q);
    sqlite3_finalize(q);
    return rc==SQLITE_DONE ? SQLITE_OK : rc;
}
int network_store_replay(sqlite3 *db,sqlite3_int64 id,sqlite3_int64 game,const Replay *r)
{
    uint8_t film[FILM_MAX];
    size_t size=film_encode(r,film);
    if(!size) return SQLITE_CORRUPT;
    sqlite3_stmt *q;
    int rc=sqlite3_prepare_v2(db,"INSERT INTO net_film VALUES(?,?,?,?,?)",-1,&q,NULL);
    if(rc!=SQLITE_OK) return rc;
    sqlite3_bind_int64(q,1,id);
    if(game) sqlite3_bind_int64(q,2,game);
    sqlite3_bind_blob(q,3,film,(int)size,SQLITE_STATIC);
    sqlite3_bind_int(q,4,r->turn[TURNS].score[0]);
    sqlite3_bind_int(q,5,r->turn[TURNS].score[1]);
    rc=sqlite3_step(q);
    sqlite3_finalize(q);
    return rc==SQLITE_DONE ? SQLITE_OK : rc;
}
int network_replay(sqlite3 *db,sqlite3_int64 id,const char *viewer,Fixture *m,Replay *r,bool mine[2])
{
    sqlite3_stmt *q;
    int rc=sqlite3_prepare_v2(db,"SELECT rules,seed,home,away,home_cpu,cpu,home_retired,away_retired,"
        "left_team,right_team,data FROM fixtures JOIN net_film USING(id) WHERE id=? AND season>=(SELECT max(id)-2 FROM seasons)",-1,&q,NULL);
    if(rc!=SQLITE_OK) return rc;
    sqlite3_bind_int64(q,1,id);
    rc=sqlite3_step(q);
    if(rc==SQLITE_ROW) {
        m->rules=sqlite3_column_int(q,0);
        m->seed=(uint32_t)sqlite3_column_int64(q,1);
        m->home_cpu=sqlite3_column_int(q,4);
        m->computer=sqlite3_column_int(q,5);
        rc=m->rules==RULESET &&
            film_decode(sqlite3_column_blob(q,10),sqlite3_column_bytes(q,10),r) ? SQLITE_OK : SQLITE_CORRUPT;
        for(int s=0;s<2 && rc==SQLITE_OK;++s) {
            sqlite3_snprintf(NAME_SIZE,m->name[s],"%s",sqlite3_column_text(q,2+s));
            m->retired[s]=sqlite3_column_int(q,6+s);
            mine[s]=!sqlite3_stricmp(viewer,m->name[s]) && !(s ? m->computer : m->home_cpu);
            if(mine[s]) {
                rc=read_team(q,8+s,&m->team[s],RULESET);
                if(rc==SQLITE_OK) cup_trace(m,r,s);
            }
        }
    } else if(rc==SQLITE_DONE) rc=SQLITE_NOTFOUND;
    sqlite3_finalize(q);
    return rc;
}
