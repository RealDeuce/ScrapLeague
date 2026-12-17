#include "network.h"
#include "stats.h"
#include <string.h>
/* The FTN spool worker uses these SQLite functions to call the same C engine
   and transaction-aware league routines as the door. */
static void status(sqlite3_context *c,int rc)
{
    if(rc==SQLITE_OK) sqlite3_result_int(c,1);
    else sqlite3_result_error(c,sqlite3_errstr(rc),-1);
}
static void tick(sqlite3_context *c,int argc,sqlite3_value **v)
{
    Season s;
    status(c,season_update_locked(sqlite3_context_db_handle(c),sqlite3_value_int64(v[0]),&s));
}
static void admit(sqlite3_context *c,int argc,sqlite3_value **v)
{
    Team team;
    status(c,load_coach_at(sqlite3_context_db_handle(c),(const char*)sqlite3_value_text(v[0]),&team,sqlite3_value_int64(v[1])));
}
static bool lineup(sqlite3_value *v,Team *t)
{
    return decode_lineup(t,sqlite3_value_blob(v),sqlite3_value_bytes(v),RULESET);
}
static void pack(sqlite3_context *c,int argc,sqlite3_value **v)
{
    Team teams[2];
    Replay r;
    uint8_t film[FILM_MAX];
    if(!lineup(v[0],teams) || !lineup(v[1],teams+1)) { status(c,SQLITE_MISMATCH); return; }
    simulate(teams,(uint32_t)sqlite3_value_int64(v[2]),&r);
    size_t size=film_encode(&r,film);
    if(!size) { status(c,SQLITE_CORRUPT); return; }
    sqlite3_result_blob(c,film,(int)size,SQLITE_TRANSIENT);
}
static void statistics(sqlite3_context *c,int argc,sqlite3_value **v)
{
    Replay r;
    if(!film_decode(sqlite3_value_blob(v[0]),sqlite3_value_bytes(v[0]),&r)) {
        status(c,SQLITE_CORRUPT); return;
    }
    struct { uint8_t score[2]; MatchStats stats[BOTS]; } result;
    _Static_assert(sizeof result==2+5*BOTS,"wire stats layout");
    result.score[0]=r.turn[TURNS].score[0];
    result.score[1]=r.turn[TURNS].score[1];
    match_stats(&r,result.stats);
    sqlite3_result_blob(c,&result,sizeof result,SQLITE_TRANSIENT);
}
static void advance(sqlite3_context *c,int argc,sqlite3_value **v)
{
    Team team;
    int old=sqlite3_value_int(v[1]),next=sqlite3_value_int(v[2]);
    if(!lineup(v[0],&team) || old<0 || old>next) { status(c,SQLITE_MISMATCH); return; }
    for(int n=0;n<SQUAD && n<next-old;++n) {
        Robot *r=&team.bot[(old%SQUAD+n)%SQUAD];
        r->drive_and_training=SKIDS;
        r->magnet_and_training=STOCK_MAGNET;
    }
    sqlite3_result_blob(c,&team,sizeof team,SQLITE_TRANSIENT);
}
static void player_skills(sqlite3_context *c,int argc,sqlite3_value **v)
{
    Team t;
    int slot=sqlite3_value_int(v[1]);
    if(!lineup(v[0],&t) || slot<0 || slot>=SQUAD) { status(c,SQLITE_MISMATCH); return; }
    sqlite3_result_int(c,skills(&t.bot[slot]));
}
static void balance(sqlite3_context *c,int argc,sqlite3_value **v)
{
    Training training;
    int rc=training_progress(sqlite3_context_db_handle(c),(const char *)sqlite3_value_text(v[0]),&training);
    if(rc==SQLITE_OK) sqlite3_result_int(c,training.available);
    else status(c,rc);
}
static void welcome(sqlite3_context *c,int argc,sqlite3_value **v)
{
    int rc=choose_opening(sqlite3_context_db_handle(c),(const char*)sqlite3_value_text(v[0]),sqlite3_value_int(v[1]),sqlite3_value_int64(v[2]));
    status(c,rc==SQLITE_NOTFOUND ? SQLITE_OK : rc);
}
static void tally(sqlite3_context *c,int argc,sqlite3_value **v)
{
    MatchStats stats[SQUAD];
    if(sqlite3_value_bytes(v[5])!=sizeof stats) { status(c,SQLITE_MISMATCH); return; }
    memcpy(stats,sqlite3_value_blob(v[5]),sizeof stats);
    status(c,save_stats(sqlite3_context_db_handle(c),sqlite3_value_int(v[0]),
        (const char *)sqlite3_value_text(v[1]),(const char *)sqlite3_value_text(v[2]),
        sqlite3_value_int(v[3]),sqlite3_value_int(v[4]),stats));
}
int register_net_functions(sqlite3 *db)
{
    const struct { const char *name; int args; void (*fn)(sqlite3_context*,int,sqlite3_value**); } functions[]={
        {"sl_admit",2,admit},{"sl_tick",1,tick},{"sl_pack",3,pack},
        {"sl_stats",1,statistics},{"sl_advance",3,advance},{"sl_skills",2,player_skills},{"sl_balance",1,balance},
        {"sl_tally",6,tally},{"sl_welcome",3,welcome}
    };
    for(size_t i=0;i<sizeof functions/sizeof *functions;++i) {
        int rc=sqlite3_create_function(db,functions[i].name,functions[i].args,SQLITE_UTF8,NULL,functions[i].fn,NULL,NULL);
        if(rc!=SQLITE_OK) return rc;
    }
    return SQLITE_OK;
}
