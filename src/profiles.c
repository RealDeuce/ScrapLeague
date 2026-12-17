#include "profiles.h"
#include "network.h"
#include <stdlib.h>
#include <string.h>

/* Store paths inside the BBS directory relative to its SQLite file. A
   Windows drive letter and a Linux mount point can name the same share. */
static int folder_length(const char *filename)
{
    const char *end=strrchr(filename,'/');
#ifdef _WIN32
    const char *backslash=strrchr(filename,'\\');
    if(backslash && (!end || backslash>end)) end=backslash;
#endif
    return end ? (int)(end-filename+1) : 0;
}

static void stored_path(sqlite3_context *ctx,int argc,sqlite3_value **args)
{
    (void)argc;
    const char *filename=sqlite3_db_filename(sqlite3_context_db_handle(ctx),"main");
    int n=folder_length(filename);
    const char *path=(const char *)sqlite3_value_text(args[0]);
    if(!path) { sqlite3_result_error_nomem(ctx); return; }
#ifdef _WIN32
    bool inside=n && sqlite3_strnicmp(path,filename,n-1)==0;
#else
    bool inside=n && strncmp(path,filename,n-1)==0;
#endif
    if(inside && !path[n-1]) {
        sqlite3_result_text(ctx,".",-1,SQLITE_STATIC);
        return;
    }
    if(!inside || path[n-1]!=filename[n-1]) {
        sqlite3_result_value(ctx,args[0]);
        return;
    }
    char *relative=sqlite3_mprintf("%s",path[n] ? path+n : ".");
    if(!relative) { sqlite3_result_error_nomem(ctx); return; }
#ifdef _WIN32
    for(char *p=relative;*p;++p) if(*p=='\\') *p='/';
#endif
    sqlite3_result_text(ctx,relative,-1,sqlite3_free);
}

static void local_path(sqlite3_context *ctx,int argc,sqlite3_value **args)
{
    (void)argc;
    const char *path=(const char *)sqlite3_value_text(args[0]);
    if(!path) { sqlite3_result_error_nomem(ctx); return; }
    if(*path=='/' || *path=='\\' || (*path && path[1]==':')) {
        sqlite3_result_value(ctx,args[0]);
        return;
    }
    const char *filename=sqlite3_db_filename(sqlite3_context_db_handle(ctx),"main");
    int n=folder_length(filename);
    char *resolved=sqlite3_mprintf("%.*s%s",n,filename,path);
    if(!resolved) { sqlite3_result_error_nomem(ctx); return; }
#ifdef _WIN32
    for(char *p=resolved+n;*p;++p) if(*p=='/') *p='\\';
#endif
    sqlite3_result_text(ctx,resolved,-1,sqlite3_free);
}

int open_directory(sqlite3 **db)
{
    const char *path=getenv("SCRAP_LEAGUE_CONFIG");
    int rc=sqlite3_open(path && *path ? path : "scrap-sysop.db",db);
    if(rc!=SQLITE_OK) return rc;
    sqlite3_busy_timeout(*db,5000);
    rc=sqlite3_create_function(*db,"stored_path",1,SQLITE_UTF8,NULL,stored_path,NULL,NULL);
    if(rc==SQLITE_OK) rc=sqlite3_create_function(*db,"local_path",1,SQLITE_UTF8,NULL,local_path,NULL,NULL);
    if(rc!=SQLITE_OK) return rc;
    return sqlite3_exec(*db,
        "CREATE TABLE IF NOT EXISTS leagues(name TEXT PRIMARY KEY COLLATE NOCASE,path TEXT UNIQUE NOT NULL);"
        "CREATE TABLE IF NOT EXISTS routes(path TEXT PRIMARY KEY,local TEXT,hub TEXT,channel TEXT);"
        "CREATE TABLE IF NOT EXISTS ftn_settings(id INTEGER PRIMARY KEY CHECK(id=1),inbound TEXT NOT NULL,outbound TEXT NOT NULL,netmail TEXT,"
        " direct INTEGER NOT NULL CHECK(direct IN (0,1)),mailer TEXT NOT NULL CHECK(mailer IN ('FRONTDOOR','BINKLEY','NONE')),"
        " CHECK(netmail IS NOT NULL OR (direct=1 AND mailer='NONE')));"
        "CREATE TABLE IF NOT EXISTS bans(login TEXT PRIMARY KEY COLLATE NOCASE);"
        "CREATE TABLE IF NOT EXISTS removals(login TEXT COLLATE NOCASE,path TEXT,PRIMARY KEY(login,path));",
        NULL,NULL,NULL);
}

int remember_route(sqlite3 *directory,sqlite3 *league)
{
    sqlite3_stmt *site=NULL,*route=NULL;
    int rc=sqlite3_prepare_v2(league,"SELECT local,hub,(SELECT id FROM net_channel) FROM net_site",-1,&site,NULL);
    if(rc==SQLITE_OK) rc=sqlite3_step(site);
    if(rc==SQLITE_ROW) {
        rc=sqlite3_prepare_v2(directory,"INSERT INTO routes VALUES(stored_path(?),?,?,?) ON CONFLICT(path) DO UPDATE SET"
            " local=excluded.local,hub=excluded.hub,channel=excluded.channel WHERE local IS NOT excluded.local"
            " OR hub IS NOT excluded.hub OR channel IS NOT excluded.channel",-1,&route,NULL);
        if(rc==SQLITE_OK) {
            sqlite3_bind_text(route,1,sqlite3_db_filename(league,"main"),-1,SQLITE_STATIC);
            for(int i=0;i<3;++i) sqlite3_bind_value(route,i+2,sqlite3_column_value(site,i));
            rc=sqlite3_step(route);
        }
    }
    sqlite3_finalize(route);
    sqlite3_finalize(site);
    return rc==SQLITE_DONE ? SQLITE_OK : rc;
}

/* Also include databases opened by an existing environment-based launcher in
   a board-wide removal. The path disambiguates multiple unnamed launchers. */
static int remember_league(sqlite3 *directory,const char *path)
{
    sqlite3_stmt *q;
    int rc=sqlite3_prepare_v2(directory,"INSERT OR IGNORE INTO leagues(name,path) "
        "SELECT CASE WHEN EXISTS(SELECT 1 FROM leagues WHERE name='default') THEN stored_path(?1) ELSE 'default' END,stored_path(?1)",
        -1,&q,NULL);
    if(rc!=SQLITE_OK) return rc;
    sqlite3_bind_text(q,1,path,-1,SQLITE_STATIC);
    rc=sqlite3_step(q);
    sqlite3_finalize(q);
    return rc==SQLITE_DONE ? SQLITE_OK : rc;
}

const char *default_league_path(void)
{
    const char *path=getenv("SCRAP_LEAGUE_DB");
    return path && *path ? path : DEFAULT_LEAGUE_FILENAME;
}

bool default_league_filename(const char *path)
{
    if(!path) return false;
    const char *base=strrchr(path,'/');
    base=base ? base+1 : path;
#ifdef _WIN32
    const char *backslash=strrchr(base,'\\');
    if(backslash) base=backslash+1;
#endif
    return sqlite3_stricmp(base,DEFAULT_LEAGUE_FILENAME)==0;
}

static int league_path(sqlite3 *db,const char *name,char **path)
{
    sqlite3_stmt *q;
    int rc=sqlite3_prepare_v2(db,"SELECT local_path(path) FROM leagues WHERE name=?",-1,&q,NULL);
    if(rc!=SQLITE_OK) return rc;
    sqlite3_bind_text(q,1,name,-1,SQLITE_STATIC);
    rc=sqlite3_step(q);
    if(rc==SQLITE_ROW) {
        *path=sqlite3_mprintf("%s",sqlite3_column_text(q,0));
        rc=*path ? SQLITE_OK : SQLITE_NOMEM;
    } else if(rc==SQLITE_DONE) rc=SQLITE_NOTFOUND;
    sqlite3_finalize(q);
    return rc;
}

static int login_banned(sqlite3 *directory,const char *login,bool *banned)
{
    sqlite3_stmt *q;
    int rc=sqlite3_prepare_v2(directory,"SELECT EXISTS(SELECT 1 FROM bans WHERE login=?)",-1,&q,NULL);
    if(rc!=SQLITE_OK) return rc;
    sqlite3_bind_text(q,1,login,-1,SQLITE_STATIC);
    rc=sqlite3_step(q);
    if(rc==SQLITE_ROW) *banned=sqlite3_column_int(q,0)!=0;
    sqlite3_finalize(q);
    return rc==SQLITE_ROW ? SQLITE_OK : rc;
}

static int coach_identity(sqlite3 *db,const char *login,char key[NAME_SIZE])
{
    sqlite3_stmt *q=NULL;
    int rc=sqlite3_exec(db,"BEGIN IMMEDIATE",NULL,NULL,NULL);
    if(rc!=SQLITE_OK) return rc;
    rc=network_identity(db,login,key);
    if(rc==SQLITE_OK) {
        rc=sqlite3_prepare_v2(db,"SELECT 1 FROM removed_teams WHERE team=? AND banned<>0",-1,&q,NULL);
        if(rc==SQLITE_OK) {
            sqlite3_bind_text(q,1,key,-1,SQLITE_STATIC);
            rc=sqlite3_step(q);
            if(rc==SQLITE_ROW) rc=SQLITE_AUTH;
            else if(rc==SQLITE_DONE) rc=SQLITE_OK;
        }
        sqlite3_finalize(q);
    }
    if(rc==SQLITE_OK) rc=sqlite3_exec(db,"COMMIT",NULL,NULL,NULL);
    if(rc!=SQLITE_OK) sqlite3_exec(db,"ROLLBACK",NULL,NULL,NULL);
    return rc;
}

int open_door_league(const char *league,const char *login,char key[NAME_SIZE],sqlite3 **game)
{
    sqlite3 *directory=NULL;
    char *path=NULL;
    bool banned=false;
    int rc=open_directory(&directory);
    // Serialize admission against a board-wide ban, including registration of
    // the login in the selected database before the ban's withdrawal sweep.
    if(rc==SQLITE_OK) rc=sqlite3_exec(directory,"BEGIN IMMEDIATE",NULL,NULL,NULL);
    if(rc==SQLITE_OK) rc=login_banned(directory,login,&banned);
    if(rc==SQLITE_OK && banned) rc=SQLITE_AUTH;
    if(rc==SQLITE_OK && league) {
        rc=league_path(directory,league,&path);
        if(rc==SQLITE_OK) rc=open_existing_league(path,game);
    } else if(rc==SQLITE_OK) {
        rc=open_league(default_league_path(),game);
        if(rc==SQLITE_OK) rc=remember_league(directory,sqlite3_db_filename(*game,"main"));
    }
    if(rc==SQLITE_OK) rc=remember_route(directory,*game);
    if(rc==SQLITE_OK) rc=coach_identity(*game,login,key);
    if(rc==SQLITE_OK) rc=sqlite3_exec(directory,"COMMIT",NULL,NULL,NULL);
    sqlite3_free(path);
    sqlite3_close(directory);
    return rc;
}
