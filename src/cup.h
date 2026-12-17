#ifndef SCRAP_CUP_H
#define SCRAP_CUP_H
#include "season.h"
int cup_champion(sqlite3 *db, int season, char event[NAME_SIZE], char coach[NAME_SIZE],
                 char board[NAME_SIZE]);
void cup_shootout(uint32_t seed,uint8_t pens[2]);
void cup_trace(const Fixture *m,Replay *r,int side);
#endif
