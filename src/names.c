#include "names.h"
#include "computer.h"
#include <string.h>

/* CP437 letters whose lowercase and uppercase forms both exist on the wire. */
static unsigned char fold_letter(unsigned char c)
{
    static const unsigned char upper[]={0x80,0x8e,0x8f,0x90,0x92,0x99,0x9a,0xa5,0xe4,0xe8};
    static const unsigned char lower[]={0x87,0x84,0x86,0x82,0x91,0x94,0x81,0xa4,0xe5,0xed};
    if(c>='A' && c<='Z') return c+'a'-'A';
    for(size_t i=0;i<sizeof upper;++i) if(c==upper[i]) return lower[i];
    return c;
}
static void team_key(sqlite3_context *ctx,int argc,sqlite3_value **args)
{
    (void)argc;
    const unsigned char *label=sqlite3_value_blob(args[0]);
    int n=sqlite3_value_bytes(args[0]);
    if(!label || n<1 || n>=NAME_SIZE) { sqlite3_result_error(ctx,"invalid team name",-1); return; }
    unsigned char key[NAME_SIZE];
    for(int i=0;i<n;++i) key[i]=fold_letter(label[i]);
    sqlite3_result_blob(ctx,key,n,SQLITE_TRANSIENT);
}

int team_name_schema(sqlite3 *db)
{
    int flags=SQLITE_UTF8|SQLITE_DETERMINISTIC;
#ifdef SQLITE_INNOCUOUS
    flags|=SQLITE_INNOCUOUS;
#endif
    int rc=sqlite3_create_function(db,"sl_team_key",1,flags,NULL,team_key,NULL,NULL);
    if(rc!=SQLITE_OK) return rc;
    rc=sqlite3_exec(db,"BEGIN IMMEDIATE",NULL,NULL,NULL);
    if(rc!=SQLITE_OK) return rc;
    sqlite3_stmt *q=NULL;
    rc=sqlite3_prepare_v2(db,"SELECT 1 FROM sqlite_master WHERE type='table' AND name='team_claims'",-1,&q,NULL);
    if(rc==SQLITE_OK) rc=sqlite3_step(q);
    sqlite3_finalize(q);
    if(rc==SQLITE_DONE) {
        /* NULL accounts reserve the public computer team names. */
        rc=sqlite3_exec(db,"CREATE TABLE team_claims(key BLOB PRIMARY KEY,account TEXT UNIQUE COLLATE NOCASE);",NULL,NULL,NULL);
        if(rc==SQLITE_OK) rc=sqlite3_prepare_v2(db,"INSERT INTO team_claims(key) VALUES(sl_team_key(?))",-1,&q,NULL);
        else q=NULL;
        for(int i=0;rc==SQLITE_OK && i<COMPUTER_TEAMS;++i) {
            sqlite3_bind_text(q,1,computer_names[i],-1,SQLITE_STATIC);
            rc=sqlite3_step(q);
            if(rc==SQLITE_DONE) rc=sqlite3_reset(q);
        }
        sqlite3_finalize(q);
        if(rc==SQLITE_OK) rc=sqlite3_exec(db,
            "CREATE TRIGGER team_label_removed AFTER DELETE ON names WHEN old.board='' AND old.kind=0 BEGIN"
            " DELETE FROM team_claims WHERE account=old.account;"
            " UPDATE net_login SET last_names=NULL WHERE team=old.account; END;"
            "CREATE TRIGGER team_label_available BEFORE INSERT ON names WHEN new.board='' AND new.kind=0"
            " AND EXISTS(SELECT 1 FROM team_claims WHERE key=sl_team_key(new.label) AND account IS NOT new.account)"
            " BEGIN SELECT raise(ABORT,'team name taken'); END;"
            "CREATE TRIGGER team_label_saved AFTER INSERT ON names WHEN new.board='' AND new.kind=0 BEGIN"
            " INSERT INTO team_claims VALUES(sl_team_key(new.label),new.account); END;"
            "CREATE TRIGGER team_label_immutable BEFORE UPDATE ON names WHEN"
            " (old.kind=0 AND old.board='') OR (new.kind=0 AND new.board='')"
            " BEGIN SELECT raise(ABORT,'team name is permanent'); END;",
            NULL,NULL,NULL);
    } else if(rc==SQLITE_ROW) rc=SQLITE_OK;
    if(rc==SQLITE_OK) rc=sqlite3_exec(db,"COMMIT",NULL,NULL,NULL);
    if(rc!=SQLITE_OK) sqlite3_exec(db,"ROLLBACK",NULL,NULL,NULL);
    return rc;
}

int unit_number(int retired, int slot)
{
    return retired + 1 + (slot + SQUAD - retired % SQUAD) % SQUAD;
}

bool valid_label(const char value[NAME_SIZE])
{
    const char *end = memchr(value, 0, NAME_SIZE);
    if (!end || end == value || value[0] == ' ' || end[-1] == ' ')
        return false;
    for (const unsigned char *p = (const unsigned char *)value; *p; ++p)
        if (*p < 32 || *p == 127 || *p == 255)
            return false;
    return true;
}

int read_names(sqlite3 *db, const char *board, const char *account, int retired, RosterNames *names)
{
    *names = (RosterNames){0};
    sqlite3_stmt *q;
    int rc = sqlite3_prepare_v2(db, "SELECT kind,label FROM names WHERE board=? AND account=?"
                                " AND (kind<=0 OR (?3>=0 AND kind BETWEEN ?3+1 AND ?3+3))", -1, &q, NULL);
    if (rc != SQLITE_OK) return rc;
    sqlite3_bind_text(q, 1, board, -1, SQLITE_STATIC);
    sqlite3_bind_text(q, 2, account, -1, SQLITE_STATIC);
    sqlite3_bind_int(q, 3, retired);
    while ((rc = sqlite3_step(q)) == SQLITE_ROW) {
        int key = sqlite3_column_int(q, 0);
        const void *data = sqlite3_column_blob(q, 1);
        int len = sqlite3_column_bytes(q, 1);
        if (key < COACH_NAME || !data || len < 1 || len >= NAME_SIZE) {
            rc = SQLITE_CORRUPT;
            break;
        }
        char *dest;
        if (key == COACH_NAME) dest = names->coach;
        else if (key == TEAM_NAME) dest = names->team;
        else dest = names->player[(key - 1) % SQUAD];
        memcpy(dest, data, len);
    }
    sqlite3_finalize(q);
    return rc == SQLITE_DONE ? SQLITE_OK : rc;
}

int set_name_once(sqlite3 *db, const char *board, const char *account, int key, const char value[NAME_SIZE])
{
    if (key < COACH_NAME || !valid_label(value)) return SQLITE_CONSTRAINT;
    sqlite3_stmt *q;
    int rc = sqlite3_prepare_v2(db, "INSERT INTO names(board,account,kind,label) VALUES(?,?,?,?)"
                                " ON CONFLICT(board,account,kind) DO NOTHING", -1, &q, NULL);
    if (rc != SQLITE_OK) return rc;
    sqlite3_bind_text(q, 1, board, -1, SQLITE_STATIC);
    sqlite3_bind_text(q, 2, account, -1, SQLITE_STATIC);
    sqlite3_bind_int(q, 3, key);
    sqlite3_bind_blob(q, 4, value, (int)strlen(value), SQLITE_STATIC);
    rc = sqlite3_step(q);
    sqlite3_finalize(q);
    return rc == SQLITE_DONE ? SQLITE_OK : rc;
}
