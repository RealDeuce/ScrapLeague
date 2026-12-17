#include "network.h"
#include "profiles.h"
#include "names.h"
#include <time.h>
#include <string.h>

static int open_store(const char *path,sqlite3 **db,int flags)
{
    int rc = sqlite3_open_v2(path,db,flags,NULL);
    if (rc != SQLITE_OK) return rc;
    sqlite3_busy_timeout(*db,3000);
    if((default_league_filename(path) || default_league_filename(sqlite3_db_filename(*db,"main"))) &&
       network_mode(*db)>STANDALONE) return SQLITE_CANTOPEN;
    rc = sqlite3_exec(*db,
        "CREATE TABLE IF NOT EXISTS coaches_v1("
        " name TEXT PRIMARY KEY COLLATE NOCASE, draft BLOB NOT NULL, published BLOB NOT NULL);"
        "CREATE TABLE IF NOT EXISTS coach_books(coach TEXT COLLATE NOCASE NOT NULL,"
        " slot INTEGER NOT NULL CHECK(slot BETWEEN 1 AND 6),label TEXT NOT NULL,orders BLOB,"
        " PRIMARY KEY(coach,slot));"
        "CREATE UNIQUE INDEX IF NOT EXISTS active_book ON coach_books(coach) WHERE orders IS NULL;"
        "CREATE TABLE IF NOT EXISTS fixtures("
        " id INTEGER PRIMARY KEY, rules INTEGER NOT NULL, seed INTEGER NOT NULL,"
        " home TEXT NOT NULL COLLATE NOCASE, away TEXT NOT NULL COLLATE NOCASE,"
        " cpu INTEGER NOT NULL, left_team BLOB NOT NULL, right_team BLOB NOT NULL,"
        " season INTEGER NOT NULL DEFAULT 1,home_cpu INTEGER NOT NULL DEFAULT 0,"
        " home_retired INTEGER NOT NULL DEFAULT -1,away_retired INTEGER NOT NULL DEFAULT -1);",
        NULL,NULL,NULL);
    if (rc == SQLITE_OK) rc=network_schema(*db);
    if (rc == SQLITE_OK) rc=season_schema(*db);
    if (rc == SQLITE_OK) rc=team_name_schema(*db);
    return rc;
}
int open_league(const char *path,sqlite3 **db)
{
    return open_store(path,db,SQLITE_OPEN_READWRITE|SQLITE_OPEN_CREATE);
}
int open_existing_league(const char *path,sqlite3 **db)
{
    return open_store(path,db,SQLITE_OPEN_READWRITE);
}
int read_team(sqlite3_stmt *q, int col, Team *t, int rules)
{
    const void *data = sqlite3_column_blob(q,col);
    return decode_lineup(t,data,sqlite3_column_bytes(q,col),rules) ? SQLITE_OK : SQLITE_CORRUPT;
}
static int read_name(sqlite3_stmt *q, int col, char *name)
{
    const unsigned char *s = sqlite3_column_text(q,col);
    int len = sqlite3_column_bytes(q,col);
    if (!s || !len || len >= NAME_SIZE) return SQLITE_CORRUPT;
    memcpy(name,s,len+1);
    return SQLITE_OK;
}
static int finish_write(sqlite3_stmt *q)
{
    int rc = sqlite3_step(q);
    sqlite3_finalize(q);
    return rc == SQLITE_DONE ? SQLITE_OK : rc;
}
static int load_coach_locked(sqlite3 *db, const char *name, Team *t, sqlite3_int64 now)
{
    sqlite3_stmt *q;
    Team initial = starter(false);
    int rc = sqlite3_prepare_v2(db,"INSERT INTO coaches_v1(name,draft,published) SELECT ?1,?2,?2 WHERE NOT EXISTS(SELECT 1 FROM removed_teams WHERE team=?1)"
        " ON CONFLICT(name) DO NOTHING",-1,&q,NULL);
    if (rc != SQLITE_OK) return rc;
    sqlite3_bind_text(q,1,name,-1,SQLITE_STATIC);
    sqlite3_bind_blob(q,2,&initial,sizeof initial,SQLITE_STATIC);
    rc = finish_write(q);
    if (rc != SQLITE_OK) return rc;
    rc=sqlite3_prepare_v2(db,"SELECT 1 FROM removed_teams WHERE team=?",-1,&q,NULL);
    if(rc!=SQLITE_OK) return rc;
    sqlite3_bind_text(q,1,name,-1,SQLITE_STATIC);
    rc=sqlite3_step(q);
    sqlite3_finalize(q);
    if(rc!=SQLITE_DONE) return rc==SQLITE_ROW ? SQLITE_AUTH : rc;
    rc=SQLITE_OK;
    if (network_mode(db)!=MEMBER) rc = admit_coach_locked(db,name,now);
    if (rc != SQLITE_OK) return rc;
    rc=sqlite3_prepare_v2(db,"INSERT INTO coach_books SELECT ?1,1,'Default',NULL WHERE NOT EXISTS"
        " (SELECT 1 FROM coach_books WHERE coach=?1)",-1,&q,NULL);
    if(rc!=SQLITE_OK) return rc;
    sqlite3_bind_text(q,1,name,-1,SQLITE_STATIC);
    if((rc=finish_write(q))!=SQLITE_OK) return rc;
    rc = sqlite3_prepare_v2(db,"SELECT draft FROM coaches_v1 WHERE name=?",-1,&q,NULL);
    if (rc != SQLITE_OK) return rc;
    sqlite3_bind_text(q,1,name,-1,SQLITE_STATIC);
    rc = sqlite3_step(q);
    if (rc == SQLITE_ROW) rc = read_team(q,0,t,RULESET);
    sqlite3_finalize(q);
    return rc;
}
int load_coach_at(sqlite3 *db,const char *name,Team *t,sqlite3_int64 now)
{
    int rc = sqlite3_exec(db,"SAVEPOINT coach_join",NULL,NULL,NULL);
    if (rc != SQLITE_OK) return rc;
    rc = load_coach_locked(db,name,t,now);
    if (rc == SQLITE_OK) rc = sqlite3_exec(db,"RELEASE coach_join",NULL,NULL,NULL);
    if (rc != SQLITE_OK) sqlite3_exec(db,"ROLLBACK TO coach_join; RELEASE coach_join",NULL,NULL,NULL);
    return rc;
}
int load_coach(sqlite3 *db,const char *name,Team *t)
{
    return load_coach_at(db,name,t,time(NULL));
}
static int update_coach(sqlite3 *db, const char *name, const Team *old, const Team *next, bool publish)
{
    if (!valid_team(next)) return SQLITE_CONSTRAINT;
    for (int i = 0; i < SQUAD; ++i) {
        if (skills(&old->bot[i]) != skills(&next->bot[i])) return SQLITE_CONSTRAINT;
        for (int j = playbook_slots(&old->bot[i]); j < SLOTS; ++j)
            if (memcmp(&old->bot[i].rule[j], &next->bot[i].rule[j], sizeof(Rule))) return SQLITE_CONSTRAINT;
    }
    sqlite3_stmt *q;
    int rc = sqlite3_prepare_v2(db,publish
        ? "UPDATE coaches_v1 SET published=? WHERE name=? AND draft=?"
        : "UPDATE coaches_v1 SET draft=? WHERE name=? AND draft=?",-1,&q,NULL);
    if (rc != SQLITE_OK) return rc;
    sqlite3_bind_blob(q,1,next,sizeof *next,SQLITE_STATIC);
    sqlite3_bind_text(q,2,name,-1,SQLITE_STATIC);
    sqlite3_bind_blob(q,3,old,sizeof *old,SQLITE_STATIC);
    rc = finish_write(q);
    if (rc == SQLITE_OK && sqlite3_changes(db) == 0) return SQLITE_BUSY;
    return rc;
}
static int save_lineup(sqlite3 *db,const char *name,const Team *old,const Team *next,bool publish,int book)
{
    sqlite3_int64 now = time(NULL);
    Season season;
    int rc = sqlite3_exec(db,"BEGIN IMMEDIATE",NULL,NULL,NULL);
    if (rc != SQLITE_OK) return rc;
    rc = season_update_locked(db,now,&season);
    if(rc==SQLITE_OK && book) {
        BookList books;
        rc=list_books(db,name,&books);
        if(rc==SQLITE_OK && books.active!=book) rc=SQLITE_BUSY;
    }
    if (rc == SQLITE_OK) rc = update_coach(db,name,old,next,publish);
    if (rc == SQLITE_OK) rc = sqlite3_exec(db,"COMMIT",NULL,NULL,NULL);
    if (rc != SQLITE_OK) sqlite3_exec(db,"ROLLBACK",NULL,NULL,NULL);
    return rc;
}
int save_coach(sqlite3 *db,const char *name,const Team *old,const Team *next,bool publish)
{
    return save_lineup(db,name,old,next,publish,0);
}

int save_book_edit(sqlite3 *db,const char *coach,int active,const Team *old,const Team *next)
{
    if(active<1 || active>TEAM_BOOKS) return SQLITE_CONSTRAINT;
    return save_lineup(db,coach,old,next,false,active);
}

int list_books(sqlite3 *db,const char *coach,BookList *books)
{
    *books=(BookList){0};
    sqlite3_stmt *q;
    int rc=sqlite3_prepare_v2(db,"SELECT slot,label,orders IS NULL FROM coach_books WHERE coach=?",-1,&q,NULL);
    if(rc!=SQLITE_OK) return rc;
    sqlite3_bind_text(q,1,coach,-1,SQLITE_STATIC);
    while((rc=sqlite3_step(q))==SQLITE_ROW) {
        int slot=sqlite3_column_int(q,0);
        if(slot<1 || slot>TEAM_BOOKS) { rc=SQLITE_CORRUPT; break; }
        rc=read_name(q,1,books->label[slot-1]);
        if(rc!=SQLITE_OK) break;
        if(sqlite3_column_int(q,2)) books->active=slot;
    }
    sqlite3_finalize(q);
    return rc==SQLITE_DONE ? (books->active ? SQLITE_OK : SQLITE_NOTFOUND) : rc;
}

/* The active book lives in the workshop draft. Shelved books contain only
   tactics, so returning to one cannot roll back a refit, purchase or retirement. */
typedef struct { Point home; Rule rule[SLOTS]; } RobotOrders;
static int switch_book(sqlite3 *db,const char *coach,int active,int slot,const char *label)
{
    sqlite3_stmt *q;
    int rc=sqlite3_prepare_v2(db,"SELECT c.draft,b.slot,b.orders FROM coaches_v1 c"
        " JOIN coach_books a ON a.coach=c.name AND a.orders IS NULL AND a.slot=?2"
        " LEFT JOIN coach_books b ON b.coach=c.name AND b.slot=?3 WHERE c.name=?1",-1,&q,NULL);
    if(rc!=SQLITE_OK) return rc;
    sqlite3_bind_text(q,1,coach,-1,SQLITE_STATIC);
    sqlite3_bind_int(q,2,active);
    sqlite3_bind_int(q,3,slot);
    Team draft;
    RobotOrders outgoing[SQUAD],incoming[SQUAD];
    rc=sqlite3_step(q);
    if(rc==SQLITE_ROW) {
        bool empty=sqlite3_column_type(q,1)==SQLITE_NULL;
        rc=read_team(q,0,&draft,RULESET);
        if(rc==SQLITE_OK && empty!=(label!=NULL)) rc=SQLITE_BUSY;
        if(rc==SQLITE_OK && !empty && active!=slot) {
            if(sqlite3_column_bytes(q,2)!=(int)sizeof incoming) rc=SQLITE_CORRUPT;
            else memcpy(incoming,sqlite3_column_blob(q,2),sizeof incoming);
        }
    } else if(rc==SQLITE_DONE) rc=SQLITE_BUSY;
    sqlite3_finalize(q);
    if(rc!=SQLITE_OK || active==slot) return rc;

    for(int i=0;i<SQUAD;++i) {
        Robot *r=&draft.bot[i];
        outgoing[i].home=r->home;
        memcpy(outgoing[i].rule,r->rule,sizeof r->rule);
        if(!label) {
            r->home=incoming[i].home;
            memcpy(r->rule,incoming[i].rule,sizeof r->rule);
        }
    }
    if(!valid_team(&draft)) return SQLITE_CORRUPT;
    rc=sqlite3_prepare_v2(db,"UPDATE coach_books SET orders=? WHERE coach=? AND slot=?",-1,&q,NULL);
    if(rc!=SQLITE_OK) return rc;
    sqlite3_bind_blob(q,1,outgoing,sizeof outgoing,SQLITE_STATIC);
    sqlite3_bind_text(q,2,coach,-1,SQLITE_STATIC);
    sqlite3_bind_int(q,3,active);
    if((rc=finish_write(q))!=SQLITE_OK) return rc;

    rc=sqlite3_prepare_v2(db,label ? "INSERT INTO coach_books VALUES(?1,?2,?3,NULL)" :
        "UPDATE coach_books SET orders=NULL WHERE coach=?1 AND slot=?2",-1,&q,NULL);
    if(rc!=SQLITE_OK) return rc;
    sqlite3_bind_text(q,1,coach,-1,SQLITE_STATIC);
    sqlite3_bind_int(q,2,slot);
    if(label) sqlite3_bind_text(q,3,label,-1,SQLITE_STATIC);
    if((rc=finish_write(q))!=SQLITE_OK || label) return rc;
    rc=sqlite3_prepare_v2(db,"UPDATE coaches_v1 SET draft=? WHERE name=?",-1,&q,NULL);
    if(rc!=SQLITE_OK) return rc;
    sqlite3_bind_blob(q,1,&draft,sizeof draft,SQLITE_STATIC);
    sqlite3_bind_text(q,2,coach,-1,SQLITE_STATIC);
    return finish_write(q);
}

int select_book(sqlite3 *db,const char *coach,int active,int slot,const char *new_name)
{
    if(slot<1 || slot>TEAM_BOOKS || (new_name && !valid_label(new_name))) return SQLITE_CONSTRAINT;
    int rc=sqlite3_exec(db,"BEGIN IMMEDIATE",NULL,NULL,NULL);
    if(rc!=SQLITE_OK) return rc;
    Season season;
    rc=season_update_locked(db,time(NULL),&season);
    if(rc==SQLITE_OK) rc=switch_book(db,coach,active,slot,new_name);
    if(rc==SQLITE_OK) rc=sqlite3_exec(db,"COMMIT",NULL,NULL,NULL);
    if(rc!=SQLITE_OK) sqlite3_exec(db,"ROLLBACK",NULL,NULL,NULL);
    return rc;
}

static int change_book_label(sqlite3 *db,const char *sql,const char *coach,int slot,const char *label)
{
    if(slot<1 || slot>TEAM_BOOKS || !valid_label(label)) return SQLITE_CONSTRAINT;
    sqlite3_stmt *q;
    int rc=sqlite3_prepare_v2(db,sql,-1,&q,NULL);
    if(rc!=SQLITE_OK) return rc;
    sqlite3_bind_text(q,1,coach,-1,SQLITE_STATIC);
    sqlite3_bind_int(q,2,slot);
    sqlite3_bind_text(q,3,label,-1,SQLITE_STATIC);
    rc=finish_write(q);
    return rc==SQLITE_OK && !sqlite3_changes(db) ? SQLITE_BUSY : rc;
}

int rename_book(sqlite3 *db,const char *coach,int active,const char *label)
{
    return change_book_label(db,"UPDATE coach_books SET label=?3 WHERE coach=?1 AND slot=?2 AND orders IS NULL",
        coach,active,label);
}

int clear_book(sqlite3 *db,const char *coach,int slot,const char *expected_label)
{
    return change_book_label(db,"DELETE FROM coach_books WHERE coach=?1 AND slot=?2 AND label=?3 AND orders IS NOT NULL",
        coach,slot,expected_label);
}

int record_fixture(sqlite3 *db, const Fixture *m)
{
    if (m->rules != RULESET || !valid_team(&m->team[0]) || !valid_team(&m->team[1]))
        return SQLITE_CONSTRAINT;
    sqlite3_stmt *q;
    int rc = sqlite3_prepare_v2(db,"INSERT INTO fixtures(rules, seed, home, away, cpu,"
        " left_team,right_team,home_cpu,home_retired,away_retired,season) VALUES(?,?,?,?,?,?,?,?,?,?,coalesce((SELECT max(id) FROM seasons),1))",-1,&q,NULL);
    if (rc != SQLITE_OK) return rc;
    sqlite3_bind_int(q,1,m->rules);
    sqlite3_bind_int64(q,2,m->seed);
    sqlite3_bind_text(q,3,m->name[0],-1,SQLITE_STATIC);
    sqlite3_bind_text(q,4,m->name[1],-1,SQLITE_STATIC);
    sqlite3_bind_int(q,5,m->computer);
    sqlite3_bind_int(q,8,m->home_cpu);
    sqlite3_bind_int(q,9,m->retired[0]);
    sqlite3_bind_int(q,10,m->retired[1]);
    for (int i = 0; i < 2; ++i)
        sqlite3_bind_blob(q,6+i,&m->team[i],sizeof m->team[i],SQLITE_STATIC);
    return finish_write(q);
}
static int read_fixture(sqlite3_stmt *q,Fixture *m)
{
    int rc = sqlite3_step(q);
    if (rc == SQLITE_ROW) {
        m->retired[0]=sqlite3_column_int(q,8);
        m->retired[1]=sqlite3_column_int(q,9);
        m->home_cpu = sqlite3_column_int(q,7) != 0;
        m->rules = sqlite3_column_int(q,0);
        rc = m->rules == RULESET ? SQLITE_OK : SQLITE_MISMATCH;
        m->seed = (uint32_t)sqlite3_column_int64(q,1);
        m->computer = sqlite3_column_int(q,4) != 0;
        for (int i = 0; i < 2 && rc == SQLITE_OK; ++i) {
            rc = read_name(q,2+i,m->name[i]);
            if (rc == SQLITE_OK) rc = read_team(q,5+i,&m->team[i],m->rules);
        }
    } else if (rc == SQLITE_DONE) rc = SQLITE_NOTFOUND;
    sqlite3_finalize(q);
    return rc;
}

#define FILMS "SELECT rules,seed,home,away,cpu,left_team,right_team,home_cpu,home_retired,away_retired FROM fixtures " \
              "WHERE season>=coalesce((SELECT max(id)-2 FROM seasons),1) "
int fixture_film(sqlite3 *db,sqlite3_int64 id,Fixture *m)
{
    sqlite3_stmt *q;
    int rc = sqlite3_prepare_v2(db,FILMS "AND id=?",-1,&q,NULL);
    if (rc != SQLITE_OK) return rc;
    sqlite3_bind_int64(q,1,id);
    return read_fixture(q,m);
}
int latest_fixture(sqlite3 *db,const char *coach,Fixture *m)
{
    sqlite3_stmt *q;
    int rc = sqlite3_prepare_v2(db,FILMS "AND ((home_cpu=0 AND home=?1) OR (cpu=0 AND away=?1))"
        " ORDER BY id DESC LIMIT 1",-1,&q,NULL);
    if (rc != SQLITE_OK) return rc;
    sqlite3_bind_text(q,1,coach,-1,SQLITE_STATIC);
    return read_fixture(q,m);
}

static int score_exhibition(sqlite3 *db,sqlite3_int64 id,const Fixture *m)
{
    Replay r;
    simulate(m->team,m->seed,&r);
    if(network_mode(db)==HUB) {
        int rc=network_store_replay(db,id,0,&r);
        if(rc!=SQLITE_OK) return rc;
    }
    sqlite3_stmt *q;
    int rc=sqlite3_prepare_v2(db,"INSERT INTO exhibition_scores VALUES(?,?,?)",-1,&q,NULL);
    if(rc!=SQLITE_OK) return rc;
    sqlite3_bind_int64(q,1,id);
    sqlite3_bind_int(q,2,r.turn[TURNS].score[0]);
    sqlite3_bind_int(q,3,r.turn[TURNS].score[1]);
    return finish_write(q);
}
int record_exhibition(sqlite3 *db,const Fixture *m)
{
    int rc=record_fixture(db,m);
    return rc==SQLITE_OK ? score_exhibition(db,sqlite3_last_insert_rowid(db),m) : rc;
}
