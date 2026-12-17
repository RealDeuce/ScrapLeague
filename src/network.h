#ifndef SCRAP_NETWORK_H
#define SCRAP_NETWORK_H
#include "cup.h"
#include "film.h"

enum NetMode { STANDALONE, HUB, MEMBER };
int network_schema(sqlite3 *db);
int network_mode(sqlite3 *db);
int network_identity(sqlite3 *db,const char *login,char key[NAME_SIZE]);
enum Submission { REGISTER_TEAM, SEND_CHANGES, SEND_LINEUP };
int submit_lineup(sqlite3 *db,const char *key,enum Submission action,sqlite3_int64 now);
int network_practice(sqlite3 *db,const char *key,int opponent);
int network_replay(sqlite3 *db,sqlite3_int64 id,const char *viewer,Fixture *m,Replay *r,bool mine[2]);
int network_store_replay(sqlite3 *db,sqlite3_int64 id,sqlite3_int64 game,const Replay *r);
#endif
